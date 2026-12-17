#!/usr/bin/env bash
# Packages the client provider, verifies its checksum and isolated contents, then builds a clean consumer.
# Usage: tools/test-package.sh BUILD_DIR DISPOSABLE_WORK_DIR [CMAKE_DEPENDENCY_PREFIX_PATH]
set -euo pipefail

build_dir="${1:-}"
work_dir="${2:-}"
dependency_prefix="${3:-${CMAKE_PREFIX_PATH:-}}"
[[ -n "$build_dir" && -n "$work_dir" && "$work_dir" != "/" ]] || {
    echo "usage: tools/test-package.sh BUILD_DIR DISPOSABLE_WORK_DIR [CMAKE_DEPENDENCY_PREFIX_PATH]" >&2
    exit 2
}
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
package="split-openfeature-client"
rm -rf "$work_dir/dist" "$work_dir/prefix" "$work_dir/src" "$work_dir/build"
mkdir -p "$work_dir/prefix" "$work_dir/src"
"$root/tools/package-release.sh" "$build_dir" "$work_dir/dist"
archive="$(find "$work_dir/dist" -name "$package-*.tar.gz" -type f -print -quit)"
[[ -n "$archive" ]] || { echo "test-package: provider archive is missing" >&2; exit 1; }
(
    cd "$work_dir/dist"
    if command -v sha256sum >/dev/null; then
        sha256sum -c "$(basename "$archive").sha256"
    else
        shasum -a 256 -c "$(basename "$archive").sha256"
    fi
)
tar -xzf "$archive" -C "$work_dir/prefix"
provider_prefix="$(find "$work_dir/prefix" -mindepth 1 -maxdepth 1 -type d -print -quit)"
[[ -n "$provider_prefix" ]] || { echo "test-package: extracted provider prefix is missing" >&2; exit 1; }
[[ ! -e "$provider_prefix/include/openfeature" && ! -e "$provider_prefix/include/absl" ]] || {
    echo "test-package: OpenFeature or Abseil headers were bundled" >&2
    exit 1
}
if find "$provider_prefix" -type f \( -name 'libopenfeature*' -o -name 'libabsl*' \) | grep -q .; then
    echo "test-package: OpenFeature or Abseil libraries were bundled" >&2
    exit 1
fi

cat >"$work_dir/src/CMakeLists.txt" <<CMAKE
cmake_minimum_required(VERSION 3.24)
project(split_openfeature_client_consumer LANGUAGES CXX)
find_package($package CONFIG REQUIRED)
add_executable(consumer main.cpp)
target_compile_features(consumer PRIVATE cxx_std_17)
target_link_libraries(consumer PRIVATE split::openfeature_client)
CMAKE
cat >"$work_dir/src/main.cpp" <<'CPP'
#include <chrono>
#include <type_traits>
#include <split/openfeature/client_side.hpp>
static_assert(std::is_constructible_v<split::client_side::OpenFeatureProvider,
                                      const split::client_side::SplitFactory&, std::chrono::milliseconds>);
int main() { return 0; }
CPP
cmake -S "$work_dir/src" -B "$work_dir/build" -G Ninja \
    -DCMAKE_PREFIX_PATH="$provider_prefix;$dependency_prefix" \
    "-D${package}_DIR=$provider_prefix/lib/cmake/$package" \
    -DCMAKE_CXX_STANDARD="${CXX_STANDARD:-17}" -DOPENFEATURE_VERSION=0.1.4
cmake --build "$work_dir/build"
"$work_dir/build/consumer"
