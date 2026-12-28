#!/usr/bin/env bash
# Prepares an update for the camper: ./tools/make-update.sh
# Compiles the firmware and puts two files in .build/update/, to be copied to your private
# update address. See docs/updating.md. Never publish them: they contain passwords.
set -euo pipefail
cd "$(dirname "$0")/.."

name=camper-panel file=camper
[ -e secrets.yaml ] || { echo "secrets.yaml is missing: this firmware could never connect."; exit 1; }

IMAGE=ghcr.io/esphome/esphome:$(sed -n 's/^ESPHOME_VERSION=//p' test.sh)
${CONTAINER:-podman} run --rm --security-opt label=disable -v camper-esphome-cache:/root/.cache -v "$PWD:/config" \
  -w /config --entrypoint esphome "$IMAGE" compile camper.yaml

version=$(sed -n 's/^  version: "\(.*\)".*/\1/p' camper.yaml)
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
