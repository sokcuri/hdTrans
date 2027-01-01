#!/usr/bin/env python3
"""Reads the segments of a token that the word search leaves with a defect (the WHY-DEFECT records of --why, spec
LEX-8921): checks a build that reads unread kana again against the build before it, and counts unread kana.

  tools/defects.py check BASE-CLI BASE-DICTS CLI DICTS FILE... [--types T1,T3,T2] [-- CLI-OPTIONS...]
  tools/defects.py census LOG[=DOCS]...
  tools/defects.py --self-test

check translates each FILE with both builds and --why and prints what breaks an invariant of such a reading:
  I1  a line changes only where a word of an armed segment of the base (one with an unread kana) is read otherwise
  I2  every firm cut of the base stays, and every word outside its armed segments keeps its span and its row
  I3  in a segment that changes fewer kana are unread, no character that a row covered is uncovered, and the line
      leaves out no kana that the base wrote (WHY-DROP)
  I4  the change of a segment is one join that covers a whole run and ends inside no other; no other word of the
      segment changes:
        T1  the word before the run goes on over it as a conjugated word whose stem has a kanji and lies in that word
        T3  a word starts with the run: to its end a conjugated word, or one with a kanji or four characters, and past
            it a conjugated word whose stem lies in the run; no name
        T2  the word before the run is cut and a word starts at the cut
      --types names the joins to expect (default all three).
CLI-OPTIONS say how both builds read FILE: --each for lines of their own, --wrapped for captions, none for a document.
It prints the joins (type, file:line, words before -> after) and their number. Exit: 0 nothing broken, 1 something
broken, 2 invalid arguments or a failed CLI.

census counts the runs of unread kana in --why logs (their WHY-DEFECT lines are enough): documents, lines, the run, the
pieces before and after it (surface/part, - for the end of the token) with the documents of each pair, and the first
line of up to five documents; most documents first. DOCS names the document of each input line, one per line (a name
is one document in all logs); without it every line is a document.
"""
import bisect
import os
import re
import subprocess
import sys
import tempfile
from collections import Counter, defaultdict

TYPES = ("T1", "T3", "T2")
UNREAD = ("snd", "gap", "unk", "")  # the part codes of text that no row reads
HIRAGANA = re.compile("[ぁ-ゖ]")
KANJI = re.compile("[一-鿿㐀-䶿々]")
CONJUGATED = re.compile(r".[478].*[&$%][0-9A-Za-z]{2}@")  # a row of a class that conjugates, with the marker for its ending
STEM_ONLY = " stem-only"            # after the row of a word that stands in a split without an ending


class Reading:
    """What the records of one WHY-LINE say; the tokens are keyed by chunk and order."""

    def __init__(self, line):
        self.line = line
        self.tokens = {}    # key: (text, [(start, end, row)]), in characters
        self.numbers = {}   # key: the number of the token in the other records, for one with a segment
        self.stems = {}     # (number of the chunk, number of the token, byte): the word there without its ending
        self.segments = {}  # key: [(start, end, armed, [(run start, run end)])], in characters
        self.dropped = {}   # (chunk, token, byte): the run it belongs to


def split_path(text, cell):
    """The words [(start, end, row)] of a WHY-SPLIT path (`search 200: 急い/M431=… (word 100) | …`) of a token."""
    labels, words, at = cell.split(": ", 1)[1].split(" | "), [], 0
    while labels:
        label = labels.pop(0)
        # The word may hold a / of its own: its row starts after the last one up to which the label is the text.
        end = at + label.rfind("/", 1, len(os.path.commonprefix((text[at:], label))) + 1)
        if end <= at:
            raise ValueError(f"no word at {at} of {text}: {label}")
        # A gloss may hold the separator: the next label starts with the text after this word.
        while labels and not (label.endswith(")") and labels[0].startswith(text[end:end + 1] or "\0")):
            label += " | " + labels.pop(0)
        cost = label.rindex(" (")
        words.append((at, end, label[end - at + 1:cost] + (STEM_ONLY if " stem-only " in label[cost:] else "")))
        at = end
    return words


def defect_pieces(cell):
    """([(surface, part)], [(first, past last) piece of a run]) of the pieces of a WHY-DEFECT record."""
    pieces, runs = [], []
    for k, piece in enumerate(cell.split(" | ")):
        if piece.startswith("[") and not piece.startswith("[/"):
            piece = piece[1:]
            runs.append((k, k))
        if piece.endswith("]"):
            piece = piece[:-1]
            runs[-1] = (runs[-1][0], k + 1)
        surface, _, part = piece.rstrip("*").rpartition("/")
        pieces.append((surface, part))
    return pieces, runs


def readings(log):
    """The Readings of a --why log, in order."""
    out, last = [], None
    for row in log.split("\n"):
        cells = row.split("\t")
        if cells[0] == "WHY-LINE":
            out.append(Reading(int(cells[1])))
            last = None
        elif cells[0] == "WHY-SPLIT":
            tokens, chunk = out[-1].tokens, int(cells[2])
            key = (chunk, sum(1 for c, _ in tokens if c == chunk))
            tokens[key] = (cells[3], split_path(cells[3], cells[4]))
        elif cells[0] == "WHY":
            token, start = map(int, cells[4].split(":"))
            out[-1].stems[int(cells[2]), token, start] = cells[5]
        elif cells[0] == "WHY-DEFECT":
            reading, chunk = out[-1], int(cells[2])
            token, start = map(int, cells[3].split(":"))
            pieces, runs = defect_pieces(cells[5])
            # The split records do not number the tokens: the segment belongs to the next one that holds its pieces.
            if last is None or last[:2] != (chunk, token):
                last = (chunk, token, last[2] + 1 if last is not None and last[0] == chunk else 0)
            k = last[2]
            while True:
                if (chunk, k) not in reading.tokens:
                    raise ValueError(f"no split holds {row}")
                text, words = reading.tokens[chunk, k]
                at = len(text.encode()[:start].decode(errors="replace"))
                cuts = [at]
                for surface, _ in pieces:
                    cuts.append(cuts[-1] + len(surface))
                if text[at:cuts[-1]] == "".join(s for s, _ in pieces) and {(a, b) for a, b in zip(cuts, cuts[1:])} <= {w[:2] for w in words}:
                    break
                k += 1
            last = (chunk, token, k)
            reading.numbers[chunk, k] = token
            reading.segments.setdefault((chunk, k), []).append((at, cuts[-1], cells[4] == "armed", [(cuts[a], cuts[b]) for a, b in runs]))
        elif cells[0] == "WHY-DROP":
            token, start = map(int, cells[4].split(":"))
            for c in cells[5]:
                out[-1].dropped[int(cells[2]), token, start] = cells[5]
                start += len(c.encode())
    return out


def part(row):
    return row.split("=", 1)[0]


def conjugated(row):
    return bool(CONJUGATED.match(row)) and not row.endswith(STEM_ONLY)


def unread(text, words):
    """The characters of words that no row reads, and the unread hiragana among them."""
    bare = {i for a, b, row in words if part(row) in UNREAD for i in range(a, b)}
    return bare, {i for i in bare if HIRAGANA.match(text[i])}


def join_of(text, before, after, runs, stem):
    """(type, word) of the one join that turns the words of a segment into after, else None. stem gives the stem of the
    word at a place of text, None when the records do not tell."""
    def goes_on(word, anchor):
        a, b, row = word
        own = stem(a)
        inside = text[a:anchor[1]] if own is None else own
        return a == anchor[0] and conjugated(row) and a + len(inside) <= anchor[1] and KANJI.search(inside)

    def starts(word, end):
        a, b, row = word
        if part(row)[1:3] == "13":
            return False
        if b > end:
            return conjugated(row) and a + len(stem(a) or "") <= end
        return conjugated(row) or KANJI.search(text[a:b]) or b - a >= 4

    old, new = set(before), set(after)
    cuts = {b for _, b, _ in before}
    for start, end in runs:
        anchor = next((w for w in before if w[1] == start), None)
        for word in after:
            a, b, row = word
            if b < end or b not in cuts or word in old or any(x < b < y for x, y in runs):
                continue
            head = next((w for w in after if anchor and w[0] == anchor[0] and w[1] == a < anchor[1]), None)
            if anchor and goes_on(word, anchor):
                kind, first = "T1", a
            elif a == start and starts(word, end):
                kind, first = "T3", a
            elif head:
                kind, first = "T2", anchor[0]
            else:
                continue
            if {w for w in old if w[1] <= first or w[0] >= b} == new - {word, head if kind == "T2" else None}:
                return kind, word
    return None


def compare_token(text, before, after, segments, stem):
    """([(type, before, after)], [(invariant, what)], whether a word of an armed segment changes) of a token that the two
    builds read otherwise."""
    joins, faults, reached = [], [], False
    inside = {i for s, e, _, _ in segments for i in range(s + 1, e)}
    armed = [s for s in segments if s[2]]
    for cut in sorted({b for _, b, _ in before} - inside - {b for _, b, _ in after}):
        faults.append(("I2", f"the firm cut {text[:cut]}|{text[cut:]} is gone"))
    for word in before:
        if not any(s <= word[0] and word[1] <= e for s, e, _, _ in armed) and word not in after:
            faults.append(("I1" if any(s <= word[0] < e for s, e, _, _ in segments) else "I2", f"{show(text, [word])} has no unread kana and changes"))
    for s, e, _, runs in armed:
        old = [w for w in before if s <= w[0] and w[1] <= e]
        new = [w for w in after if s <= w[0] and w[1] <= e]
        if old == new:
            continue
        reached = True
        what = f"{show(text, old)} -> {show(text, new)}"
        (old_bare, old_kana), (new_bare, new_kana) = unread(text, old), unread(text, new)
        if len(new_kana) >= len(old_kana):
            faults.append(("I3", f"no fewer unread kana: {what}"))
        if new_bare - old_bare:
            faults.append(("I3", f"{''.join(text[i] for i in sorted(new_bare - old_bare))} is unread now: {what}"))
        join = join_of(text, old, new, runs, stem)
        if join is None:
            faults.append(("I4", f"no single join: {what}"))
        else:
            joins.append((join[0], what))
    return joins, faults, reached


def show(text, words):
    return " | ".join(f"{text[a:b]}/{part(row)}" for a, b, row in words)


def compare(base, new, base_out, new_out, types=TYPES):
    """([(type, line, what)], [(invariant, line, what)], changed lines) of the readings and outputs of two builds."""
    joins, faults, read = [], [], set()
    by_line = [defaultdict(list), defaultdict(list)]
    for side, rs in zip(by_line, (base, new)):
        for r in rs:
            side[r.line].append(r)
    lines = sorted(set(by_line[0]) | set(by_line[1]))
    for line in lines:
        olds, news = by_line[0][line], by_line[1][line]
        if len(olds) != len(news):
            faults.append(("I1", line, f"read {len(news)} times, {len(olds)} times by the base"))
            read.add(line)
        for old, fresh in zip(olds, news):
            if {k: t for k, (t, _) in old.tokens.items()} != {k: t for k, (t, _) in fresh.tokens.items()}:
                faults.append(("I1", line, "the tokens differ"))
                read.add(line)
                continue
            for key, (text, before) in old.tokens.items():
                after = fresh.tokens[key][1]
                if before == after:
                    continue
                def stem(at, key=key, text=text):
                    own = fresh.stems.get((key[0], old.numbers.get(key), len(text[:at].encode())))
                    return own if own and text.startswith(own, at) else None

                found, broken, reached = compare_token(text, before, after, old.segments.get(key, []), stem)
                if reached:
                    read.add(line)
                joins += [(kind, line, what) for kind, what in found]
                faults += [(name, line, what) for name, what in broken]
                faults += [("I4", line, f"{kind} is not a join of this step: {what}") for kind, what in found if kind not in types]
            for run in sorted({run for at, run in fresh.dropped.items() if at not in old.dropped}):
                faults.append(("I3", line, f"{run} is left out of the translation now"))
    changed = [n for n, (a, b) in enumerate(zip(base_out, new_out), 1) if a != b]
    if len(base_out) != len(new_out):
        faults.append(("I1", 0, f"{len(new_out)} lines, {len(base_out)} of the base"))
    # Lines read as one have the number of their first.
    for n in changed:
        if not any(line in read for line in lines[:bisect.bisect_right(lines, n)][-1:]):
            faults.append(("I1", n, "the translation changes and no unread kana of the line is read otherwise"))
    return joins, faults, changed


def translate(cli, dicts, path, options):
    """(output lines, Readings) of a file, or None when the CLI fails."""
    with tempfile.TemporaryDirectory() as tmp:
        target = os.path.join(tmp, "out.txt")
        done = subprocess.run([cli, "--dicts", dicts, "--why", "--in", path, "--out", target] + options,
                              stderr=subprocess.PIPE, env=dict(os.environ, HOME=tmp, HDTRANS_CACHE_DIR="off"))
        if done.returncode != 0:
            return None
        with open(target, encoding="utf-8") as f:
            return f.read().split("\n"), readings(done.stderr.decode("utf-8", "replace"))


def check(argv, options):
    types = TYPES
    if "--types" in argv:
        k = argv.index("--types")
        types = tuple(argv[k + 1].split(",")) if k + 1 < len(argv) else ()
        del argv[k:k + 2]
    if len(argv) < 5 or not types or not set(types) <= set(TYPES):
        return usage()
    count, total, bad = Counter(), 0, 0
    for path in argv[4:]:
        sides = [translate(argv[k], argv[k + 1], path, options) for k in (0, 2)]
        if None in sides:
            print(f"defects: {argv[0 if sides[0] is None else 2]} failed on {path}", file=sys.stderr)
            return 2
        joins, faults, changed = compare(sides[0][1], sides[1][1], sides[0][0], sides[1][0], types)
        count.update(kind for kind, _, _ in joins)
        total += len(changed)
        bad += len(faults)
        for name, line, what in joins + faults:
            print(f"{name}\t{path}:{line}\t{what}")
    print(f"defects: {total} changed lines, joins {' '.join(f'{k} {count[k]}' for k in TYPES)}, {bad} broken")
    return 1 if bad else 0


def census(logs):
    """The rows of the census over logs [(lines of a log, documents or None)], most documents first."""
    runs = defaultdict(lambda: defaultdict(set))  # run: {(before, after): {(log, line, document)}}
    for k, (log, docs) in enumerate(logs):
        for row in log:
            if not row.startswith("WHY-DEFECT\t"):
                continue
            cells = row.rstrip("\n").split("\t")
            if cells[4] != "armed":
                continue
            line = int(cells[1])
            pieces, found = defect_pieces(cells[5])
            for a, b in found:
                before = "/".join(pieces[a - 1]) if a > 0 else "-"
                after = "/".join(pieces[b]) if b < len(pieces) else "-"
                runs["".join(s for s, _ in pieces[a:b])][before, after].add((k, line, docs[line - 1] if docs else (k, line)))
    rows = []
    for run, pairs in runs.items():
        places = sorted(set().union(*pairs.values()), key=lambda p: p[:2])
        first = {}
        for k, line, doc in places:
            first.setdefault(doc, f"{k + 1}:{line}")
        near = sorted(((len({p[2] for p in at}), f"{a} _ {b}") for (a, b), at in pairs.items()), key=lambda x: (-x[0], x[1]))
        rows.append((len(first), len(places), run, ", ".join(f"{s} {n}" for n, s in near), " ".join(list(first.values())[:5])))
    return sorted(rows, key=lambda r: (-r[0], -r[1], r[2]))


def usage():
    print(__doc__.split("\n\n")[1], file=sys.stderr)
    return 2


def main(argv):
    if argv == ["--self-test"]:
        return self_test()
    options = []
    if "--" in argv:
        options = argv[argv.index("--") + 1:]
        argv = argv[:argv.index("--")]
    if argv[:1] == ["check"]:
        return check(argv[1:], options)
    if argv[:1] != ["census"] or len(argv) < 2 or options:
        return usage()
    logs = []
    for arg in argv[1:]:
        path, _, docs = arg.partition("=")
        names = open(docs, encoding="utf-8").read().split("\n") if docs else None
        logs.append((open(path, encoding="utf-8", errors="replace"), names))
    print("documents\tlines\trun\tbefore _ after\tfirst lines (log:line)")
    for row in census(logs):
        print("\t".join(map(str, row)))
    return 0


def self_test():
    def log(*rows):
        return readings("\n".join("\t".join(r.split(";")) for r in rows))

    # 急いで|る|よ: the word before the run goes on over it.
    base = log("WHY-LINE;1", "WHY-SPLIT;1;0;急いでるよ;search 300: 急いで/M431=서두&AA@ (word 100) | る/snd= (unknown-char 160) | よ/P200=요 (word 40);rejected 1: 急/N110=급 (word 100) | いでるよ/unk= (unknown-char 640)",
               "WHY-DEFECT;1;0;0:0;armed;急いで/M431 | [る/snd] | よ/P200", "WHY-DROP;1;0;0;0:9;る;で;よ")
    assert base[0].tokens[0, 0][1] == [(0, 3, "M431=서두&AA@"), (3, 4, "snd="), (4, 5, "P200=요")], base[0].tokens
    assert base[0].segments == {(0, 0): [(0, 5, True, [(3, 4)])]} and base[0].dropped == {(0, 0, 9): "る"}, vars(base[0])
    t1 = log("WHY-LINE;1", "WHY-SPLIT;1;0;急いでるよ;search 200: 急いでる/M431=서두&AA@ (word 100) | よ/P200=요 (word 40)")
    joins, faults, changed = compare(base, t1, ["서두르고 요"], ["서두르고 있어요"])
    assert [j[0] for j in joins] == ["T1"] and not faults and changed == [1], (joins, faults)
    joins, faults, _ = compare(base, t1, ["a"], ["b"], ("T3",))
    assert [f[0] for f in faults] == ["I4"], faults
    # Its stem lies in the word before the run and has a kanji, and its row takes an ending.
    def over(word, *why, run="る"):
        text = word.split("/")[0]
        anchor = text[:-len(run)]
        before = log("WHY-LINE;1", f"WHY-SPLIT;1;0;{text};search 300: {anchor}/A9D0=x (word 100) | {run}/snd= (unknown-char 160)", f"WHY-DEFECT;1;0;0:0;armed;{anchor}/A9D0 | [{run}/snd]")
        return [f[0] for f in compare(before, log("WHY-LINE;1", f"WHY-SPLIT;1;0;{text};search 100: {word}", *why), ["a"], ["b"], ("T1",))[1]]
    assert over("急いでる/M462=서두&AA@ (word 100)", "WHY;1;0;0;0:0;急;0") == []
    assert over("手こずらせて/M435=애먹&AA@ (word 100)", "WHY;1;0;0;0:0;手こず;0", run="こずらせて") == ["I4"]
    assert over("手こずらせて/M435=애먹&AA@ (word 100)", "WHY;1;0;0;0:0;手こず;0", run="らせて") == []
    assert over("つくる/M441=만드&AV@ (word 100)") == over("高ま/M428=높아&AL@ (word 100 stem-only 20)", run="ま") == over("高ま/E300=x (word 100)", run="ま") == ["I4"]
    assert over("捧げる/M435=바치&Ab@ (word 100)", "WHY;1;0;0;0:0;捧;0") == []  # a marker with a small letter
    # It ends at the cut behind the run or a later one, but inside no other run.
    two = log("WHY-LINE;1", "WHY-SPLIT;1;0;言うのはも;search 300: 言/N110=말 (word 100) | う/snd= (unknown-char 160) | の/P201=인 (word 40) | は/snd= (unknown-char 160) | も/snd= (unknown-char 160)",
              "WHY-DEFECT;1;0;0:0;armed;言/N110 | [う/snd] | の/P201 | [は/snd | も/snd]")
    for path, want in (("言う/M430=말&AV@ (word 100) | の/P201=인 (word 40) | は/snd= (unknown-char 160) | も/snd= (unknown-char 160)", []),
                       ("言うの/M430=말&AV@ (word 100) | は/snd= (unknown-char 160) | も/snd= (unknown-char 160)", []),
                       ("言うのは/M430=말&AV@ (word 100) | も/snd= (unknown-char 160)", ["I4"])):
        got = compare(two, log("WHY-LINE;1", "WHY-SPLIT;1;0;言うのはも;search 300: " + path, "WHY;1;0;0;0:0;言;0"), ["a"], ["b"], ("T1",))[1]
        assert [f[0] for f in got] == want, (path, got)
    # A particle that changes with the run is a second change.
    other = log("WHY-LINE;1", "WHY-SPLIT;1;0;急いでるよ;search 200: 急いでる/M431=서두&AA@ (word 100) | よ/N110=밤 (word 100)")
    assert [f[0] for f in compare(base, other, ["a"], ["b"])[1]] == ["I4"]
    # The translation changes and the reading does not, also below a line with a join; a kana that the base wrote is
    # left out.
    assert [f[0] for f in compare(base, base, ["a"], ["b"])[1]] == ["I1"]
    after = log("WHY-LINE;2")
    assert [f[:2] for f in compare(base + after, t1 + after, ["a", "a"], ["b", "b"])[1]] == [("I1", 2)]
    assert compare(base, t1, ["a", "a"], ["b", "b"])[1] == []  # two lines read as one
    less = log("WHY-LINE;1", "WHY-SPLIT;1;0;急いでるよ;search 200: 急いでる/M431=서두&AA@ (word 100) | よ/P200=요 (word 40)", "WHY-DROP;1;0;0;0:12;よ;る;")
    assert [f[0] for f in compare(base, less, ["a"], ["b"])[1]] == ["I3"]
    # T3, and a word of another token that changes; the second chunk has its own tokens.
    base = log("WHY-LINE;7", "WHY-SPLIT;7;0;色;search 100: 色/N110=색 (word 100)", "WHY-SPLIT;7;1;水を混ぜた;search 300: 水/N110=물 | 찬 (word 100) | を/P210=을 (word 40) | 混/N130=혼 (word 100) | ぜ/snd= (unknown-char 160) | た/snd= (unknown-char 160)",
               "WHY-DEFECT;7;1;2:6;armed;混/N130 | [ぜ/snd | た/snd]")
    assert base[0].tokens[1, 0][1][0] == (0, 1, "N110=물 | 찬"), base[0].tokens
    def t3(row):
        return compare(base, log("WHY-LINE;7", "WHY-SPLIT;7;0;色;search 100: 色/N110=색 (word 100)", "WHY-SPLIT;7;1;水を混ぜた;search 300: 水/N110=물 | 찬 (word 100) | を/P210=을 (word 40) | 混/N130=혼 (word 100) | " + row),
                       [""] * 7, [""] * 6 + ["b"])
    assert [j[:2] for j in t3("ぜた/M437=x&AA@ (word 100)")[0]] == [("T3", 7)] and not t3("ぜた/M437=x&AA@ (word 100)")[1]
    # No name, and no kana word of less than four characters that does not conjugate.
    assert [f[0] for f in t3("ぜた/N110=x (word 100)")[1]] == [f[0] for f in t3("ぜた/N130=제타 (word 100)")[1]] == ["I4"]
    color = log("WHY-LINE;7", "WHY-SPLIT;7;0;色;search 100: 色/N130=시키 (word 100)", "WHY-SPLIT;7;1;水を混ぜた;search 300: 水/N110=물 | 찬 (word 100) | を混ぜ/M427=을 섞&AA@ (word 140) | た/snd= (unknown-char 160)")
    faults = compare(base, color, [""] * 7, [""] * 6 + ["b"])[1]
    assert [f[0] for f in faults] == ["I2", "I2", "I2", "I4"], faults
    # T2: the word before the run is cut; no cut of the run itself, and no weak segment.
    base = log("WHY-LINE;1", "WHY-SPLIT;1;0;四条通り;search 200: 四条通/N130=시조도리 (word 100) | り/snd= (unknown-char 160)", "WHY-DEFECT;1;0;0:0;armed;四条通/N130 | [り/snd]")
    t2 = log("WHY-LINE;1", "WHY-SPLIT;1;0;四条通り;search 200: 四条/N130=시조 (word 100) | 通り/N110=거리 (word 100)")
    assert [j[0] for j in compare(base, t2, ["a"], ["b"])[0]] == ["T2"] and not compare(base, t2, ["a"], ["b"])[1]
    weak = log("WHY-LINE;1", "WHY-SPLIT;1;0;行くさ;search 200: 行く/M411=가&AA@ (word 100) | さ/Q110= (word 100)", "WHY-DEFECT;1;0;0:0;weak;行く/M411 | さ/Q110*")
    assert weak[0].segments == {(0, 0): [(0, 3, False, [])]}, weak[0].segments
    gone = log("WHY-LINE;1", "WHY-SPLIT;1;0;行くさ;search 200: 行くさ/N110=x (word 100)")
    assert [f[0] for f in compare(weak, gone, ["a"], ["b"])[1]] == ["I1"] * 3, compare(weak, gone, ["a"], ["b"])[1]
    slash = log("WHY-LINE;1", "WHY-SPLIT;1;0;A/Bは/;search 300: A/B/N110n=A/B 조 (word 100) | は/P200=는 (word 40) | //N600=/ (word 0)")
    assert slash[0].tokens[0, 0][1] == [(0, 3, "N110n=A/B 조"), (3, 4, "P200=는"), (4, 5, "N600=/")], slash[0].tokens
    assert defect_pieces("[/N600 | [お/snd]") == ([("[", "N600"), ("お", "snd")], [(1, 2)])
    rows = census([(["WHY-DEFECT\t1\t0\t0:0\tarmed\t急いで/M431 | [る/snd] | よ/P200\n", "WHY-DEFECT\t2\t0\t0:0\tarmed\t[る/snd]\n",
                     "WHY-DEFECT\t3\t0\t0:0\tweak\tさ/Q110*\n", "WHY-DEFECT\t4\t0\t0:0\tarmed\t[ぬ/snd | へ/snd]\n"], ["a", "a", "b", "b"]),
                   (["WHY-DEFECT\t1\t0\t0:0\tarmed\t[る/snd]\n"], None)])
    assert rows == [(2, 3, "る", "- _ - 2, 急いで/M431 _ よ/P200 1", "1:1 2:1"), (1, 1, "ぬへ", "- _ - 1", "1:4")], rows
    print("PASS defects self-test")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
