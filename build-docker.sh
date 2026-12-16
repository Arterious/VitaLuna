#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
IMAGE="vitasdk/vitasdk@sha256:84c96c1668e25b4c5ac20412fba049f54afbaf6bb042fa8024b8197f34249b2c"
command -v docker >/dev/null || { echo 'Docker is required for this build method.' >&2; exit 1; }
docker pull "$IMAGE"
docker image inspect "$IMAGE" --format '{{json .RepoDigests}}' > SDK-image.txt
docker run --rm --user "$(id -u):0" -e HOME=/tmp -v "$PWD:/workspace" -w /workspace "$IMAGE" bash build.sh 2>&1 | tee build.log
