#!/bin/sh
# Fails when a file that git tracks, or would add, holds a word that is not to be published, and shows where.
#   scripts/checkRelease.sh <file of words>
# The file has a regular expression a line; letter case does not count. It is no part of the repository, since it holds
# the very words.
set -eu
unset CDPATH

fail() {
	echo "checkRelease.sh: $*" >&2
	exit 1
}

[ $# = 1 ] || fail "usage: scripts/checkRelease.sh <file of words>"
words=$1
cd "$(dirname "$0")/.."
[ -f "$words" ] || fail "there is no $words; write one, a word or path a line that must not be published"
grep -q . "$words" || fail "$words is empty"
if grep -qxE '[[:space:]]*' "$words"; then fail "$words has an empty line, which every text matches"; fi
files=$(git ls-files --cached --others --exclude-standard) || fail "this takes a git checkout"

status=0
git grep --untracked -nIiE -f "$words" -- . || status=$?
[ $status -le 1 ] || fail "git grep could not search"
named=0
echo "$files" | grep -niE -f "$words" || named=$?
[ $named -le 1 ] || fail "grep could not search the names of the files"
if [ $status = 0 ] || [ $named = 0 ]; then fail "the lines above hold a word of $words"; fi
echo "no word of $words in $(echo "$files" | wc -l) files"
