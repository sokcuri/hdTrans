#!/usr/bin/env python3
"""Checks that a row writes Korean with a marker family only on a word that conjugates.

  tools/marker-rows.py --check [ROOT]    ROOT defaults to the repository of this script
  tools/marker-rows.py --self-test

A marker family (그만&C7@) is expanded by the ending of its word. On a particle, a noun or a sound the
engine has no ending to write and falls back to the dictionary form (止めろおお 그만두다), so the condition
of a row that writes one must hold for a conjugating word only. Read are
  constructions.tsv  set-target, take-target and map-target with a family, set-verb, take-prev-target
  dicts/             the neighbours a local rule writes (D-1= "그만&C7@"); its own word is checked by
                     hdtrans --verify-dicts
  globals.txt        the same, with the word itself
and the builtin tables whose Korean is written as it is (phrases, sound, lines, masked, patterns,
endings), which hold no family.
What shows that a word conjugates: F "conjugating" or a feature of conjugating words only, P of class
4, 7 or 8, a D that holds a family, an L in 다 that is the Korean of no other word, B, any U, Y or M (they
are false without an ending), or an S whose words the dictionaries have as conjugating words only. An S
of one character does not, since a character the analysis cannot read is a word too. A verb written on
a noun before する is right when the する takes it (take-prev-target@+1).
Each problem prints as `path:line: message`; the fix is F+n== "conjugating" for the word n.
Exit: 0 clean, 1 problems, 2 invalid arguments.
"""
import contextlib
import io
import re
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILTIN = "src/core/dict/builtin"
PLAIN = ("phrases", "sound", "lines", "masked", "patterns", "endings")
FAMILY = re.compile(r"[&%$][0-9A-Za-z]{2}@")
FEATURES = {"conjugating", "verb", "passive", "causative", "causative-passive", "potential", "plain-voice",
            "respectful", "copula-target", "ko-state", "drawn-ending"}
PART = re.compile(r"[A-Z][478]|(?:v[15]?|adj|na)(?::|$)")  # a pos code, or the name of a file without codes
TOKEN = re.compile(r'[A-Z][+-]\d+[^\s"\w@]*=\s?(?:"[^"]*"|\S+)|\S+')
ATOM = re.compile(r'([A-Z])([+-]\d+)([^\s"\w@]*=)\s?(.*)$', re.S)
ACTION = re.compile(r'([a-z-]+)(?:@(scan)?([+-]\d+)?)?((?: (?:"[^"]*"|@[a-z][\w.-]*))*)(?: |$)')


def parse(text):
    """The tree of a condition: (operator, children) and ("atom", field, word, operator, value)."""
    tokens = iter(TOKEN.findall(text))

    def node():
        token = next(tokens)
        if m := re.match(r"(&&?|\|\||!|<|>)(\d+)$", token):
            count = {"!": 1, "<": 2, ">": 2}.get(m[1]) or int(m[2])
            return ("&&" if m[1] == "&" else m[1], [node() for _ in range(count)])
        if token[0] == ":":
            return ("name", token[1:])
        m = ATOM.match(token)
        return ("atom", m[1], int(m[2]), m[3], m[4]) if m else ("other", token)

    try:
        tree = node()
    except StopIteration:
        raise ValueError("the condition ends early") from None
    if rest := next(tokens, None):
        raise ValueError(f"{rest} is after the end of the condition")
    return tree


class Tables:
    """What the dictionaries and the class table say of a word."""

    def __init__(self):
        self.kinds = {}      # key -> 1 conjugating, 2 other, 3 both
        self.other = set()   # Korean in 다 of the rows that do not conjugate
        self.classes = {}    # class -> members
        self.names = {}      # named condition -> tree

    def conjugates(self, words):
        return bool(words) and all(len(w) > 1 and self.kinds.get(w) == 1 for w in words)

    def shows(self, tree, word):
        """Whether the condition holds only when the word at the place conjugates."""
        kind = tree[0]
        if kind == "&&":
            return any(self.shows(t, word) for t in tree[1])
        if kind == "||":
            return all(self.shows(t, word) for t in tree[1])
        if kind == "name":
            return tree[1] in self.names and self.shows(self.names[tree[1]], word)
        if kind != "atom" or tree[2] != word:
            return False
        field, op, value = tree[1], tree[3], tree[4]
        text = value.strip('"')
        if field in "UYM":
            return op in ("==", "!=")
        if op != "==":
            return False
        if field == "P":
            return text[:1] in ("4", "7", "8")
        if field == "B":
            return True
        if field == "F":
            return text in FEATURES
        if field == "D":
            return bool(FAMILY.search(text))
        if field == "L":
            return text.endswith("다") and text[0] not in "LR~" and text not in self.other
        if field == "S":
            if value[0] == "@":
                return self.conjugates(self.classes.get(value[1:]))
            return self.conjugates([text])
        return False


def read_dictionary(path, rel, tables, rules):
    """Adds the words of one dictionary file and the local rules that write a family."""
    pos, ctx = 2, -1
    with open(path, encoding="utf-8-sig") as f:
        for n, line in enumerate(f, 1):
            if n == 1 and line.startswith("#! layer=") and line[9:].strip() not in ("base", "words", "names"):
                return
            if line[0] in "#\n" or line.startswith("//"):
                continue
            cells = line.rstrip("\n").split("\t")
            if cells[0] == "key" and "pos" in cells:
                pos, ctx = cells.index("pos"), cells.index("ctx") if "ctx" in cells else -1
                continue
            code = cells[pos] if len(cells) > pos else ""
            if code[1:2] == "5" or code == "end":  # an ending is no word
                pass
            elif PART.match(code):
                tables.kinds[cells[0]] = tables.kinds.get(cells[0], 0) | 1
            else:
                tables.kinds[cells[0]] = tables.kinds.get(cells[0], 0) | 2
                if cells[1].endswith("다"):
                    tables.other.add(cells[1])
            if 0 <= ctx < len(cells) and "@\"" in cells[ctx]:
                rules.append((f"{rel}:{n}", cells[0], cells[ctx], True))


def written(tree, above=()):
    """(word, value, conditions) of each D the assignments of a rule write a family to."""
    if tree[0] == "&&":
        for t in tree[1]:
            yield from written(t, above + (tree,))
    elif tree[0] in ("||", "!"):
        for t in tree[1]:
            yield from written(t, above)
    elif tree[0] == "atom" and tree[1] == "D" and tree[3] == "=" and FAMILY.search(tree[4]):
        yield tree[2], tree[4], above


def check_rule(at, name, text, local, tables, problems):
    for word, value, above in written(parse(text)):
        if not (local and word == 0) and not any(tables.shows(t, word) for t in above):
            problems.append(f"{at}: {name} writes {value} on word {word:+d}, which may not conjugate")


def check_row(at, cells, guard, maps, tables, problems):
    condition = parse(cells[2])

    def shows(word):
        return tables.shows(condition, word) or (word == 0 and guard is not None and tables.shows(guard, 0))

    actions = [(m[1], m[2], int(m[3] or 0), m[4]) for m in ACTION.finditer(cells[3])]
    moved = {word - 1 for verb, scan, word, _ in actions if verb == "take-prev-target" and not scan}
    given = set()  # the words a family was written on
    for verb, scan, word, value in actions:
        if verb in ("set-target", "take-target"):
            family = FAMILY.search(value)
        elif verb == "map-target":
            family = any(FAMILY.search(to) and not FAMILY.search(key) for key, to in maps.get(value.strip()[1:], ()))
        elif verb == "take-prev-target":
            family = word - 1 in given
        else:
            family = verb == "set-verb"
        if not family:
            continue
        given.add(word)
        if scan:
            problems.append(f"{at}: {cells[0]} writes a family on a word a scan finds")
        elif word not in moved and not shows(word):
            problems.append(f"{at}: {cells[0]} {verb}{value} on word {word:+d}, which may not conjugate")


def check(root):
    """The number of rows with a condition read and the problems of the tree at root."""
    root = Path(root)
    tables, problems, rules = Tables(), [], []
    for path in sorted((root / "dicts").glob("*.tsv")):
        read_dictionary(path, path.relative_to(root), tables, rules)
    path = root / "src/core/rules/globals.txt"
    for n, line in enumerate(path.read_text(encoding="utf-8").split("\n") if path.is_file() else (), 1):
        if line.startswith("G ") and FAMILY.search(line):
            rules.append((f"{path.relative_to(root)}:{n}", " ".join(line.split(" ")[:2]), line.split(" ", 5)[5], False))
    path = root / BUILTIN / "classes.tsv"
    for line in path.read_text(encoding="utf-8").split("\n") if path.is_file() else ():
        if line and not line.startswith("//"):
            cells = line.split("\t")
            tables.classes.setdefault(cells[0], []).append(cells[1])
    count = len(rules)
    for rule in rules:
        check_rule(*rule, tables, problems)
    path = root / BUILTIN / "constructions.tsv"
    guards, maps = {}, {}
    for n, line in enumerate(path.read_text(encoding="utf-8").split("\n") if path.is_file() else (), 1):
        cells, at = line.split("\t"), f"{path.relative_to(root)}:{n}"
        if line.startswith("//: "):
            tables.names[cells[0][4:]] = parse(cells[1])
        elif line.startswith("//~ "):
            maps[cells[0][4:]] = [pair.partition("=")[::2] for pair in cells[1].split(" ") if "=" in pair]
        elif line.startswith("//= "):
            guard = next((c[len("guard "):] for c in cells if c.startswith("guard ")), None)
            guards[cells[0][4:]] = parse(guard) if guard else None
        elif line.startswith("cx:"):
            count += 1
            check_row(at, cells, guards.get(cells[0].split(":")[1]), maps, tables, problems)
    for name in PLAIN:
        path = root / BUILTIN / f"{name}.tsv"
        for n, line in enumerate(path.read_text(encoding="utf-8").split("\n") if path.is_file() else (), 1):
            if not line.startswith("//") and FAMILY.search(line):
                problems.append(f"{path.relative_to(root)}:{n}: a marker family in a table of plain text")
    return count, problems


def self_test():
    head = "key\tko\tpos\tsem\tgram\tdict\trule\tctx\tnote\tid\n"
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)

        def write(rel, text):
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")

        def rows(*conditions):
            """The numbers of the rows that fail, each writing 그만&C7@ on its word."""
            text = "".join(f"cx:t:{n}\tLEX-1\t{c}\t" + ("" if "\t" in c else 'set-target "그만&C7@"') + "\tx\n"
                           for n, c in enumerate(conditions, 1)).replace("\t\tx", "\tx")
            write(f"{BUILTIN}/constructions.tsv", "//: stop\t||2 U+0== \"る\" S+0== \"止め\"\tx\n"
                  "//~ state\t고요=고요&Mf@\tx\n//~ verb\t$D7@=$DH@\tx\n//= t\tafter Select 1\tx\n" + text)
            return [int(re.search(r"cx:t:(\d+)", p)[1]) for p in check(root)[1]]

        write("dicts/base.tsv", head + "".join(f"{key}\t{ko}\t{pos}\t\t\tGN\t\t\t\tx:{n}\n" for n, (key, ko, pos) in enumerate((
            ("止め", "멈&CL@", "M437"), ("言い", "말&AV@", "M417"), ("言い", "말", "N110"), ("お", "두&C7@", "M4U0"),
            ("海", "바다", "N110"), ("いで", "1고", "T500"), ("辞め", "그만&C7@", "M437"), ("辞め", "1지", "T500")))))
        write("dicts/pack-a.tsv", "#! layer=pack\nid\tlemma\tpos\ttarget\n止め\tx\tN110\tx\n")
        write(f"{BUILTIN}/classes.tsv", "//= verb.stop\tx\nverb.stop\t止め\nverb.stop\t辞め\nverb.say\t止め\nverb.say\t言い\n")
        # What shows that the word conjugates.
        assert rows('S+0== "止め"', "S+0== @verb.stop", ":stop", 'P+0== "7**"', 'D+0== "R&C7@"', 'L+0== "그만두다"',
                    '&&2 S+0== "言い" F+0== "conjugating"', '||2 U+0!= "る" Y+0== "6"', '&&2 S-1== "を" B+0== "言う"') == []
        # What does not: a noun, one character, an unknown word, a part of a word, a neighbour, a denied test.
        assert rows('S+0== "言い"', "S+0== @verb.say", 'S+0== "お"', 'S+0== "休み"', 'S+0== "L止め"', 'S-1== "止め"',
                    '!1 F+0== "conjugating"', '||2 S+0== "止め" S+0== "言い"', 'L+0== "바다"', 'P+0== "1**"',
                    '<0 F+0== "conjugating" ||0') == list(range(1, 12))
        # The word an action names, a verb the する after a noun takes, maps, text without a family.
        assert rows('S+0== "言い"\tset-target@+1 "두&C7@"', '&&2 S+0== "言い" F+1== "conjugating"\tset-target@+1 "두&C7@"',
                    'S+0== "言い"\tset-target "말"', 'S+0== "言い"\tset-verb "말하다"',
                    '&&2 S+0== "言い" B+1== "する"\tset-verb "말하다" take-prev-target@+1',
                    'S+0== "言い"\tset-verb "말하다" take-prev-target@+1', 'S+0== "言い"\tmap-target @state',
                    'S+0== "言い"\tmap-target @verb', 'S+0== "言い"\ttake-target "큰일$AH@"') == [1, 4, 6, 7, 9]
        rows()
        # The neighbours of a local rule, the plain tables, the global rules.
        write("dicts/fix.tsv", "#! layer=base\n" + head +
              '止\t지\tN110\t\t\tGN\t1\t||2 &&2 S-1== "言い" D-1= "말&AV@" &2 P-1== "4**" D-1= "말&AV@"\t\tx:20\n'
              '止\t지\tN110\t\t\tGN\t2\t||1 &&2 M-1== "57*" D-1= "말&AV@"\t\tx:21\n'
              'いで\t1고\tT500\t\t\tGN\t3\t||1 &&2 S+0== "言い" D+0= "말&AV@"\t\tx:22\n')
        write("src/core/rules/globals.txt", '# x\nG 5 1 1002 1 ||1 &&2 P+0== "1**" D+0= "말&AV@"\n')
        write(f"{BUILTIN}/phrases.tsv", "// 그만&C7@\n止め\t그만&C7@\n")
        assert check(root)[1] == [
            'dicts/fix.tsv:3: 止 writes "말&AV@" on word -1, which may not conjugate',
            'src/core/rules/globals.txt:2: G 5 writes "말&AV@" on word +0, which may not conjugate',
            f"{BUILTIN}/phrases.tsv:2: a marker family in a table of plain text"], check(root)
        with contextlib.redirect_stdout(io.StringIO()):
            assert main(["--check", str(root)]) == 1
    print("marker-rows self-test: ok")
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
    print(f"marker rows: {count} rows read, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
