#!/usr/bin/env bash
# Works out which parts of the pipeline a CI run needs, from the files it changes.
#
#   tools/ci/changes.sh
#
# A pull request runs only the parts whose inputs it changes. Every other event (a push to main,
# a tag, a manual run) runs everything, so whatever is published has passed the whole pipeline.
# Anything this script cannot work out counts as changed: it may run too much, never too little.
#
# Reads GITHUB_EVENT_NAME (GitHub Actions sets it). For a pull request, GitHub checks out a merge
# commit whose first parent is the tip of the base branch, so "HEAD^1..HEAD" is exactly what the
# merge would change. The checkout needs fetch-depth: 2 for that parent to be there.
#
# Prints "key=value" lines, to $GITHUB_OUTPUT when that is set, else to stdout:
#
#   display  true when the Godot display bridge must be built and tested: it changed, or
#            something it builds from did (shared/, the state API server its live smoke test
#            runs, the CI scripts and workflows)
#   core     true when the orchestrator, the images and the smoke tests must run: anything
#            changed outside display/ and docs/, which none of them build from
#   files    how many changed files were looked at ("all" when everything runs regardless)
set -euo pipefail

die() {
    echo "changes.sh: $*" >&2
    exit 1
}

event="${GITHUB_EVENT_NAME:-}"
[ -n "$event" ] || die "GITHUB_EVENT_NAME is not set"

display=true core=true files=all

if [ "$event" = pull_request ]; then
    if ! git rev-parse -q --verify 'HEAD^2' >/dev/null; then
        echo "changes.sh: HEAD is not a merge commit, so running everything" >&2
    # --no-renames lists both sides of a move, so a file moved out of a directory still counts there.
    elif ! changed="$(git diff --no-renames --name-only 'HEAD^1' HEAD)"; then
        echo "changes.sh: cannot diff against the base branch, so running everything" >&2
    elif [ -z "$changed" ]; then
        echo "changes.sh: the pull request changes no files, so running everything" >&2
    else
        display=false core=false files=0
        while IFS= read -r path; do
            files=$((files + 1))
            case "$path" in
                display/* | shared/* | stateapi-container/* | tools/ci/* | .github/workflows/*) display=true ;;
            esac
            case "$path" in
                display/* | docs/*) ;;
                *) core=true ;;
            esac
        done <<<"$changed"
    fi
fi

emit() {
    printf '%s=%s\n' \
        display "$display" \
        core "$core" \
        files "$files"
}

if [ -n "${GITHUB_OUTPUT:-}" ]; then
    emit >>"$GITHUB_OUTPUT"
else
    emit
fi
