#!/bin/bash
# maintainer @wyattearp
#   (no args)             interactive shell
#   build-clean [target]  wipe /project/build and rebuild (all targets, or one)
#   <anything else>       run as a bash command
set -euo pipefail

if [ -z "${1:-}" ]; then
    exec bash
elif [ "$1" == "build-clean" ]; then
    rm -rf /project/build
    cmake -S /project -B /project/build
    cmake --build /project/build --parallel "$(nproc)" ${2:+--target "$2"}
else
    echo "Running $1"
    set -x
    bash -c "$1"
fi
