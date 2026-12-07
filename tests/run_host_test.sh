#!/bin/bash
# Builds gateway/ai.h on the PC and checks it against the Python tools on every mock session.
#   bash tests/run_host_test.sh [sessions_dir]     (sessions_dir is relative to tests/)
#   PYTHON=/path/to/python bash tests/run_host_test.sh   to pick the Python explicitly
set -e -o pipefail
cd "$(dirname "$0")"

# Python with numpy: $PYTHON if set, else the active venv's python (a Windows venv has no
# python3.exe), else python3, else python.
if [ -z "$PYTHON" ]; then
  if [ -n "$VIRTUAL_ENV" ]; then PYTHON=python
  elif command -v python3 >/dev/null; then PYTHON=python3
  else PYTHON=python; fi
fi

# Git Bash on Windows: the compiler and the test program need the compiler's own folder first
# in PATH, otherwise they can load Git's DLLs ("ld returned 116 exit status"). Only these two
# commands get it, because that folder (e.g. MSYS2 ucrt64/bin) may also hold a python without numpy.
CXX_PATH="$(dirname "$(command -v g++)"):$PATH"
BIN=${TMPDIR:-/tmp}/ai_host_test
PATH="$CXX_PATH" g++ -std=c++17 -O2 -I shim -I ../gateway ai_host_test.cpp -o "$BIN"

fail=0
for f in ${1:-../ml/mock/sessions}/*.csv; do
  PATH="$CXX_PATH" "$BIN" "$f" > ${TMPDIR:-/tmp}/ai_c_out.csv
  if ! out=$("$PYTHON" compare_with_python.py ${TMPDIR:-/tmp}/ai_c_out.csv "$f"); then fail=1; fi
  echo "$(basename $f): $out"
done
[ $fail = 0 ] && echo "ALL PASS" || { echo "SOME FAILED"; exit 1; }
