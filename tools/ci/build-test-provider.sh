#!/usr/bin/env bash
# Builds, tests, packages, and consumer-checks the provider using prepared install prefixes.
set -euo pipefail
cxx_standard="${CXX_STANDARD:-17}"
build_type="${1:-Debug}"
coverage="${2:-OFF}"
install_libdir="${3:-lib}"
test -f /harness/openfeature-prefix/lib/libopenfeature_cpp.a
test -f /harness/absl-prefix/lib/cmake/absl/abslConfig.cmake
test -f /harness/split-sdk/opt/split-sdk/lib/cmake/split-commons/split-commons-config.cmake
test -f /harness/split-sdk/opt/split-sdk/lib/cmake/split-client-side/split-client-side-config.cmake
export CMAKE_PREFIX_PATH="/harness/split-sdk/opt/split-sdk:/harness/openfeature-prefix:/harness/absl-prefix"

export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential git ca-certificates ninja-build \
    python3-pip libcurl4-openssl-dev zlib1g-dev lcov >/dev/null
PIP_BREAK_SYSTEM_PACKAGES=1 pip3 install -q 'cmake>=3.24'
echo "Building as C++$cxx_standard with $(c++ --version | head -n 1)"
coverage_args=()
if [[ "$coverage" == "ON" ]]; then
    coverage_args=(-DCMAKE_CXX_FLAGS=--coverage -DCMAKE_EXE_LINKER_FLAGS=--coverage)
fi
cmake -S . -B build -G Ninja \
    -DCMAKE_BUILD_TYPE="$build_type" -DCMAKE_CXX_STANDARD="$cxx_standard" \
    -DCMAKE_INSTALL_INCLUDEDIR=include/provider -DCMAKE_INSTALL_LIBDIR="$install_libdir" \
    -DOPENFEATURE_VERSION=0.1.4 \
    "${coverage_args[@]}"
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure --no-tests=error --output-junit junit.xml
tools/test-package.sh build /tmp/split-openfeature-package "$CMAKE_PREFIX_PATH"
if [[ "$coverage" == "ON" ]]; then
    lcov --capture --directory build --output-file build/coverage.info >/dev/null
    lcov --remove build/coverage.info '/usr/*' '*/tests/*' '*/_deps/*' \
        --output-file build/coverage.info >/dev/null
fi
