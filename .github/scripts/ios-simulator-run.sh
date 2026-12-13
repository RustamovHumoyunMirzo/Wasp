#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors
#
# ios-simulator-run.sh <app bundle> <bundle id> <frames>: boots an iPhone
# simulator, installs the app and runs it with --frames; passes only if the
# app reports that every frame was presented.
set -euo pipefail
app="$1"; bundle="$2"; frames="$3"
udid=$(xcrun simctl list devices available --json | python3 -c '
import json, sys
devices = json.load(sys.stdin)["devices"]
for runtime in sorted(devices, reverse=True):
    if "iOS" not in runtime: continue
    for d in devices[runtime]:
        if d["name"].startswith("iPhone"):
            print(d["udid"]); sys.exit(0)
sys.exit("no iPhone simulator available")')
echo "simulator: $udid"
xcrun simctl boot "$udid" || true
xcrun simctl bootstatus "$udid" -b
xcrun simctl install "$udid" "$app"
out=$(mktemp)
# --console-pty streams the app's stdout/stderr and returns when it exits.
xcrun simctl launch --console-pty --terminate-running-process "$udid" "$bundle" --frames "$frames" 2>&1 | tee "$out" || true
xcrun simctl shutdown "$udid" || true
grep -q "presented: $frames," "$out"
