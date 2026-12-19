#!/usr/bin/env bash
# Builds one installable client-provider archive from a configured and built CMake tree.
#
#   tools/package-release.sh BUILD_DIR [OUT_DIR]
#
# Produces split-openfeature-client-<version>-<system>-<machine>.tar.gz and .sha256.
# The archive is a CMake prefix; Split, OpenFeature, and Abseil remain separate dependencies.
set -euo pipefail

build_dir="${1:-}"
out_dir="${2:-dist}"
[[ -n "$build_dir" ]] || { echo "usage: tools/package-release.sh BUILD_DIR [OUT_DIR]" >&2; exit 2; }
[[ -f "$build_dir/CMakeCache.txt" ]] || { echo "package-release: $build_dir is not a CMake build tree" >&2; exit 2; }
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
product="openfeature_client"
package="split-openfeature-client"
version="$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build_dir/CMakeCache.txt")"
[[ -n "$version" ]] || { echo "package-release: project version is missing" >&2; exit 1; }
system="$(uname -s | tr '[:upper:]' '[:lower:]')"
machine="$(uname -m)"
name="${package}-${version}-${system}-${machine}"
config="${CMAKE_BUILD_TYPE:-$(sed -n 's/^CMAKE_BUILD_TYPE:STRING=//p' "$build_dir/CMakeCache.txt")}"

install_libdir="$(sed -n 's/^CMAKE_INSTALL_LIBDIR:[^=]*=//p' "$build_dir/CMakeCache.txt")"
install_libdir="${install_libdir:-lib}"
install_includedir="$(sed -n 's/^CMAKE_INSTALL_INCLUDEDIR:[^=]*=//p' "$build_dir/CMakeCache.txt")"
install_includedir="${install_includedir:-include}"
install_dataroot="$(sed -n 's/^CMAKE_INSTALL_DATAROOTDIR:[^=]*=//p' "$build_dir/CMakeCache.txt")"
install_dataroot="${install_dataroot:-share}"
for value in "$install_libdir" "$install_includedir" "$install_dataroot"; do
    [[ "$value" != /* && "/$value/" != */../* ]] || {
        echo "package-release: install directories must be relative paths inside the prefix" >&2
        exit 1
    }
done

stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
prefix="$stage/$name"
cmake --install "$build_dir" --prefix "$prefix" --component "$product" ${config:+--config "$config"} >/dev/null

docs="$prefix/$install_dataroot/doc/$package"
[[ -f "$docs/LICENSE" && -f "$docs/THIRD-PARTY.txt" && -f "$docs/CHANGELOG.md" ]] || {
    echo "package-release: license or third-party notices are missing" >&2
    exit 1
}
[[ -f "$prefix/$install_libdir/cmake/$package/$package-config.cmake" ]] || {
    echo "package-release: CMake package config is missing" >&2
    exit 1
}
[[ -f "$prefix/$install_includedir/split/openfeature/client_side.hpp" ]] || {
    echo "package-release: public provider header is missing" >&2
    exit 1
}
compgen -G "$prefix/$install_libdir/libsplit_${product}.*" >/dev/null || {
    echo "package-release: provider library is missing" >&2
    exit 1
}
if find "$prefix" -type f \( -name 'libsplit_commons*' -o -name 'libsplit_client_side*' \
     -o -name 'libopenfeature*' -o -name 'libabsl*' \) | grep -q .; then
    echo "package-release: provider archive must not bundle its dependencies" >&2
    exit 1
fi

cat >"$prefix/MANIFEST.txt" <<MANIFEST
Harness FME OpenFeature C++ client provider
$package              $version
build type             ${config:-unspecified}
platform               $system $machine
requires               split-commons 0.3.x and split-client-side 0.3.x
requires               OpenFeature C++ 0.1.x and Abseil 20250814.x (installed separately)
MANIFEST

mkdir -p "$out_dir"
out_dir="$(cd "$out_dir" && pwd)"
archive="$out_dir/$name.tar.gz"
[[ ! -e "$archive" ]] || { echo "package-release: $archive already exists" >&2; exit 1; }
tar -C "$stage" -czf "$archive" "$name"
(cd "$out_dir" && { sha256sum "$name.tar.gz" 2>/dev/null || shasum -a 256 "$name.tar.gz"; } >"$name.tar.gz.sha256")
echo "$archive"
