#!/bin/sh
# Use make regen or make debug first to generate the matching GSU and CPU C sources.
set -eu
cd "$(dirname "$0")/../.."
if [ ! -f build/gen/funcs.h ] || [ ! -f build/gsu/program.c ]; then
    echo 'Generate build/gen and build/gsu first (make regen or make debug).' >&2
    exit 1
fi
mkdir -p build/host
make -j"${JOBS:-6}" -f tools/host/core.mk
code=0
SF_TICKS=${1:-300} build/host/probe >build/host/run.log 2>&1 || code=$?
tail -n 30 build/host/run.log
exit "$code"
