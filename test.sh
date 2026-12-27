#!/usr/bin/env bash
# Runs everything that can be checked without hardware, inside a container:
#   ./test.sh                unit tests, then compile the firmware of both nodes
#   ./test.sh --unit         unit tests only (fast)
#   ./test.sh --coverage     unit tests with line coverage of camper_core (minimum 90%)
#   ./test.sh --screenshots  draw all pages with simulated probes to .build/screenshots/
# Needs only podman (or docker, set CONTAINER=docker).
set -euo pipefail
cd "$(dirname "$0")"

# Pinned: update deliberately, then run this script before using the firmware.
ESPHOME_VERSION=2026.12.2
CONTAINER=${CONTAINER:-podman}
IMAGE=camper-test:$ESPHOME_VERSION
CACHE=camper-esphome-cache  # keeps the ESP32 compiler between runs
NODES="io-node screen screen-v3"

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
  run "cmake -S tests -B .build/tests -G Ninja -DCOVERAGE=${1:-OFF} >/dev/null \
    && cmake --build .build/tests && .build/tests/camper_tests --gtest_brief=1"
}

# Compile one node. The full output goes to .build/<node>.log.
compile() {
  local log=.build/$1.log
  if ! run "esphome compile $1.yaml" >"$log" 2>&1; then
    echo "== $1 FAILED, last lines of $log:"
    grep -E 'error|ERROR' "$log" | head -n 20 || true
    tail -n 5 "$log"
    return 1
  fi
  echo "== $1"
  grep -E '^(RAM|Flash):' "$log"
}

# The camper only makes outgoing connections and accepts no commands. Refuse firmware
# that contains a part of ESPHome that would change that.
check_closed() {
  local name found
  for name in camper-io camper-screen camper-screen-v3; do
    found=$(grep -E 'define USE_(API|WEBSERVER|CAPTIVE_PORTAL|WIFI_AP|MQTT_CRASH_LOG)( |$)' \
      ".esphome/build/$name/src/esphome/core/defines.h" || true)
    if [ -n "$found" ]; then
      echo "== $name can be reached from outside:"
      echo "$found"
      return 1
    fi
  done
  echo "== no listening services in the firmware"
}

case "${1:-}" in
  --unit) unit ;;
  --coverage)
    unit ON
    run "gcovr -r components/camper_core --object-directory .build/tests --fail-under-line 90 .build/tests" ;;
  --screenshots)
    run "esphome compile screen-sim.yaml" >.build/screen-sim.log 2>&1 || { tail -n 30 .build/screen-sim.log; exit 1; }
    run "python3 tests/screenshots.py" ;;
  "")
    # Without a real secrets.yaml, compile with the example so that the check still works.
    if [ ! -e secrets.yaml ]; then
      cp secrets.yaml.example secrets.yaml
      trap 'rm -f secrets.yaml' EXIT
    fi
    pids=()
    unit >.build/unit.log 2>&1 & unit_pid=$!
    # The first run installs the compiler. Doing that three times at once would clash.
    if ! run "[ -d /root/.cache/esphome/idf/tools ]"; then compile io-node; fi
    for node in $NODES; do compile "$node" & pids+=($!); done
    failed=0
    wait $unit_pid || failed=1
    tail -n $([ $failed = 1 ] && echo 40 || echo 2) .build/unit.log
    for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
    [ $failed = 0 ] && check_closed || exit 1 ;;
  *) sed -n '2,7p' "$0"; exit 2 ;;
esac
echo "All checks passed."
