#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tmp_dir="$(mktemp -d)"
trap 'rm -rf "$tmp_dir"' EXIT

"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror \
  -I"$repo_root/components/bl0942" \
  "$repo_root/tests/test_bl0942_protocol.cpp" \
  -o "$tmp_dir/test_bl0942_protocol"
"$tmp_dir/test_bl0942_protocol"
