#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors
#
# expect-frames.sh <frames> <command...>: runs a windowed host with --frames.
# Passes when it presented every frame, or when it stopped cleanly because the
# machine has no GPU TheForge supports (hosted CI runners have only software
# Vulkan). Anything else (a crash, missing frames) fails.
set -o pipefail
frames="$1"; shift
out=$(mktemp)
"$@" 2>&1 | tee "$out"
status=${PIPESTATUS[0]}
if grep -q "presented: $frames," "$out" && [ "$status" -eq 0 ]; then
    echo "rendered $frames frames"
    exit 0
fi
if grep -q "no supported GPU" "$out" && [ "$status" -ne 0 ] && [ "$status" -lt 128 ]; then
    echo "::notice title=Rendering not verified::no GPU that TheForge supports on this runner; the host stopped cleanly"
    exit 0
fi
echo "error: expected 'presented: $frames,' (exit code $status)"
exit 1
