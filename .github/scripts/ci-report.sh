#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 The Wasp Authors
#
# ci-report.sh: after a failed step, prints the interesting lines of the
# failed step's log (ci-logs/, written by ci-run.sh) as error annotations.
cd "${GITHUB_WORKSPACE:-.}" || exit 0
[ -f ci-logs/failed.txt ] || exit 0
pattern='error|Error|ERROR|FAILED|Failed|fatal|undefined reference|undefined symbol|warning:|warning C|Assertion|Segmentation|Sanitizer|runtime error|not found|No such file|\*\*\*'
while read -r line; do
    name="${line%%:*}"
    log="ci-logs/$name.log"
    [ -f "$log" ] || continue
    # Matching lines first (deduplicated), then the log's tail for context.
    { grep -E "$pattern" "$log" | grep -vE 'Node\.js|^-- |warning: unused-command-line' | awk '!seen[$0]++' | head -60
      echo "----- last lines -----"
      tail -n 25 "$log"; } > ci-logs/summary.txt
    # One annotation per 12 lines; GitHub shows up to 10 error annotations per step.
    split -l 12 ci-logs/summary.txt ci-logs/chunk.
    n=0
    for chunk in ci-logs/chunk.*; do
        n=$((n + 1))
        [ "$n" -le 10 ] || break
        body=$(sed -e 's/%/%25/g' "$chunk" | awk 'BEGIN{ORS="%0A"} {print}')
        echo "::error title=$name ($n)::$body"
    done
    rm -f ci-logs/chunk.*
done < ci-logs/failed.txt
