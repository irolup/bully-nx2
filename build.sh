#!/bin/sh
# Builds bully-nx2.nro for Switch 2 inside the ounce-devkit Docker image.
#   ./build.sh          incremental build
#   ./build.sh clean    clean
set -e
cd "$(dirname "$0")"
IMAGE="${OUNCE_IMAGE:-ounce-devkit:latest}"
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:/project" -w /project "$IMAGE" \
  sh -lc "make -j\$(nproc) $*"
