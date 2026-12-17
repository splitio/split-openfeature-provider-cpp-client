#!/usr/bin/env bash
# Builds the Split packages and consumer-supplied OpenFeature/Abseil prefixes for CI.
set -euo pipefail
cxx_standard="${CXX_STANDARD:-17}"
workspace="${1:-/harness}"
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential git ca-certificates ninja-build \
    python3-pip libcurl4-openssl-dev zlib1g-dev curl >/dev/null
PIP_BREAK_SYSTEM_PACKAGES=1 pip3 install -q 'cmake>=3.24'
echo "Building as C++$cxx_standard with $(c++ --version | head -n 1)"

cmake -S "$workspace/cpp-client" -B "$workspace/cpp-client/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD="$cxx_standard" \
    -DSPLIT_WARNINGS_AS_ERRORS=ON -DSPLIT_BUILD_TESTS=OFF -DSPLIT_REDIS=OFF
cmake --build "$workspace/cpp-client/build" --target split_commons split_client_side --parallel 4
for component in commons client_side; do
    "$workspace/cpp-client/tools/package-release.sh" "$component" "$workspace/cpp-client/build" "$workspace/split-dist"
done
mkdir -p "$workspace/split-archives" "$workspace/split-sdk/opt/split-sdk"
for archive in "$workspace"/split-dist/*.tar.gz; do tar -xzf "$archive" -C "$workspace/split-archives"; done
for prefix in "$workspace"/split-archives/*; do cp -R "$prefix"/. "$workspace/split-sdk/opt/split-sdk/"; done
for package in split-commons split-client-side; do
    test -f "$workspace/split-sdk/opt/split-sdk/lib/cmake/$package/$package-config.cmake"
done

git clone --quiet --depth 1 --branch 20250814.2 https://github.com/abseil/abseil-cpp.git "$workspace/absl-src"
cmake -S "$workspace/absl-src" -B "$workspace/absl-build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD="$cxx_standard" \
    -DCMAKE_INSTALL_PREFIX="$workspace/absl-prefix" \
    -DABSL_BUILD_TESTING=OFF -DABSL_PROPAGATE_CXX_STD=ON -DBUILD_SHARED_LIBS=OFF
cmake --build "$workspace/absl-build" --target install --parallel 4

git clone --quiet --depth 1 --branch v0.1.4 https://github.com/open-feature/cpp-sdk.git "$workspace/openfeature-src"
mkdir -p "$workspace/openfeature-build" "$workspace/openfeature-prefix/include" "$workspace/openfeature-prefix/lib"
objects=()
for src in "$workspace"/openfeature-src/openfeature/*.cpp "$workspace"/openfeature-src/openfeature/memory_provider/*.cpp; do
    obj="$workspace/openfeature-build/$(basename "${src%.cpp}").o"
    c++ -std=c++"$cxx_standard" -fPIC -I"$workspace/openfeature-src" -I"$workspace/absl-prefix/include" -c "$src" -o "$obj"
    objects+=("$obj")
done
ar rcs "$workspace/openfeature-prefix/lib/libopenfeature_cpp.a" "${objects[@]}"
cp -R "$workspace/openfeature-src/openfeature" "$workspace/openfeature-prefix/include/"
