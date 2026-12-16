# =============================================================================
# Ledger Service - Multi-stage Dockerfile (Ubuntu)
# =============================================================================
# All C++ dependencies come from Conan (boxpp's conanfile). Build from the boxpp
# repository root:
#   docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
#
# The tester stage runs boxpp's own tests (generators, core) and the ledger's
# against real servers — unit, operation, property, the differential test
# (PostgreSQL vs the in-memory oracle) and the concurrency tests — so the image
# only exists when they all pass.
# =============================================================================

FROM ubuntu:24.04 AS deps

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    git \
    python3 \
    python3-pip \
    pkg-config \
    libwebsocketpp-dev \
    && rm -rf /var/lib/apt/lists/*

RUN pip3 install conan --break-system-packages
RUN conan profile detect --force

WORKDIR /app

# boxpp's conanfile: the same dependency layer as the demo's image.
COPY conanfile.txt build/conanfile.txt
RUN for attempt in 1 2 3; do \
        conan install build \
            --output-folder=build \
            --build=missing \
            -s build_type=Release \
            -s compiler.cppstd=20 && exit 0; \
        echo "conan install failed (attempt $attempt), retrying"; sleep 15; \
    done; exit 1

# pyparsing: sqlpp11's ddl2cpp, which generates the ledger's table classes from db/ledger/schema.sql.
RUN pip3 install pyparsing==3.1.2 pyyaml --break-system-packages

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

# Redis, MySQL and PostgreSQL for the tester stage.
RUN apt-get update && apt-get install -y --no-install-recommends \
    redis-server \
    mysql-server \
    postgresql \
    && rm -rf /var/lib/apt/lists/*

# -----------------------------------------------------------------------------
# Builder: the sources, configured and built
# -----------------------------------------------------------------------------
FROM deps AS builder

COPY . boxpp/

RUN --mount=type=cache,id=boxpp-ccache,target=/root/.cache/ccache \
    cmake \
        -G Ninja \
        -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
        -S /app/boxpp/examples/ledger_service \
        -B /app/build \
        -DCMAKE_TOOLCHAIN_FILE=/app/build/conan_toolchain.cmake \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="/usr/local" \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DCMAKE_COLOR_DIAGNOSTICS=ON \
        -DCMAKE_CXX_FLAGS="-fdiagnostics-color=always" \
        -DBOXPP_BUILD_TESTS=ON && \
    CLICOLOR_FORCE=1 cmake --build /app/build --target ledger_service ledger_tests ledger_seed_sql boxpp_core_tests -j$(nproc) && \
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
        -S /app/boxpp/examples/ledger_service \
        -B /app/tidy \
        -DCMAKE_TOOLCHAIN_FILE=/app/build/conan_toolchain.cmake \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DBOXPP_PRECOMPILE_HEADERS=OFF \
        -DBOXPP_BUILD_TESTS=ON && \
    CLANG_TIDY=clang-tidy-18 python3 /app/boxpp/tools/boxpp-tidy /app/tidy

# -----------------------------------------------------------------------------
# Tests (fail the build if any test fails)
# -----------------------------------------------------------------------------
FROM test-servers AS tester

# The sources and the build (/app/boxpp, /app/build) from the builder.
COPY --from=builder /app /app

# boxpp's generator tests (Python).
RUN BOXPP_DDL2CPP="$(ls /root/.conan2/p/sqlpp*/p/bin/ddl2cpp | head -1)" \
    python3 -m unittest discover -v -s /app/boxpp/core/tests/tools -p 'test_*.py'

# Servers only live for one RUN, so they are started, provisioned and used in the same step.
# boxpp's core tests use Redis, MySQL and PostgreSQL; the ledger's PostgreSQL tests create and
# drop a database per test, so their user may create databases.
RUN redis-server --daemonize yes --loglevel warning && \
    service mysql start && \
    mysql -uroot -e "CREATE DATABASE boxpp_test; \
                     CREATE USER 'boxpp'@'127.0.0.1' IDENTIFIED WITH mysql_native_password BY 'boxpp'; \
                     GRANT ALL ON boxpp_test.* TO 'boxpp'@'127.0.0.1';" && \
    service postgresql start && \
    su postgres -c "psql -v ON_ERROR_STOP=1 \
                         -c \"CREATE USER boxpp WITH PASSWORD 'boxpp'\" \
                         -c \"CREATE DATABASE boxpp_test OWNER boxpp\" \
                         -c \"CREATE USER ledger WITH CREATEDB PASSWORD 'ledger'\"" && \
    BOXPP_TEST_MYSQL_HOST=127.0.0.1 BOXPP_TEST_MYSQL_USER=boxpp BOXPP_TEST_MYSQL_PASSWORD=boxpp \
    BOXPP_TEST_MYSQL_DATABASE=boxpp_test \
    BOXPP_TEST_POSTGRES_HOST=127.0.0.1 BOXPP_TEST_POSTGRES_USER=boxpp BOXPP_TEST_POSTGRES_PASSWORD=boxpp \
    BOXPP_TEST_POSTGRES_DATABASE=boxpp_test \
    GTEST_COLOR=1 CLICOLOR_FORCE=1 TERM=xterm-256color \
    /app/build/boxpp/core/boxpp_core_tests --gtest_color=yes && \
    LEDGER_TEST_POSTGRES_HOST=127.0.0.1 LEDGER_TEST_POSTGRES_USER=ledger LEDGER_TEST_POSTGRES_PASSWORD=ledger \
    LEDGER_TEST_POSTGRES_REQUIRED=1 GTEST_COLOR=1 CLICOLOR_FORCE=1 TERM=xterm-256color \
    /app/build/ledger_tests --gtest_color=yes

# -----------------------------------------------------------------------------
# Runtime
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

# The binary comes from the tester stage, so the tests always run and gate the image.
COPY --from=tester /app/build/ledger_service /app/ledger_service
COPY --from=tester /root/.conan2/p/b/pista*/p/lib/libpistache*.so* /usr/local/lib/
RUN ldconfig

COPY --chown=appuser:appuser examples/ledger_service/config/settings.example.json /app/config/settings.json

USER appuser

EXPOSE 9180 9181

HEALTHCHECK --interval=30s --timeout=10s --start-period=15s --retries=3 \
    CMD curl -f http://localhost:9180/health || exit 1

CMD ["/app/ledger_service", "/app/config/settings.json"]
