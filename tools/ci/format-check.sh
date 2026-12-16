#!/usr/bin/env bash
set -euo pipefail
PIP_BREAK_SYSTEM_PACKAGES=1 pip3 install -q clang-format
git ls-files 'include/*' 'src/*' 'tests/*' | grep -E '\.(cpp|hpp|h)$' | \
    xargs clang-format --dry-run --Werror
