# syntax=docker/dockerfile:1
ARG COMMONS_IMAGE=harness0.harness.io/oci/fme-docker/cpp-client:commons-0.1.0-linux-x86_64
ARG PRODUCT_IMAGE=harness0.harness.io/oci/fme-docker/cpp-client:client-side-0.1.0-linux-x86_64
FROM ${COMMONS_IMAGE} AS commons
FROM ${PRODUCT_IMAGE} AS product

FROM ubuntu:22.04 AS dependencies
# GCC 11.4. Build with --build-arg CXX_STANDARD=20 for a C++20 package.
ARG CXX_STANDARD=17
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential ca-certificates git ninja-build python3-pip \
      libcurl4-openssl-dev zlib1g-dev \
 && rm -rf /var/lib/apt/lists/* \
 && PIP_BREAK_SYSTEM_PACKAGES=1 pip3 install -q 'cmake>=3.24'
WORKDIR /dependencies
RUN git clone --quiet --depth 1 --branch 20250814.2 https://github.com/abseil/abseil-cpp.git absl-src \
 && cmake -S absl-src -B absl-build -G Ninja \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=${CXX_STANDARD} \
      -DCMAKE_INSTALL_PREFIX=/opt/absl \
      -DABSL_BUILD_TESTING=OFF -DABSL_PROPAGATE_CXX_STD=ON -DBUILD_SHARED_LIBS=OFF \
 && cmake --build absl-build --target install --parallel 4
RUN git clone --quiet --depth 1 --branch v0.1.4 https://github.com/open-feature/cpp-sdk.git openfeature-src \
 && mkdir -p openfeature-build /opt/openfeature/include /opt/openfeature/lib \
 && objects="" \
 && for src in openfeature-src/openfeature/*.cpp openfeature-src/openfeature/memory_provider/*.cpp; do \
      obj="openfeature-build/$(basename "${src%.cpp}").o"; \
      c++ -std=c++${CXX_STANDARD} -fPIC -Iopenfeature-src -I/opt/absl/include -c "$src" -o "$obj"; \
      objects="$objects $obj"; \
    done \
 && ar rcs /opt/openfeature/lib/libopenfeature_cpp.a $objects \
 && cp -R openfeature-src/openfeature /opt/openfeature/include/

FROM dependencies AS builder
ARG CXX_STANDARD
COPY --from=commons /opt/split-sdk/ /opt/split-sdk/
COPY --from=product /opt/split-sdk/ /opt/split-sdk/
WORKDIR /src
COPY . /src
RUN cmake -S /src -B /src/build -G Ninja \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=${CXX_STANDARD} \
      -DCMAKE_PREFIX_PATH='/opt/split-sdk;/opt/openfeature;/opt/absl' \
      -DOPENFEATURE_VERSION=0.1.4 \
 && cmake --build /src/build --parallel 4 \
 && ctest --test-dir /src/build --output-on-failure --no-tests=error \
 && CXX_STANDARD=${CXX_STANDARD} /src/tools/test-package.sh /src/build /opt/provider-package '/opt/split-sdk;/opt/openfeature;/opt/absl' \
 && mkdir -p /opt/provider \
 && for directory in /opt/provider-package/prefix/*; do cp -R "$directory"/. /opt/provider/; done

FROM scratch
COPY --from=builder /opt/provider/ /opt/split-openfeature/
LABEL org.opencontainers.image.title="Harness FME OpenFeature C++ client provider" \
      org.opencontainers.image.version="0.1.0"
