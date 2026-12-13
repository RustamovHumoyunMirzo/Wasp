#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors
#
# ci-run.sh <name> <command...>: runs a CI step, keeping its output in
# ci-logs/<name>.log for ci-report.sh (which turns failures into annotations
# that the run page shows without signing in).
set -o pipefail
name="$1"
shift
# Logs live at the workspace root, whatever the step's working directory.
logs="${GITHUB_WORKSPACE:-$PWD}/ci-logs"
mkdir -p "$logs"
echo "+ $*" | tee "$logs/$name.log"
"$@" 2>&1 | tee -a "$logs/$name.log"
status=${PIPESTATUS[0]}
if [ "$status" -ne 0 ]; then
    echo "$name: exit code $status" >> "$logs/failed.txt"
fi
exit "$status"
