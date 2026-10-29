#!/usr/bin/env bash
# Fails when internal run names or cluster paths appear in the repo, which goes public in December.
#   tools/check_public.sh            # tracked files
#   tools/check_public.sh --history  # also every line ever committed
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"

PATTERN='blind_wk|b12a1|b10ws|M0C1T2|M250C3|/gpfs/|eey119'
SPEC=(-- . ':(exclude)tools/check_public.sh' ':(exclude)external')
FOUND=0

if git grep -nIE "$PATTERN" "${SPEC[@]}"; then
    FOUND=1
fi

if [ "${1:-}" = "--history" ]; then
    if git log --all -p --format='commit %h' "${SPEC[@]}" | grep -nE "^[+-].*($PATTERN)"; then
        FOUND=1
    fi
fi

if [ "$FOUND" -eq 0 ]; then
    echo "check_public: clean"
else
    echo "check_public: internal names found (above)" >&2
fi
exit "$FOUND"
