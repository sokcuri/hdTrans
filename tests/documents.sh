#!/bin/sh
# --documents: every input line is a document of its own (\n breaks its lines) and translates as it does
# in a run of its own, so a later document reads nothing of an earlier one.
set -eu
export HDTRANS_CACHE_DIR=off
cli=$1
dicts=$2
tmp=$(mktemp -d "${TMPDIR:-/tmp}/hdtrans-documents.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$tmp/home"
export HOME=$tmp/home
"$cli" -dicts "$dicts" --compile-snapshot "$tmp/dicts.hdsnap" > /dev/null
printf '%s\n' '彼は学生だ。\n昨日、学校へ行った。' '「行くよ」\n\n彼女はそう言った。' '雨だ。' > "$tmp/in"
for options in '' -wrapped; do
    "$cli" -dicts "$tmp/dicts.hdsnap" -documents $options -in "$tmp/in" > "$tmp/out"
    : > "$tmp/want"
    while IFS= read -r row; do
        printf '%s\n' "$row" | awk '{ gsub(/\\n/, "\n"); printf "%s", $0 }' > "$tmp/doc"
        "$cli" -dicts "$tmp/dicts.hdsnap" $options -in "$tmp/doc" > "$tmp/doc.out"
        awk 'NR > 1 { printf "\\n" } { printf "%s", $0 } END { print "" }' "$tmp/doc.out" >> "$tmp/want"
    done < "$tmp/in"
    cmp "$tmp/want" "$tmp/out"
    [ "$(wc -l < "$tmp/out" | tr -d ' ')" = 3 ]
done
for other in -each -raw -propose-names; do
    if "$cli" -dicts "$tmp/dicts.hdsnap" -documents "$other" -in "$tmp/in" > /dev/null 2>&1; then exit 1; fi
done
