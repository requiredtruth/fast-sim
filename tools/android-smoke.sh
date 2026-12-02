#!/usr/bin/env bash
set -euo pipefail
pkg=dev.fastsim.longroad
mkdir -p build
dump() { adb logcat -d -v threadtime > build/android-smoke.log || true; }
fail() { dump; echo "Android smoke test failed: $*"; grep -E 'LongRoad|Fatal signal|FATAL EXCEPTION|has died|libmain.so' build/android-smoke.log | tail -100 || true; adb shell dumpsys activity activities | tail -80 || true; adb shell dumpsys window | grep -E 'mCurrentFocus|mFocusedApp|mShowingLockscreen' || true; exit 1; }
trap 'dump' EXIT
# Boot completion alone does not mean the setup wizard or keyguard has
# released the activity window. Wait for Android's package manager as well.
adb wait-for-device
boot_ready=false
for attempt in $(seq 1 30); do
  if [[ "$(adb shell getprop sys.boot_completed | tr -d '\r')" == 1 ]] && adb shell pm path android | grep -q '^package:'; then boot_ready=true; break; fi
  sleep 2
done
[[ "$boot_ready" == true ]] || fail "Android services not ready"
prepare_display() {
  adb shell settings put global device_provisioned 1
  adb shell settings put secure user_setup_complete 1
  adb shell svc power stayon true
  adb shell input keyevent KEYCODE_WAKEUP
  adb shell wm dismiss-keyguard || true
  adb shell input keyevent 82
  adb shell input keyevent KEYCODE_HOME
}
check_crash() {
  if grep -Eq 'LongRoad.*(shader error|link error|window initialization failed)|Fatal signal.*(libmain|LongRoad)|Process: dev.fastsim.longroad' build/android-smoke.log; then fail "app or renderer failure"; fi
}
prepare_display
adb uninstall "$pkg" >/dev/null 2>&1 || true
adb install dist/LongRoad.apk
for launch in 1 2; do
  ready=false
  for retry in 1 2; do
    adb shell am force-stop "$pkg"
    prepare_display
    adb logcat -c
    adb shell am start -W -n "$pkg/android.app.NativeActivity"
    for attempt in $(seq 1 35); do
      dump
      check_crash
      if grep -q 'startup: first frame rendered' build/android-smoke.log; then ready=true; break; fi
      if (( attempt > 5 )) && ! adb shell pidof "$pkg" >/dev/null 2>&1; then fail "process died before first frame"; fi
      sleep 2
    done
    [[ "$ready" == true ]] && break
    # Preserve the first failed attempt. Only retry a live process stalled
    # before its window is initialized; crashes and later startup hangs fail.
    if ! grep -q 'startup: initializing window' build/android-smoke.log || grep -q 'startup: loading settings' build/android-smoke.log; then fail "first frame timeout"; fi
    cp build/android-smoke.log "build/smoke-android-launch-${launch}-attempt-${retry}.log"
    adb shell dumpsys window > "build/smoke-android-window-${launch}-attempt-${retry}.log" || true
    echo "Native window initialization stalled; restarting activity (attempt $retry)"
  done
  [[ "$ready" == true ]] || fail "first frame timeout after window retry"
  sleep 5
  dump
  adb shell pidof "$pkg" | grep -E '[0-9]+' || fail "process died after first frame"
  check_crash
  echo "Android cold launch $launch PASS"
done
