#!/bin/sh
# Checks a table of rule cases (or every table in a directory) against a built CLI.
#   tools/rule-cases.sh CLI DICTS [CASES] [--accept] [-- CLI-OPTIONS...]
# CASES (default tests/rules/cases/) is a TSV with the header `rule input expected kind layer`, or a
# directory of them. Every input is translated as its own session (-each; -why for the rows that name a
# rule). `expected` is one of
#   the whole Korean output;
#   rule:dict:<row id>=<target>  some word of the line is chosen by the local rule that the
#                                dictionary row <row id> carries, with that target (the dictionary
#                                translation as -why prints it);
#   rule:L<n>=<target>           the same with the local rule number;
#   rule:cx:<family>:<prio>=<target>  some word or ending of the line takes that target from the
#                                construction row (src/core/dict/builtin/constructions.tsv);
#   rule:pack:<id>=<value>       some word of the line takes that value from the pack row <id>
#                                (its slot's value as the row writes it, docs/packs.md);
#   !rule:dict:<row id>, !rule:cx:<family>:<prio>, !rule:pack:<id>  that rule or row chooses
#                                nothing in the line;
#   has:<text>, lacks:<text>     the whole output holds <text>, or does not.
# DICTS may be a comma-separated list of folders (dicts,PACKDIR loads a pack after the dictionaries).
# `rule` names what the row tests: dict:<row id> or L<n> for a local rule, G<prio> for a global
# rule, cx:<family>:<prio> for a construction row, pack:<id> for a pack row, else <stage>:<name> (sound:, constraint:,
# rewrite:, compose:, normalize:, sense:, ...).
# kind is fix, keep or current. layer is the execution layer that decides the line
# (docs/pipeline-layers.md: local, local-ending, global-stem, global-last, global-ending, lookup,
# defaults, senses, rewrites, compose, normalize, sound, restore, ...); failures are grouped by it.
# Failing rows are reported grouped by layer, each with its rule, input, expected and actual
# value, so that a change in one layer that breaks another layer's rows shows as such.
# --accept rewrites the expected value of every full-output row whose kind is current. --no-current
# fails every row whose kind is current (tests/rules/critical/ takes fix and keep only).
# --documents translates each input as a document of its own, its lines written \n in the input and
# in the expected output (tests/rules/wrapped/); its rows check the whole output only. The words
# after -- are passed to the CLI (--speech strict).
# HDTRANS_CASE_JOBS is the number of CLI processes at a time (default 1).
# Exit: 0 all rows pass, 1 a row fails, 2 invalid arguments or failed CLI.
set -eu
LC_ALL=C; export LC_ALL
[ $# -ge 2 ] || { echo "usage: tools/rule-cases.sh CLI DICTS [CASES] [--accept] [--no-current]" >&2; exit 2; }
cli=$1 dicts=$2; shift 2
here=$(cd "$(dirname "$0")/.." && pwd)
cases=$here/tests/rules/cases accept= nocurrent= documents=
while [ $# -gt 0 ]; do
    case $1 in
        --accept) accept=1 ;;
        --no-current) nocurrent=1 ;;
        --documents) documents=1 ;;
        --) shift; break ;;
        *) cases=$1 ;;
    esac
    shift
done
[ -e "$cases" ] || { echo "no cases at $cases" >&2; exit 2; }
old_ifs=$IFS; IFS=,; set -f
for d in $dicts; do
    [ -d "$d" ] || { echo "no dictionaries at $d" >&2; exit 2; }
done
set +f; IFS=$old_ifs
tmp=$(mktemp -d "${TMPDIR:-/tmp}/hdtrans-rules.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 2' HUP INT TERM
# Lines starting with # (the ids of the rules a table enforces, spec/) precede the header and are
# not rows. A directory holds one table per theme (tests/rules/cases/*.tsv); they are checked together.
src=$cases
if [ -d "$cases" ]; then
    [ -z "$accept" ] || { echo "--accept needs a single file" >&2; exit 2; }
    first=1
    for f in "$cases"/*.tsv; do
        grep -v '^#' "$f" > "$tmp/one.tsv" || true
        head -n 1 "$tmp/one.tsv" | grep -q '^rule	input	expected	kind	layer$' || { echo "bad header in $f" >&2; exit 2; }
        if [ -n "$first" ]; then cat "$tmp/one.tsv"; first=; else tail -n +2 "$tmp/one.tsv"; fi
    done > "$tmp/all.tsv"
    cases=$tmp/all.tsv
else
    grep '^#' "$cases" > "$tmp/notes.tsv" || true
    grep -v '^#' "$cases" > "$tmp/one.tsv" || true
    cases=$tmp/one.tsv
fi
head -n 1 "$cases" | grep -q '^rule	input	expected	kind	layer$' || { echo "bad header in $cases" >&2; exit 2; }
tail -n +2 "$cases" | cut -f 2 > "$tmp/in.txt"
n=$(wc -l < "$tmp/in.txt" | tr -d ' ')
# Inputs are independent sessions: HDTRANS_CASE_JOBS (default 1, at most 8) of them run at a time.
jobs=${HDTRANS_CASE_JOBS:-1}
case $jobs in '' | *[!0-9]*) jobs=1 ;; esac
[ "$jobs" -le 8 ] || jobs=8
[ "$jobs" -ge 1 ] || jobs=1
: > "$tmp/why.txt"
pids=
if [ -n "$documents" ]; then
    # Every document is a process of its own.
    mkdir "$tmp/d"
    awk -v d="$tmp/d" '{ f = d "/" NR ".in"; gsub(/\\n/, "\n"); printf "%s", $0 > f; close(f) }' "$tmp/in.txt"
    w=1
    while [ "$w" -le "$jobs" ]; do
        (
            i=$w
            while [ "$i" -le "$n" ]; do
                "$cli" -dicts "$dicts" "$@" -in "$tmp/d/$i.in" > "$tmp/d/$i.out" || exit 2
                i=$((i + jobs))
            done
        ) &
        pids="$pids $!"
        w=$((w + 1))
    done
    for p in $pids; do wait "$p" || { echo "CLI failed" >&2; exit 2; }; done
    i=1
    while [ "$i" -le "$n" ]; do
        awk 'NR > 1 { printf "\\n" } { printf "%s", $0 } END { print "" }' "$tmp/d/$i.out"
        i=$((i + 1))
    done > "$tmp/out.txt"
else
    # -why costs most of the run and only the rows that name a rule read it: those rows are translated
    # once more with it, and their output must be the same.
    tail -n +2 "$cases" | awk -F '\t' '$3 ~ /^!?rule:/ { print NR }' > "$tmp/why.rows"
    awk 'NR == FNR { want[$1] = 1; next } FNR in want' "$tmp/why.rows" "$tmp/in.txt" > "$tmp/why.in"
    [ "$n" -eq 0 ] || awk -v k="$jobs" -v n="$n" -v d="$tmp" '{ f = d "/in." int((NR - 1) * k / n); print > f }' "$tmp/in.txt"
    p=0
    while [ "$p" -lt "$jobs" ]; do
        if [ -f "$tmp/in.$p" ]; then
            "$cli" -dicts "$dicts" -each "$@" -in "$tmp/in.$p" > "$tmp/out.$p" 2> "$tmp/err.$p" &
            pids="$pids $!"
        fi
        p=$((p + 1))
    done
    for q in $pids; do wait "$q" || { cat "$tmp"/err.* >&2 2> /dev/null; echo "CLI failed" >&2; exit 2; }; done
    if [ -s "$tmp/why.in" ]; then
        "$cli" -dicts "$dicts" -each -why "$@" -in "$tmp/why.in" > "$tmp/why.out" 2> "$tmp/why.raw" ||
            { echo "CLI failed" >&2; exit 2; }
    fi
    p=0
    while [ "$p" -lt "$jobs" ]; do
        [ ! -f "$tmp/out.$p" ] || cat "$tmp/out.$p"
        p=$((p + 1))
    done > "$tmp/out.txt"
    if [ -s "$tmp/why.in" ]; then
        awk 'NR == FNR { want[$1] = 1; next } FNR in want' "$tmp/why.rows" "$tmp/out.txt" | cmp -s - "$tmp/why.out" ||
            { echo "the output with -why differs from the output without it" >&2; exit 2; }
        # WHY lines carry the number of their input; put back the number it has among all rows.
        awk -F '\t' -v OFS='\t' 'NR == FNR { g[FNR] = $1; next } ($1 == "WHY" || $1 == "WHY-PACK") && ($2 in g) { $2 = g[$2]; print }' \
            "$tmp/why.rows" "$tmp/why.raw" > "$tmp/why.txt"
    fi
fi
# The dictionary row id names the rule a row carries; a case may use either.
awk -F '\t' 'FNR == 1 { seen = 0 } !/^#/ && !seen++ { for (i = 1; i <= NF; i++) c[$i] = i; next } /^#/ { next } $c["rule"] != "" && $c["id"] != "" { print $c["id"] "\t" "L" $c["rule"] }' "${dicts%%,*}"/*.tsv > "$tmp/rule-by-id.tsv"
awk -F '\t' -v OFS='\t' -v accept="$accept" -v nocurrent="$nocurrent" -v fixed="$tmp/fixed.tsv" \
    -f "$here/tools/rule-cases.awk" \
 "$tmp/why.txt" "$tmp/out.txt" "$tmp/rule-by-id.tsv" "$cases" || status=$?
[ -z "$accept" ] || cat "$tmp/notes.tsv" "$tmp/fixed.tsv" > "$src"
exit "${status:-0}"
