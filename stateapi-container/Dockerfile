# AstroSim state API image: the settings store and its HTTP/SSE server (astrosim-stateapi).
#
# Build from the REPOSITORY ROOT (the build context must contain shared/ and stateapi-container/):
#   podman build -t astrosim-state -f stateapi-container/Dockerfile .
# Run (see stateapi-container/README.md):
#   podman run --rm -p 127.0.0.1:8767:8767 astrosim-state
#
# Stages:
#   build    unit tests of shared/stateapi and of this program under ASan/UBSan (the build fails if one fails),
#            then a Release build
#   runtime  the binary only; non-root user
#
# Both stages use Ubuntu 24.04, like the other images, so the binary and its libc match.
ARG UBUNTU_TAG=24.04

# ---------------------------------------------------------------------------------------------------------------
FROM docker.io/library/ubuntu:${UBUNTU_TAG} AS build

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends build-essential cmake ninja-build python3 libgtest-dev ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# Mirror the repo layout so the relative paths from stateapi-container/ to shared/ hold.
WORKDIR /src
COPY shared/log/ /src/shared/log/
COPY shared/stateapi/ /src/shared/stateapi/
COPY stateapi-container/CMakeLists.txt /src/stateapi-container/CMakeLists.txt
COPY stateapi-container/src/ /src/stateapi-container/src/
COPY stateapi-container/tests/ /src/stateapi-container/tests/

# Unit tests of the library and of the program under ASan/UBSan. A failing test fails the image build. CMake fetches
# nlohmann/json and cpp-httplib here (by URL and hash).
RUN cmake -S stateapi-container -B /tmp/build-test -G Ninja -DCMAKE_BUILD_TYPE=Debug -DASTROSIM_SANITIZE=ON \
    && cmake --build /tmp/build-test \
    && ctest --test-dir /tmp/build-test --output-on-failure

# Release build, installed to a staging prefix.
RUN cmake -S stateapi-container -B /tmp/build-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DASTROSIM_STATEAPI_CONTAINER_BUILD_TESTS=OFF -DCMAKE_INSTALL_PREFIX=/opt/stage \
    && cmake --build /tmp/build-release \
    && cmake --install /tmp/build-release --strip

# ---------------------------------------------------------------------------------------------------------------
FROM docker.io/library/ubuntu:${UBUNTU_TAG} AS runtime

RUN useradd --create-home --home-dir /home/astrosim --shell /usr/sbin/nologin --uid 10001 astrosim

COPY --from=build /opt/stage/bin/astrosim-stateapi /usr/local/bin/astrosim-stateapi

# Numeric, so that container runtimes can verify the user is not root (uid 10001 is the astrosim user above).
USER 10001

# The state API (HTTP and server-sent events). No HEALTHCHECK: the orchestrator probes /v1/health.
EXPOSE 8767/tcp

# The program handles SIGTERM itself, so it is PID 1 without a wrapper script.
ENTRYPOINT ["/usr/local/bin/astrosim-stateapi"]
