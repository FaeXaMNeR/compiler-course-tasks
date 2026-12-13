#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
FRONTEND="$ROOT/build/frontend"
RUNTIME="$ROOT/runtime"

OPT_LEVEL="-O0"
SOURCE="$ROOT/examples/myprogram.ilyxa"

usage() {
    echo "usage: $0 [-O0|-O1] [file.ilyxa]" >&2
    exit 2
}

for arg in "$@"; do
    case "$arg" in
        -O0|-O1) OPT_LEVEL="$arg" ;;
        -h|--help) usage ;;
        *.ilyxa) SOURCE="$arg" ;;
        *) usage ;;
    esac
done

if [[ ! -x "$FRONTEND" ]]; then
    echo "frontend not found: $FRONTEND" >&2
    echo "build it first: cmake -S . -B build && cmake --build build -j" >&2
    exit 2
fi
if [[ ! -f "$SOURCE" && "$SOURCE" != /* ]]; then
    SOURCE="$ROOT/$SOURCE"
fi
if [[ ! -f "$SOURCE" ]]; then
    echo "source not found: $SOURCE" >&2
    exit 2
fi

WORK="$ROOT/ilyxa-build"
mkdir -p "$WORK"
C_FILE="$WORK/program.c"
OBJ_FILE="$WORK/program.o"
BIN_FILE="$WORK/program"

echo "[1/4] frontend $OPT_LEVEL: $SOURCE"
"$FRONTEND" "$SOURCE" "$OPT_LEVEL" -femit-c="$C_FILE"

echo "[2/4] gcc -O0 -> object"
gcc -O0 -std=c11 -I "$RUNTIME" -c "$C_FILE" -o "$OBJ_FILE"

echo "[3/4] g++ -O0 + ilyxa_vm -> binary"
g++ -O0 -I "$RUNTIME" "$OBJ_FILE" "$RUNTIME/ilyxa_vm.cpp" -o "$BIN_FILE"

echo "[4/4] run: $BIN_FILE"
"$BIN_FILE"
