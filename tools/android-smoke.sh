#!/usr/bin/env bash
set -euo pipefail
pkg=dev.fastsim.longroad
mkdir -p build
dump() { adb logcat -d -v threadtime > build/android-smoke.log || true; }
fail() { dump; echo "Android smoke test failed: $*"; grep -E 'LongRoad|Fatal signal|FATAL EXCEPTION|has died|libmain.so' build/android-smoke.log | tail -100 || true; exit 1; }
trap 'dump' EXIT
adb uninstall "$pkg" >/dev/null 2>&1 || true
adb install dist/LongRoad.apk
for launch in 1 2; do
  adb shell am force-stop "$pkg"
  adb logcat -c
  adb shell am start -W -n "$pkg/android.app.NativeActivity"
  ready=false
  for attempt in $(seq 1 90); do
    dump
    if grep -Eq 'LongRoad.*(shader error|link error|window initialization failed)' build/android-smoke.log; then fail "renderer initialization"; fi
    if grep -q 'startup: first frame rendered' build/android-smoke.log; then ready=true; break; fi
    if (( attempt > 5 )) && ! adb shell pidof "$pkg" >/dev/null 2>&1; then fail "process died before first frame"; fi
    sleep 2
  done
  [[ "$ready" == true ]] || fail "first frame timeout"
  sleep 5
  dump
  adb shell pidof "$pkg" | grep -E '[0-9]+' || fail "process died after first frame"
  if grep -Eq 'LongRoad.*(shader error|link error)|Fatal signal.*(libmain|LongRoad)|Process: dev.fastsim.longroad' build/android-smoke.log; then fail "app crash"; fi
  echo "Android cold launch $launch PASS"
done
