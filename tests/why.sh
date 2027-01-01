#!/bin/sh
set -eu
export HDTRANS_CACHE_DIR=off
cli=$1
tmp=$(mktemp -d "${TMPDIR:-/tmp}/hdtrans-why.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$tmp/dicts" "$tmp/ehnd" "$tmp/home"
export HOME=$tmp/home
printf 'key\tko\tpos\tsem\tgram\tdict\trule\tid\n学生\t학생\tN110\t\t\tGN\t0\t1\n' > "$tmp/dicts/base.tsv"
printf '魔導具\t学生\t1\t0\n' > "$tmp/ehnd/PreFilter_test.txt"
printf '학생\t마도구\t1\t0\n' > "$tmp/ehnd/PostFilter_test.txt"
printf '魔導具' > "$tmp/input"
"$cli" -dicts "$tmp/dicts" -userdict '' -ehnd "$tmp/ehnd" -in "$tmp/input" > "$tmp/plain" 2> "$tmp/plain-err"
"$cli" -dicts "$tmp/dicts" -userdict '' -ehnd "$tmp/ehnd" -why -in "$tmp/input" > "$tmp/why" 2> "$tmp/logs"
cmp "$tmp/plain" "$tmp/why"
[ "$(cat "$tmp/why")" = 마도구 ]
[ ! -s "$tmp/plain-err" ]
grep -F '[REQUEST] 魔導具' "$tmp/logs" > /dev/null
grep -F 'PreFilter : [PreFilter_test.txt:0]' "$tmp/logs" > /dev/null
grep -F '[PRE] 学生' "$tmp/logs" > /dev/null
grep -F '[TRANS] 학생' "$tmp/logs" > /dev/null
grep -F 'PostFIlter : [PostFilter_test.txt:0]' "$tmp/logs" > /dev/null
grep -F '[POST] 마도구' "$tmp/logs" > /dev/null
"$cli" -dicts "$tmp/dicts" -userdict '' -ehnd "$tmp/ehnd" -why -stages "$tmp/stages" -in "$tmp/input" > "$tmp/staged" 2> "$tmp/staged-logs"
cmp "$tmp/plain" "$tmp/staged"
grep -F 'PreFilter : [PreFilter_test.txt:0]' "$tmp/staged-logs" > /dev/null
# The split note (spec/words.md, LEX-6722): one WHY-SPLIT line per Japanese token with the
# cost table, none without the table or without -why, and the same output either way.
printf 'ビザ\t비자\tN110\t\t\tGN\t0\t2\n' >> "$tmp/dicts/base.tsv"
printf 'ビザー' > "$tmp/kana"
"$cli" -dicts "$tmp/dicts" -userdict '' -ehnd '' -why -in "$tmp/kana" > "$tmp/kana-bare" 2> "$tmp/kana-bare-logs"
! grep -F 'WHY-SPLIT' "$tmp/kana-bare-logs" > /dev/null
cp "$2" "$tmp/dicts/seg-costs.tsv"
"$cli" -dicts "$tmp/dicts" -userdict '' -ehnd '' -in "$tmp/kana" > "$tmp/kana-plain" 2> "$tmp/kana-plain-logs"
"$cli" -dicts "$tmp/dicts" -userdict '' -ehnd '' -why -in "$tmp/kana" > "$tmp/kana-why" 2> "$tmp/kana-logs"
cmp "$tmp/kana-plain" "$tmp/kana-why"
cmp "$tmp/kana-bare" "$tmp/kana-why"
[ ! -s "$tmp/kana-plain-logs" ]
[ "$(grep -c '^WHY-SPLIT' "$tmp/kana-logs")" = 1 ]
grep '^WHY-SPLIT	1	0	ビザー	search [0-9]*: ビザ/N110=비자 (word [0-9]*) | ー/' "$tmp/kana-logs" > /dev/null
# A gloss longer than the note shows is cut at a character: the line stays UTF-8.
printf 'ロングワード\tx가나다라마바사아자차카타\tN110\t\t\tGN\t0\t3\n' >> "$tmp/dicts/base.tsv"
printf 'ロングワード' > "$tmp/long"
"$cli" -dicts "$tmp/dicts" -userdict '' -ehnd '' -why -in "$tmp/long" > "$tmp/long-why" 2> "$tmp/long-logs"
grep '^WHY-SPLIT' "$tmp/long-logs" > "$tmp/long-notes"
iconv -f UTF-8 -t UTF-8 "$tmp/long-notes" > /dev/null
grep -F 'ロングワード/N110=x가나다라마바사 (' "$tmp/long-notes" > /dev/null
# The segment that unread kana leave with a defect (LEX-8921) and the kana left out of the translation (LEX-8922).
printf 'ん\t\tQ110\t\t\tGN\t0\t4\nだ\t이다\tP200\t\t\tGN\t0\t5\n' >> "$tmp/dicts/base.tsv"
printf '学生学生ぬよんだ' > "$tmp/unread"
"$cli" -dicts "$tmp/dicts" -userdict '' -in "$tmp/unread" > "$tmp/unread-plain" 2> "$tmp/unread-plain-logs"
"$cli" -dicts "$tmp/dicts" -userdict '' -why -in "$tmp/unread" > "$tmp/unread-why" 2> "$tmp/unread-logs"
cmp "$tmp/unread-plain" "$tmp/unread-why"
[ ! -s "$tmp/unread-plain-logs" ]
[ "$(grep '^WHY-DEFECT' "$tmp/unread-logs")" = 'WHY-DEFECT	1	0	0:6	armed	学生/N110 | [ぬ/snd | よ/snd] | ん/Q110* | だ/P200' ]
[ "$(grep '^WHY-DROP' "$tmp/unread-logs")" = 'WHY-DROP	1	0	0	0:12	ぬよん	生	だ' ]
printf 'PASS CLI -why filter logs, split, defect and drop notes and unchanged stdout\n'
