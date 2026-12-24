#!/usr/bin/env python3
"""Checks that the rows of the dictionaries and of the builtin tables are there once.

  tools/row-ids.py --check [ROOT]    ROOT defaults to the repository of this script
  tools/row-ids.py --self-test

Ids. An id names one row of its space: the rows of the column files (jisjk:, w:, s:, i:, names.,
places: and the ids named after a file), the pack rows, the rows of the kana-equivalents file
(kanaeq:, the first word of its fourth column) and the constructions (cx:FAMILY:PRIO). The spaces
are apart, so a pack file and a word file may number their rows with the same name. A row of
words-variants.tsv is another spelling of a word and keeps the id of that word. A column or pack
row without an id fails.
Copies. Two rows of one layer whose cells are the same, but for the id and the cells the engine
does not read, fail within a file and across files. A row that base.tsv has too is not a copy in
another base file: that file replaces every sense base.tsv gives the key. Neither is a row of
another layer, since a name row does not replace a word row. In the builtin tables the same line
twice in one table fails.
Kana spellings. A spelling is a key of one kana-layer file only: the entries of two files would
share line numbers.
tools/row-ids-allowance.tsv lists the ids that name more than one row, as id<TAB>rows<TAB>reason;
a line whose id does not name that many rows fails, so the list only shrinks.
Each problem prints as `path:line: message`.
Exit: 0 clean, 1 problems, 2 invalid arguments.
"""
import contextlib
import io
import sys
import tempfile
from operator import itemgetter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ALLOWANCE = "tools/row-ids-allowance.tsv"
VARIANTS = "words-variants.tsv"
COLUMNS = ("key", "ko", "pos", "sem", "gram", "dict", "rule", "ctx", "flags", "prio", "reading")
UNREAD = ("id", "spec", "prov", "note")


class Rows:
    """The ids and the contents seen so far, and the problems found."""

    def __init__(self):
        self.ids = {}       # space -> id -> first place
        self.repeats = {}   # (space, id) -> every place, for an id with several
        self.contents = {}  # layer or table -> contents -> first place
        self.problems = []

    def add_id(self, space, rid, path, n):
        if not rid:
            self.problems.append(f"{path}:{n}: the row has no id")
            return
        place = (path, n)
        first = self.ids.setdefault(space, {}).setdefault(rid, place)
        if first is not place:
            self.repeats.setdefault((space, rid), [first]).append(place)

    def add_contents(self, space, contents, path, n, name, replaced=None):
        place = (path, n)
        seen = self.contents.setdefault(space, {})
        first = seen.setdefault(contents, place)
        if first is place:
            return
        if first[0] == replaced and path != replaced:
            seen[contents] = place
            return
        self.problems.append(f"{path}:{n}: {name} is the same row as {first[0]}:{first[1]}")


def read_dictionary(path, rel, rows, kana):
    """Adds the rows of one dictionary file."""
    base = f"{Path(rel).parent}/base.tsv"
    layer, header, pick, variants = "base", None, None, Path(rel).name == VARIANTS
    with open(path, encoding="utf-8-sig") as f:
        for n, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if n == 1 and line.startswith("#! layer="):
                layer = line[len("#! layer="):].strip()
            if not line or line[0] == "#" or line.startswith("//"):
                continue
            cells = line.split("\t")
            if header is None:
                header = cells if cells[0] in ("key", "id", "class", "lemma") else []
                if cells[0] == "key":
                    pick = itemgetter(*(header.index(c) if c in header else -1 for c in COLUMNS))
                    at = header.index("id") if "id" in header else -1
                if header:
                    continue
            if pick:
                if len(cells) < len(header):
                    cells += [""] * (len(header) - len(cells))
                cells.append("")  # a column the file does not have
                if not variants:
                    rows.add_id("rows", cells[at], rel, n)
                rows.add_contents(layer, "\t".join(pick(cells)), rel, n, cells[0], base)
            elif header:
                row = dict(zip(header, cells))
                if "id" in header:
                    rows.add_id("packs", row["id"], rel, n)
                contents = tuple(sorted((k, v) for k, v in row.items() if v and k not in UNREAD))
                rows.add_contents(layer, contents, rel, n, cells[0])
            else:
                if layer == "kana":
                    if len(cells) > 3 and cells[3]:
                        rows.add_id("kana", cells[3].split()[0], rel, n)
                    first = kana.setdefault(cells[0], rel)
                    if first != rel:
                        rows.problems.append(f"{rel}:{n}: kana key {cells[0]} is also in {first}")
                        continue
                    cells = cells[:3]
                contents = "\t".join(cells).split("//")[0].rstrip()
                rows.add_contents(layer, contents, rel, n, cells[0], base)


def read_table(path, rel, rows):
    """Adds the lines of one builtin table."""
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.rstrip()
            if not line or line.startswith(("//", "#")):
                continue
            first = line.split("\t")[0]
            if first.startswith("cx:"):
                rows.add_id("constructions", first, rel, n)
            else:
                rows.add_contents(rel, line, rel, n, first)


def allowance(root, problems):
    allowed = {}
    path = root / ALLOWANCE
    if not path.is_file():
        return allowed
    for n, line in enumerate(path.read_text(encoding="utf-8").split("\n"), 1):
        if not line or line.startswith("#") or line.startswith("id\t"):
            continue
        cells = line.split("\t")
        if len(cells) != 3 or not cells[1].isdigit() or not cells[2]:
            problems.append(f"{ALLOWANCE}:{n}: not id<TAB>rows<TAB>reason")
        elif cells[0] in allowed:
            problems.append(f"{ALLOWANCE}:{n}: {cells[0]} is listed twice")
        else:
            allowed[cells[0]] = (int(cells[1]), n)
    return allowed


def check(root):
    """The number of ids and the problems of the tree at root."""
    root = Path(root)
    rows, kana = Rows(), {}
    for path in sorted((root / "dicts").glob("*.tsv")):
        read_dictionary(path, str(path.relative_to(root)), rows, kana)
    for path in sorted((root / "src/core/dict/builtin").rglob("*.tsv")):
        read_table(path, str(path.relative_to(root)), rows)
    problems = rows.problems
    allowed = allowance(root, problems)
    used = set()
    for (_, rid), places in rows.repeats.items():
        if rid in allowed and allowed[rid][0] == len(places):
            used.add(rid)
            continue
        first = f"{places[0][0]}:{places[0][1]}"
        problems += [f"{path}:{n}: id {rid} is already the id of {first}" for path, n in places[1:]]
    problems += [f"{ALLOWANCE}:{n}: {rid} does not name {count} rows"
                 for rid, (count, n) in allowed.items() if rid not in used]
    return sum(len(ids) for ids in rows.ids.values()), problems


def self_test():
    head = "key\tko\tpos\tsem\tgram\tdict\trule\tctx\tnote\tflags\tprio\treading\tid\n"

    def row(key, ko, rid, note="", rule=""):
        return f"{key}\t{ko}\tN110\t\t\tGN\t{rule}\t\t{note}\t\t\t\t{rid}\n"

    with tempfile.TemporaryDirectory() as d:
        root = Path(d)

        def write(rel, text):
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")

        def problems():
            return check(root)[1]

        def status():
            with contextlib.redirect_stdout(io.StringIO()):
                return main(["--check", str(root)])

        # Each group may repeat what it repeats.
        base = "key\tko\tpos\tid\traw\n猫\t고양이\tN110\tjisjk:1\tAA\n犬\t개\tN110\tjisjk:2\tBB\n"
        words = "#! layer=words\n# x\n" + head + row("鳥", "새", "w:1") + row("鳥", "조류", "w:2")
        pack = "#! layer=pack\nid\tlemma\tcond\ttarget\tspec\nw:1\t取る\tobj=本\t집다\tLEX-1\n"
        cx = "// t\ncx:de:10\tGRM-1\tx\ty\ncx:de:20\tGRM-1\tx\ty\n"
        write("dicts/base.tsv", base)
        write("dicts/fix.tsv", "#! layer=base\n猫\t고양이\tn\t// LEX-1\n")
        write("dicts/fix-columns.tsv", "#! layer=base\nkey\tko\tpos\tid\n猫\t고양이\tN110\tfix:1\n")
        write("dicts/names.00.tsv", "#! layer=names\n" + head + row("鳥", "새", "names.1"))
        write("dicts/words.tsv", words)
        write("dicts/words-variants.tsv", "#! layer=words\n" + head + row("とり", "새", "w:1") + row("トリ", "새", "w:1"))
        write("dicts/pack-a.tsv", pack)
        write("dicts/kana-equivalents.tsv", "#! layer=kana\nねこ\t猫\t\tkanaeq:1 LEX-1 hand\n")
        write("src/core/dict/builtin/constructions.tsv", cx)
        write("src/core/dict/builtin/senses.tsv", "本\t책\n本\t권\t冊\tbefore\n")
        assert check(root) == (10, []), check(root)
        assert status() == 0

        # A block of rows committed again, with its ids and with new ones.
        write("dicts/words.tsv", words + row("鳥", "새", "w:1", note="n") + row("鳥", "조류", "w:3"))
        assert problems() == ["dicts/words.tsv:6: 鳥 is the same row as dicts/words.tsv:4",
                              "dicts/words.tsv:7: 鳥 is the same row as dicts/words.tsv:5",
                              "dicts/words.tsv:6: id w:1 is already the id of dicts/words.tsv:4"], problems()
        assert status() == 1
        # One id on two words, in one file and in two; a row with another rule is no copy.
        write("dicts/words.tsv", words + row("魚", "생선", "w:2") + row("鳥", "새", "w:4", rule="7"))
        write("dicts/words-b.tsv", "#! layer=words\n" + head + row("虫", "벌레", "w:4") + row("鳥", "새", "w:5"))
        assert problems() == ["dicts/words.tsv:4: 鳥 is the same row as dicts/words-b.tsv:4",
                              "dicts/words.tsv:6: id w:2 is already the id of dicts/words.tsv:5",
                              "dicts/words.tsv:7: id w:4 is already the id of dicts/words-b.tsv:3"], problems()
        # The allowance names the rows of an id, and goes when they do.
        write("dicts/words.tsv", words + row("魚", "생선", "w:2"))
        (root / "dicts/words-b.tsv").unlink()
        write(ALLOWANCE, "id\trows\treason\nw:2\t2\tone record\n")
        assert problems() == [], problems()
        write("dicts/words.tsv", words)
        assert problems() == [f"{ALLOWANCE}:2: w:2 does not name 2 rows"], problems()
        (root / ALLOWANCE).unlink()
        # The other spaces, a row without an id, two correction files, a kana key of two files.
        write("dicts/pack-a.tsv", pack + "w:1\t取る\tobj=賞\t타다\tLEX-1\nw:2\t取る\tobj=本\t집다\tLEX-2\n\t取る\tobj=年\t먹다\tLEX-1\n")
        write("dicts/fix-b.tsv", "#! layer=base\n猫\t고양이\tn\n")
        write("dicts/kana-equivalents.tsv", "#! layer=kana\nねこ\t猫\t\tkanaeq:1 LEX-1 hand\nいぬ\t犬\t\tkanaeq:1 LEX-1 hand\n")
        write("dicts/kana.tsv", "#! layer=kana\nいぬ\t犬\t\n")
        write("src/core/dict/builtin/constructions.tsv", cx + "cx:de:10\tGRM-1\tz\ty\n")
        write("src/core/dict/builtin/senses.tsv", "本\t책\n本\t권\t冊\tbefore\n本\t책\t\n")
        assert problems() == ["dicts/fix.tsv:2: 猫 is the same row as dicts/fix-b.tsv:2",
                              "dicts/kana.tsv:2: kana key いぬ is also in dicts/kana-equivalents.tsv",
                              "dicts/pack-a.tsv:5: w:2 is the same row as dicts/pack-a.tsv:3",
                              "dicts/pack-a.tsv:6: the row has no id",
                              "src/core/dict/builtin/senses.tsv:3: 本 is the same row as src/core/dict/builtin/senses.tsv:1",
                              "dicts/kana-equivalents.tsv:3: id kanaeq:1 is already the id of dicts/kana-equivalents.tsv:2",
                              "dicts/pack-a.tsv:4: id w:1 is already the id of dicts/pack-a.tsv:3",
                              "src/core/dict/builtin/constructions.tsv:4: id cx:de:10 is already the id of "
                              "src/core/dict/builtin/constructions.tsv:2"], problems()
    print("row-ids self-test: ok")
    return 0


def main(argv):
    if argv == ["--self-test"]:
        return self_test()
    if len(argv) not in (1, 2) or argv[0] != "--check":
        print(__doc__.strip(), file=sys.stderr)
        return 2
    count, problems = check(argv[1] if len(argv) == 2 else ROOT)
    for p in problems:
        print(p)
    print(f"row ids: {count} ids, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
