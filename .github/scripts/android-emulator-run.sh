#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors
#
# android-emulator-run.sh <core build bin dir> <apk>: on a running emulator,
#  1. runs the unit tests (WaspTests, x86_64 build) and HelloWasp from /data/local/tmp;
#  2. installs the HelloWaspAndroid APK (arm64, run through the image's
#     binary translation), renders 120 frames and checks the logged stats.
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
    adb logcat -d -s HelloWasp:I | grep -q "frames: " && break
    sleep 1
done
adb logcat -d -s HelloWasp:* Wasp:* TheForge:* DEBUG:* AndroidRuntime:* | tail -80 | tee app.txt
grep -q "presented: 120," app.txt || { echo "::error::HelloWaspAndroid did not present 120 frames"; status=1; }
exit $status
