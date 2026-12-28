#!/usr/bin/env bash
# Runs everything that can be checked without hardware, inside a container:
#   ./test.sh                unit tests, then draw the pages, then compile the firmware
#   ./test.sh --unit         unit tests only (fast)
#   ./test.sh --coverage     unit tests with line coverage of camper_core (minimum 90%)
#   ./test.sh --screenshots  draw all pages with simulated probes to .build/screenshots/
# Needs only podman (or docker, set CONTAINER=docker).
set -euo pipefail
cd "$(dirname "$0")"

# Pinned: update deliberately, then run this script before using the firmware.
ESPHOME_VERSION=2026.12.2
CONTAINER=${CONTAINER:-podman}
IMAGE_REVISION=2  # raise after a change of tests/Containerfile
IMAGE=camper-test:$ESPHOME_VERSION-$IMAGE_REVISION
CACHE=camper-esphome-cache  # keeps the ESP32 compiler between runs

mkdir -p .build
if ! $CONTAINER image inspect "$IMAGE" >/dev/null 2>&1; then
  $CONTAINER build -q --build-arg ESPHOME_VERSION=$ESPHOME_VERSION -t "$IMAGE" -f tests/Containerfile tests
fi

# label=disable: lets the container read the project on systems with SELinux (Fedora)
# without changing the labels of the files.
run() {
  $CONTAINER run --rm --security-opt label=disable -v "$CACHE:/root/.cache" -v "$PWD:/config" -w /config \
    --entrypoint bash "$IMAGE" -c "$1"
}

unit() {
  run "cmake -S tests -B .build/tests -G Ninja -DCOVERAGE=OFF >/dev/null \
    && cmake --build .build/tests && .build/tests/camper_tests --gtest_brief=1"
}

# Built from scratch in the container: data of older builds would confuse the count.
coverage() {
  run "cmake -S tests -B /tmp/coverage -G Ninja -DCOVERAGE=ON >/dev/null \
    && cmake --build /tmp/coverage --target camper_tests && /tmp/coverage/camper_tests --gtest_brief=1 \
    && gcovr -r components/camper_core --object-directory /tmp/coverage --fail-under-line 90 /tmp/coverage"
}

# Show every page to a simulated display and check the pictures. Needs unit first.
pages() {
  run ".build/tests/camper_pages >.build/pages.txt && python3 tests/render_pages.py .build/pages.txt .build/screenshots"
}

# Compile the firmware. The full output goes to .build/camper.log.
compile() {
  local log=.build/camper.log
  if ! run "esphome compile camper.yaml" >"$log" 2>&1; then
    echo "== camper.yaml FAILED, last lines of $log:"
    grep -E 'error|ERROR' "$log" | head -n 20 || true
    tail -n 5 "$log"
    return 1
  fi
  echo "== camper.yaml"
  grep -E '^(RAM|Flash):' "$log"
}

# The camper only makes outgoing connections and accepts no commands. Refuse firmware
# that contains a part of ESPHome that would change that.
check_closed() {
  local defines=.esphome/build/camper-panel/src/esphome/core/defines.h found
  [ -e "$defines" ] || { echo "== $defines is missing"; return 1; }
  found=$(grep -E 'define USE_(API|WEBSERVER|CAPTIVE_PORTAL|WIFI_AP|MQTT_CRASH_LOG)( |$)' "$defines" || true)
  if [ -n "$found" ]; then
    echo "== the panel can be reached from outside:"
    echo "$found"
    return 1
  fi
  echo "== no listening services in the firmware"
}

case "${1:-}" in
  --unit) unit ;;
  --coverage) coverage ;;
  --screenshots) unit && pages ;;
  "")
    # Without a real secrets.yaml, compile with the example so that the check still works.
    if [ ! -e secrets.yaml ]; then
      cp secrets.yaml.example secrets.yaml
      trap 'rm -f secrets.yaml' EXIT
    fi
    failed=0
    compile & compile_pid=$!
    { unit && pages; } >.build/unit.log 2>&1 || failed=1
    if [ $failed = 1 ]; then tail -n 40 .build/unit.log; else grep -E 'PASSED|pages in' .build/unit.log; fi
    wait $compile_pid || failed=1
    [ $failed = 0 ] && check_closed || exit 1 ;;
  *) sed -n '2,7p' "$0"; exit 2 ;;
esac
echo "All checks passed."
