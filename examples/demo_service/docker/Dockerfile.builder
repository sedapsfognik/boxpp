# =============================================================================
# Demo Service - Multi-stage Dockerfile (Ubuntu)
# =============================================================================
# Generic Ubuntu build — no OS-specific build features. All C++ dependencies
# come from Conan; cpp_redis is built from source (not in Conan Center).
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

FROM ubuntu:24.04 AS builder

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

# -----------------------------------------------------------------------------
# Build cpp_redis from source (not in Conan Center)
# -----------------------------------------------------------------------------

# Work around cpp_redis CMake bug: install(EXPORT ...) includes tacopie not in export set
RUN git clone --depth=1 https://github.com/cpp-redis/cpp_redis.git /app/build/cpp_redis && \
    cd /app/build/cpp_redis && \
    git submodule update --init --recursive && \
    sed -i '/install(EXPORT/s/^/# /' CMakeLists.txt && \
    mkdir build && cd build && \
    cmake .. \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr/local \
        -DBUILD_EXAMPLES=OFF \
        -DBUILD_TESTS=OFF \
        -DCMAKE_PREFIX_PATH="/app/build/cpp_redis/tacopie" \
        -DCMAKE_INCLUDE_PATH="/app/build/cpp_redis/tacopie/includes" \
        -DCMAKE_CXX_FLAGS="-I/app/build/cpp_redis/tacopie/includes" && \
    make -j$(nproc) && \
    make install && \
    ldconfig && \
    rm -rf /app/build/cpp_redis

# pyparsing: sqlpp11's ddl2cpp, which generates the service's table classes from
# db/<resource>/schema.sql. Its own layer, after the dependencies, so their cache stays valid.
RUN pip3 install pyparsing==3.1.2 --break-system-packages

# -----------------------------------------------------------------------------
# Copy source: the whole boxpp repository (the demo is built from its root)
# -----------------------------------------------------------------------------
COPY . boxpp/

# -----------------------------------------------------------------------------
# Configure and build
# -----------------------------------------------------------------------------
RUN cmake \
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
    CLICOLOR_FORCE=1 cmake --build /app/build --target demo_service boxpp_core_tests -j$(nproc)

# -----------------------------------------------------------------------------
# Stage 1.5: Run all tests (fails the build if any test fails)
# -----------------------------------------------------------------------------
FROM builder AS tester

# Redis, MySQL and PostgreSQL servers for the adapter tests. The SQL adapter
# integration tests (core/tests/adapters/{mysql,postgres}/sqlpp/*_integration.cpp)
# run against them through the BOXPP_TEST_MYSQL_* / BOXPP_TEST_POSTGRES_* variables.
RUN apt-get update && apt-get install -y --no-install-recommends \
    redis-server \
    mysql-server \
    postgresql \
    && rm -rf /var/lib/apt/lists/*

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
    /app/build/core/boxpp_core_tests --gtest_color=yes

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

# cpp_redis
COPY --from=tester /usr/local/lib/libcpp_redis* /usr/local/lib/
COPY --from=tester /usr/local/lib/libtacopie* /usr/local/lib/

RUN ldconfig

COPY --chown=appuser:appuser examples/demo_service/config/settings.example.json /app/config/settings.json

USER appuser

EXPOSE 9080 9081 9002

HEALTHCHECK --interval=30s --timeout=10s --start-period=15s --retries=3 \
    CMD curl -f http://localhost:9080/public/health || exit 1

CMD ["/app/demo_service", "/app/config/settings.json"]
