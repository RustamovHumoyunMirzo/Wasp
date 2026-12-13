#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors
#
# android-emulator-run.sh <core build bin dir> <apk>: on a running emulator,
#  1. runs the unit tests (WaspTests, x86_64 build) and HelloWasp from /data/local/tmp;
#  2. installs the HelloWaspAndroid APK (arm64, run through the image's
#     binary translation) and starts it with 120 frames. It must render them all,
#     or, on emulators with only software Vulkan, stop cleanly.
set -uo pipefail
bin="$1"; apk="$2"
status=0
dir=/data/local/tmp/wasp

adb wait-for-device
adb shell rm -rf "$dir"
adb shell mkdir -p "$dir/tmp"
adb push "$bin/." "$dir/" > /dev/null
echo "=== WaspTests on the emulator"
adb shell "cd $dir && TMPDIR=$dir/tmp LD_LIBRARY_PATH=. ./WaspTests" | tail -40 | tee tests.txt
grep -q " 0 failed" tests.txt || { echo "::error::WaspTests failed on the emulator"; status=1; }
echo "=== HelloWasp on the emulator"
adb shell "cd $dir && LD_LIBRARY_PATH=. ./HelloWasp; echo exit=\$?" | tee hello.txt
grep -q "exit=0" hello.txt || { echo "::error::HelloWasp failed on the emulator"; status=1; }

echo "=== HelloWaspAndroid (TheForge / Vulkan)"
adb install -r "$apk"
adb logcat -c
adb shell am start -W -n org.wasp.hellowasp/android.app.NativeActivity --ei frames 120
for _ in $(seq 1 240); do
    adb logcat -d -s HelloWasp:* | grep -qE "frames: |engine creation failed" && break
    sleep 1
done
adb logcat -d -s HelloWasp:* Wasp:* TheForge:* DEBUG:* AndroidRuntime:* | tail -80 | tee app.txt
grep -q "starting on Android" app.txt || { echo "::error::HelloWaspAndroid did not start the engine"; status=1; }
if grep -q "presented: 120," app.txt; then
    echo "HelloWaspAndroid rendered 120 frames"
elif grep -q "no supported GPU" app.txt; then
    echo "::notice title=Android rendering not verified::the emulator has only software Vulkan (SwiftShader), which TheForge ignores; the app stopped cleanly"
else
    echo "::error::HelloWaspAndroid neither presented 120 frames nor stopped cleanly"; status=1
fi
exit $status
