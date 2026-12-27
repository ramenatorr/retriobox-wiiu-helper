#!/usr/bin/env bash
# Builds retriobox-wiiu.rpx in Docker, next to this script.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGE=retriobox-wiiu-build

docker build --platform linux/amd64 -t "$IMAGE" "$HERE"
docker run --rm --platform linux/amd64 \
    -u "$(id -u):$(id -g)" \
    -v "$HERE":/project -w /project \
    "$IMAGE" sh -c 'make clean && make'

shasum -a 256 "$HERE/retriobox-wiiu.rpx" 2>/dev/null || sha256sum "$HERE/retriobox-wiiu.rpx"
