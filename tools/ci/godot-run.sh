#!/usr/bin/env bash
# Runs a Godot command (the editor or an exported app) and fails it when Godot reports a script
# error. Godot can exit 0 after one, for example "--import" with a script that does not compile.
#
#   tools/ci/godot-run.sh [--expect <text>] <command> [<argument>...]
#
#   --expect  the output must also contain this text, e.g. a line that the command prints only
#             once it got to the end
#
# The command's output (stdout and stderr together) is shown as it arrives. The exit status is the
# command's own when that is not 0. It is 1 when the output contains "SCRIPT ERROR" or
# "Parse Error", or lacks the expected text. Other "ERROR:" lines are not failures: Godot prints
# some on machines that are fine, for example about OpenXR where there is no headset.
#
# It sets no time limit, so the caller has to. An app whose self-check script does not compile
# never quits.
set -euo pipefail

die() {
    echo "godot-run.sh: $*" >&2
    exit 1
}

usage="usage: godot-run.sh [--expect <text>] <command> [<argument>...]"
expect=""
if [ "${1:-}" = --expect ]; then
    [ "$#" -ge 2 ] && [ -n "$2" ] || die "$usage"
    expect="$2"
    shift 2
fi
[ "$#" -ge 1 ] || die "$usage"

log="$(mktemp)"
trap 'rm -f "$log"' EXIT

status=0
"$@" 2>&1 | tee "$log" || status=$?
[ "$status" -eq 0 ] || {
    echo "godot-run.sh: the command exited with status $status" >&2
    exit "$status"
}

# -a: a stray non-text byte in the output must not hide the lines around it.
if grep -a -q -e 'SCRIPT ERROR' -e 'Parse Error' "$log"; then
    die "the output reports a script error"
fi
if [ -n "$expect" ] && ! grep -a -q -F -e "$expect" "$log"; then
    die "the output does not contain '$expect'"
fi
