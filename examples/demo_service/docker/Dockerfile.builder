# =============================================================================
# Demo Service - Multi-stage Dockerfile (Ubuntu)
# =============================================================================
# Generic Ubuntu build — no OS-specific build features. All C++ dependencies
# come from Conan.
#
# Build from the boxpp repository root:
#   docker build -f examples/demo_service/docker/Dockerfile.builder -t demo-service .
#
# Builder-only image:
#   docker build -f examples/demo_service/docker/Dockerfile.builder --target builder -t demo-service-builder .
#
# Run:
#   docker run -p 9080:9080 -p 9081:9081 -v ./examples/demo_service/config:/app/config demo-service
# =============================================================================

FROM ubuntu:24.04 AS deps

ENV DEBIAN_FRONTEND=noninteractive

# Install minimal build tools - all C++ deps come from Conan
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    git \
    python3 \
    python3-pip \
    pkg-config \
    libwebsocketpp-dev \
    && rm -rf /var/lib/apt/lists/*

# Install Conan 2.x
RUN pip3 install conan --break-system-packages

# Setup Conan default profile for Linux
RUN conan profile detect --force

# -----------------------------------------------------------------------------
# Install Conan dependencies (cached layer - only re-runs if conanfile changes)
# -----------------------------------------------------------------------------
WORKDIR /app

# Keep all generated files under build/ — copy the conanfile there and run
# Conan from within it so nothing new is written at the /app root.
COPY conanfile.txt build/conanfile.txt

# Retried: a source download that fails its checksum (a transient bad response
# from the upstream release CDN) fails the whole install otherwise.
RUN for attempt in 1 2 3; do \
        conan install build \
            --output-folder=build \
            --build=missing \
            -s build_type=Release \
            -s compiler.cppstd=20 && exit 0; \
        echo "conan install failed (attempt $attempt), retrying"; sleep 15; \
    done; exit 1

# pyparsing: sqlpp11's ddl2cpp, which generates the service's table classes from
# db/<resource>/schema.sql. Its own layer, after the dependencies, so their cache stays valid.
RUN pip3 install pyparsing==3.1.2 --break-system-packages

# Ninja and ccache for the build below: their own layer, after the dependencies,
# so the Conan layer's cache stays valid.
RUN apt-get update && apt-get install -y --no-install-recommends \
    ninja-build \
    ccache \
    && rm -rf /var/lib/apt/lists/*

# ccache keeps the compiled files in a BuildKit cache mount (below), which outlives
# the image: the COPY of the sources invalidates the build layer on any change, and a
# rebuild then compiles only the files that changed. The sloppiness lets it cache
# the files built with CMake's precompiled headers.
# CCACHE_DEPEND: ccache keys a compile on its headers' text (from the compiler's dependency
# file), never on the preprocessed source, which drops comments. A precompiled header records
# each header's checksum: built from a header that differs only in a comment, it makes #pragma once
# miss that header when a file reaches it by another path ("redefinition of class BaseSettings").
# CCACHE_NAMESPACE: a new one when entries made before a change like that must never be used
# again (v1: the stale precompiled headers of 2026-12-16).
ENV CCACHE_DIR=/root/.cache/ccache \
    CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime \
    CCACHE_DEPEND=true \
    CCACHE_NAMESPACE=boxpp-v1 \
    CCACHE_MAXSIZE=5G

# -----------------------------------------------------------------------------
# Test servers for the tester stage: their own stage on the dependencies, so a
# change to the sources does not install them again.
# -----------------------------------------------------------------------------
FROM deps AS test-servers

# Redis, MySQL and PostgreSQL servers for the adapter tests. The SQL adapter
# integration tests (core/tests/adapters/{mysql,postgres}/sqlpp/*_integration.cpp)
# run against them through the BOXPP_TEST_MYSQL_* / BOXPP_TEST_POSTGRES_* variables.
RUN apt-get update && apt-get install -y --no-install-recommends \
    redis-server \
    mysql-server \
    postgresql \
    && rm -rf /var/lib/apt/lists/*

# -----------------------------------------------------------------------------
# Builder: the whole boxpp repository (the demo is built from its root)
# -----------------------------------------------------------------------------
FROM deps AS builder

COPY . boxpp/

# -----------------------------------------------------------------------------
# Configure and build
# -----------------------------------------------------------------------------
RUN --mount=type=cache,id=boxpp-ccache,target=/root/.cache/ccache \
    cmake \
        -G Ninja \
        -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
        -S /app/boxpp \
        -B /app/build \
        -DCMAKE_TOOLCHAIN_FILE=/app/build/conan_toolchain.cmake \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="/usr/local" \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DCMAKE_COLOR_DIAGNOSTICS=ON \
        -DCMAKE_CXX_FLAGS="-fdiagnostics-color=always" \
        -DBOXPP_BUILD_TESTS=ON \
        -DBOXPP_BUILD_EXAMPLES=ON && \
    CLICOLOR_FORCE=1 cmake --build /app/build --target demo_service boxpp_core_tests demo_service_client_test -j$(nproc) && \
    ccache --show-stats

# -----------------------------------------------------------------------------
# Tidy (run it explicitly: docker build --target tidy ...): boxpp's naming rules
# (.clang-tidy) over the hand-written C++, as errors. The code generators run, nothing
# is compiled; the runtime image doesn't wait for it.
# -----------------------------------------------------------------------------
FROM deps AS tidy

RUN apt-get update && apt-get install -y --no-install-recommends \
    clang-tidy-18 \
    && rm -rf /var/lib/apt/lists/*

COPY . boxpp/

RUN cmake \
        -G Ninja \
        -S /app/boxpp \
        -B /app/tidy \
        -DCMAKE_TOOLCHAIN_FILE=/app/build/conan_toolchain.cmake \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DBOXPP_PRECOMPILE_HEADERS=OFF \
        -DBOXPP_BUILD_TESTS=ON \
        -DBOXPP_BUILD_EXAMPLES=ON && \
    CLANG_TIDY=clang-tidy-18 python3 /app/boxpp/tools/boxpp-tidy /app/tidy

# -----------------------------------------------------------------------------
# Stage 1.5: Run all tests (fails the build if any test fails)
# -----------------------------------------------------------------------------
FROM test-servers AS tester

# The sources and the build (/app/boxpp, /app/build) from the builder.
COPY --from=builder /app /app

# Generator tests (Python): the type registry, models, resources, external
# types, and the sqlpp11 tables generated with the sqlpp11 package's ddl2cpp.
RUN BOXPP_DDL2CPP="$(ls /root/.conan2/p/sqlpp*/p/bin/ddl2cpp | head -1)" \
    python3 -m unittest discover -v -s /app/boxpp/core/tests/tools -p 'test_*.py'

# Servers only live for one RUN, so they are started, provisioned and used in the same step.
RUN redis-server --daemonize yes --loglevel warning && \
    service mysql start && \
    mysql -uroot -e "CREATE DATABASE boxpp_test; \
                     CREATE USER 'boxpp'@'127.0.0.1' IDENTIFIED WITH mysql_native_password BY 'boxpp'; \
                     GRANT ALL ON boxpp_test.* TO 'boxpp'@'127.0.0.1';" && \
    service postgresql start && \
    su postgres -c "psql -v ON_ERROR_STOP=1 \
                         -c \"CREATE USER boxpp WITH PASSWORD 'boxpp'\" \
                         -c \"CREATE DATABASE boxpp_test OWNER boxpp\"" && \
    BOXPP_TEST_MYSQL_HOST=127.0.0.1 BOXPP_TEST_MYSQL_USER=boxpp BOXPP_TEST_MYSQL_PASSWORD=boxpp \
    BOXPP_TEST_MYSQL_DATABASE=boxpp_test \
    BOXPP_TEST_POSTGRES_HOST=127.0.0.1 BOXPP_TEST_POSTGRES_USER=boxpp BOXPP_TEST_POSTGRES_PASSWORD=boxpp \
    BOXPP_TEST_POSTGRES_DATABASE=boxpp_test \
    GTEST_COLOR=1 CLICOLOR_FORCE=1 TERM=xterm-256color \
    /app/build/core/boxpp_core_tests --gtest_color=yes && \
    /app/build/examples/demo_service/demo_service_client_test

# -----------------------------------------------------------------------------
# Stage 2: Runtime
# -----------------------------------------------------------------------------
FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    libssl3 \
    libstdc++6 \
    ca-certificates \
    curl \
    && rm -rf /var/lib/apt/lists/*

RUN useradd -m -s /bin/bash appuser

WORKDIR /app
RUN mkdir -p /app/logs /app/crashes /app/config && \
    chown -R appuser:appuser /app

# Binary (copied from the tester stage so tests ALWAYS run and gate the image)
COPY --from=tester /app/build/examples/demo_service/demo_service /app/demo_service

# Pistache (shared lib)
COPY --from=tester /root/.conan2/p/b/pista*/p/lib/libpistache*.so* /usr/local/lib/

RUN ldconfig

COPY --chown=appuser:appuser examples/demo_service/config/settings.example.json /app/config/settings.json

USER appuser

EXPOSE 9080 9081 9002 9003

HEALTHCHECK --interval=30s --timeout=10s --start-period=15s --retries=3 \
    CMD curl -f http://localhost:9080/public/health || exit 1

CMD ["/app/demo_service", "/app/config/settings.json"]
