#!/bin/sh
# --documents: every input line is a document of its own (\n breaks its lines) and translates as it does
# in a run of its own. The second row would read its name from the first if the rows were one document, and
# the first row would lose it if each line were a document; the same for the word broken in the third row.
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
printf '%s\n' 'ひかりさんが来た。\nひかりは誰？' 'ひかりは誰？' '声が届\nかない。' 'かない。' > "$tmp/in"
for options in '' -wrapped; do
    "$cli" -dicts "$tmp/dicts.hdsnap" -documents $options -in "$tmp/in" > "$tmp/out"
    : > "$tmp/want"
    while IFS= read -r row; do
        printf '%s\n' "$row" | awk '{ gsub(/\\n/, "\n"); printf "%s", $0 }' > "$tmp/doc"
        "$cli" -dicts "$tmp/dicts.hdsnap" $options -in "$tmp/doc" > "$tmp/doc.out"
        awk 'NR > 1 { printf "\\n" } { printf "%s", $0 } END { print "" }' "$tmp/doc.out" >> "$tmp/want"
    done < "$tmp/in"
    cmp "$tmp/want" "$tmp/out"
    [ "$(wc -l < "$tmp/out" | tr -d ' ')" = 4 ]
done
[ "$(sed -n 1p "$tmp/out")" != "$(sed -n 2p "$tmp/out")" ]
printf '%s\n' '雨だ。' > "$tmp/context"
for other in -each -raw -propose-names "-context $tmp/context" "-stages $tmp/stages"; do
    status=0
    "$cli" -dicts "$tmp/dicts.hdsnap" -documents $other -in "$tmp/in" > /dev/null 2>&1 || status=$?
    [ "$status" = 2 ]
done
