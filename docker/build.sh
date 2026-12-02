#!/bin/bash

# ESP_IDF_VERSION: the environment, then .env (this machine), then
# config/build.env (the defaults); tools/build_env.rb has the same order.
SCRIPT_DIR=$(cd $(dirname $0); pwd)
if [ -z "$ESP_IDF_VERSION" ]; then
    for f in "$SCRIPT_DIR/../.env" "$SCRIPT_DIR/../config/build.env"; do
        [ -f "$f" ] || continue
        ESP_IDF_VERSION=$(sed -n 's/^ESP_IDF_VERSION=\([^#[:space:]]*\).*/\1/p' "$f" | head -n1)
        [ -n "$ESP_IDF_VERSION" ] && break
    done
fi

IDF_VER=${ESP_IDF_VERSION:-v5.5.4}

docker build \
  --build-arg IDF_VER=$IDF_VER \
  --build-arg USER_ID=$(id -u) \
  --build-arg GROUP_ID=$(id -g) \
  -t esp32_build_container:$IDF_VER \
  .