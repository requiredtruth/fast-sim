#!/usr/bin/env bash
set -euo pipefail
pkg=dev.fastsim.longroad
mkdir -p build
adb uninstall "$pkg" >/dev/null 2>&1 || true
adb install dist/LongRoad.apk
for launch in 1 2; do
  adb shell am force-stop "$pkg"
  adb logcat -c
  adb shell am start -W -n "$pkg/android.app.NativeActivity"
  ready=false
  for attempt in $(seq 1 75); do
    adb logcat -d -v brief > build/android-smoke.log
    if grep -q 'startup: first frame rendered' build/android-smoke.log; then ready=true; break; fi
    if grep -Eq 'Fatal signal.*(libmain|LongRoad)|FATAL EXCEPTION.*dev.fastsim.longroad' build/android-smoke.log; then break; fi
    sleep 2
  done
  if [[ "$ready" != true ]]; then tail -150 build/android-smoke.log; exit 1; fi
  sleep 5
  adb logcat -d -v brief > build/android-smoke.log
  adb shell pidof "$pkg" | grep -E '[0-9]+'
  if grep -Eq 'Fatal signal|FATAL EXCEPTION|shader error|link error' build/android-smoke.log; then tail -150 build/android-smoke.log; exit 1; fi
  echo "Android cold launch $launch PASS"
done
