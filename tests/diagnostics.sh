#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for mcu in MPC56x MPC5566 MPC5674F MPC5676R MPC5777C; do
    "${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Wno-unknown-pragmas -D"$mcu" \
        -Iapps/ProgramKernel -Ilibraries/ICANDriver/include -Ilibraries/IFlashDriver/include \
        tests/diagnostics.cpp apps/ProgramKernel/{Diagnostics,KernelMemory,IsoTp,LZ4,SHA256}.cpp \
        -o "$tmp/test"
    "$tmp/test" "$mcu"
    echo "$mcu diagnostics passed"
done
