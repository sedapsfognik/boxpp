# =============================================================================
# Billing Service - Multi-stage Dockerfile (Ubuntu)
# =============================================================================
# All C++ dependencies come from Conan (boxpp's conanfile). Build from the boxpp
# repository root:
#   docker build -f examples/billing_service/docker/Dockerfile.builder -t billing-service --progress=plain .
#
# The dependency stages are the ledger's, line for line, so both images share the Conan layer.
# The tester stage runs billing's tests (billing_tests), so the image only exists when they pass.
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

# pyparsing: sqlpp11's ddl2cpp, which generates the table classes from db/<resource>/schema.sql.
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
        -S /app/boxpp/examples/billing_service \
        -B /app/build \
        -DCMAKE_TOOLCHAIN_FILE=/app/build/conan_toolchain.cmake \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="/usr/local" \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DCMAKE_COLOR_DIAGNOSTICS=ON \
        -DCMAKE_CXX_FLAGS="-fdiagnostics-color=always" && \
    CLICOLOR_FORCE=1 cmake --build /app/build --target billing_service billing_tests -j$(nproc) && \
    ccache --show-stats

# -----------------------------------------------------------------------------
# Tests (fail the build if any test fails)
# -----------------------------------------------------------------------------
FROM builder AS tester

RUN GTEST_COLOR=1 CLICOLOR_FORCE=1 TERM=xterm-256color /app/build/billing_tests --gtest_color=yes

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
COPY --from=tester /app/build/billing_service /app/billing_service
COPY --from=tester /root/.conan2/p/b/pista*/p/lib/libpistache*.so* /usr/local/lib/
RUN ldconfig

COPY --chown=appuser:appuser examples/billing_service/config/settings.example.json /app/config/settings.json

USER appuser

EXPOSE 9280 9281 9282

HEALTHCHECK --interval=30s --timeout=10s --start-period=15s --retries=3 \
    CMD curl -f http://localhost:9280/health || exit 1

CMD ["/app/billing_service", "/app/config/settings.json"]
