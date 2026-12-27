#!/usr/bin/env bash
# Prepares an update for the camper: ./tools/make-update.sh io-node|screen|screen-v3
# Compiles that node and puts two files in .build/update/, to be copied to your private
# update address. See docs/updating.md. Never publish them: they contain passwords.
set -euo pipefail
cd "$(dirname "$0")/.."

node=${1:-}
case "$node" in
  io-node) name=camper-io file=io-node ;;
  screen) name=camper-screen file=screen ;;
  screen-v3) name=camper-screen-v3 file=screen ;;
  *) sed -n '2,4p' "$0"; exit 2 ;;
esac
[ -e secrets.yaml ] || { echo "secrets.yaml is missing: this firmware could never connect."; exit 1; }

IMAGE=camper-test:$(sed -n 's/^ESPHOME_VERSION=//p' test.sh)
${CONTAINER:-podman} run --rm --security-opt label=disable -v camper-esphome-cache:/root/.cache -v "$PWD:/config" \
  -w /config --entrypoint esphome "$IMAGE" compile "$node.yaml"

version=$(sed -n 's/^  version: "\(.*\)".*/\1/p' "$node.yaml")
mkdir -p .build/update
cp ".esphome/build/$name/build/firmware.ota.bin" ".build/update/$file-$version.bin"
md5=$(md5sum ".build/update/$file-$version.bin" | cut -d' ' -f1)
cat >".build/update/$file.json" <<JSON
{
  "name": "$name",
  "version": "$version",
  "builds": [{"chipFamily": "ESP32-S3", "ota": {"path": "$file-$version.bin", "md5": "$md5"}}]
}
JSON
echo "Ready in .build/update/: $file.json and $file-$version.bin"
