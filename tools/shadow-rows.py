#!/usr/bin/env python3
"""Lists dictionary rows that shadow the reading of ordinary words.

A row shadows when its key can be split end to end into keys of the other dictionary files
(and a few joining kana or spaces), and translating the key in a sentence frame with and without the
row's files gives different Korean. Such a row hides the grammar or the words it is made of;
it is right only for a real name, title or set phrase (skills/check-shadow-rows).

  tools/shadow-rows.py HDTRANS DICTS OUT.tsv [--files GLOB] [--frame TEXT] [--all]
  tools/shadow-rows.py HDTRANS DICTS OUT.tsv --proper [--files GLOB] [--text FILE]
  tools/shadow-rows.py HDTRANS DICTS OUT.tsv --alias [--files GLOB] [--text FILE]
  tools/shadow-rows.py --self-test    checks --alias on a small fixture, without an engine

  --files GLOB   the files whose rows are checked, matched against file names in DICTS
                 (default names.*.tsv, with --proper base.tsv, with --alias names*.tsv); they are left out for the second
                 reading.
  --frame TEXT   the sentence around the key, {} standing for it (default {}だった。).
  --all          write every changed row; by default only the likely shadows: rows whose key
                 holds hiragana, or work titles (QWK) whose key holds no katakana (全然大丈夫),
                 and whose two readings share few Hangul syllables or, for a title, whose target
                 adds a comma that the key lacks (俺俺 나야, 나) or is a sentence (きっと大丈夫).
  --proper       check only the proper noun rows of the files (N130 with the Q code of a name, not
                 QA of an animal or plant); only those rows are left out for the second reading.
                 The likely shadows are then rows whose key holds hiragana, is a word of another
                 row (下品), is the stem of a word with okurigana (可愛 of 可愛い, 湯上 of 湯上がり) or
                 splits into words (学園前, 台の下).
  --alias        check the rows of the name layer whose target is no reading of the key: a nickname,
                 title or epithet given the name of the one it stands for (非常食, 海賊女帝), or a key given more name than it
                 holds (最優秀選手賞 메이저 리그 베이스볼 최우수 선수상). The rows themselves teach which
                 Hangul each character of a key takes; a row whose target, against its key and its
                 reading column, scores under ALIAS_SCORE is no reading. Only those rows are left out
                 for the second reading. A N110 row counts only when its target is the reading of
                 another key. Column similarity holds the kind: added (the second reading is the start
                 or the end of the target: cut the target to it), words (the key splits into words, or is a
                 word and a character that is a word: 非常|食),
                 shared (the target is the reading of another key) or other (a rare or foreign reading, a
                 localized name; most of these are right).
  --text FILE    read the lines of FILE that hold the key of a likely shadow (of any checked row
                 with --all) instead of the frame, and charge each line whose reading changes to
                 the longest such key whose target leaves it; every row with such a line is
                 written, most lines first (judge them by the lines).

OUT.tsv: file, id, key, class, sem, target, with, without, similarity; with --text: file, id, key,
class, sem, target, lines, then the first line's text, with and without.
"""
import argparse
import collections
import fnmatch
import math
import multiprocessing
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile

JOIN = set('のをにはがとでへもないきくしたや')
KANA = re.compile('[ぁ-ゖ]')
KATAKANA = re.compile('[ァ-ヺー]')
SPACE = set(' \u3000')
COMMA = re.compile('[,、，]')
SENTENCE = re.compile(r'(아|어|해|요|야)(였다|이었다)\.?$')
JAPANESE = re.compile('[ぁ-ゖァ-ヺ一-鿿]')
FRAME_END = re.compile(r'(이)?었다\.?$|였다\.?$')


def keys_of(dicts, skip):
    keys = set()
    for name in os.listdir(dicts):
        if not name.endswith('.tsv') or skip(name):
            continue
        for line in open(os.path.join(dicts, name), encoding='utf-8'):
            key = line.split('\t', 1)[0]
            if key and not key.startswith('#') and len(key) <= 12:
                keys.add(key)
    return keys


def splits(key, words):
    """Whether key is two or more words of words, joined by kana of JOIN or spaces. A
    one-character word counts only after a joining kana or a space (優しい男, 俺 俺) or right
    after the same word (俺俺)."""
    n = len(key)
    parts = [-1] * (n + 1)
    parts[0] = 0
    for i in range(n):
        if parts[i] < 0:
            continue
        if key[i] in SPACE:
            parts[i + 1] = max(parts[i + 1], parts[i])
            continue
        if key[i] in JOIN:
            parts[i + 1] = max(parts[i + 1], parts[i] + 1)
        for j in range(i + 1, min(n, i + 12) + 1):
            single = (i > 0 and (key[i - 1] in JOIN or key[i - 1] in SPACE or key[i - 1] == key[i])) or key[j:j + 1] == key[i]
            if (j - i >= 2 or single) and key[i:j] in words:
                parts[j] = max(parts[j], parts[i] + 1)
    return parts[n] >= 2


def proper(c):
    """Whether the columns of a row are a proper noun row: N130 with the Q code of a name (QPN, QCT, QID), not QA."""
    sem = c[3] if len(c) > 3 else ''
    return c[2] == 'N130' and any(sem[i] == 'Q' and sem[i + 1:i + 2] != 'A' for i in range(0, len(sem) - 2, 3))


def proper_words(dicts):
    """The keys of every row that is no proper noun row."""
    keys = set()
    for name in os.listdir(dicts):
        if not name.endswith('.tsv'):
            continue
        for line in open(os.path.join(dicts, name), encoding='utf-8'):
            c = line.rstrip('\n').split('\t')
            if len(c) > 2 and c[0] and not c[0].startswith('#') and c[0] != 'key' and not proper(c) and len(c[0]) <= 12:
                keys.add(c[0])
    return keys


def syllables(text):
    return {c for c in FRAME_END.sub('', text) if '가' <= c <= '힣'}


def main():
    if sys.argv[1:] == ['--self-test']:
        return self_test()
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('hdtrans')
    ap.add_argument('dicts')
    ap.add_argument('out')
    ap.add_argument('--files')
    ap.add_argument('--frame', default='{}だった。')
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--proper', action='store_true')
    ap.add_argument('--alias', action='store_true')
    ap.add_argument('--text')
    a = ap.parse_args()
    if a.files is None:
        a.files = 'base.tsv' if a.proper else 'names*.tsv' if a.alias else 'names.*.tsv'
    if a.alias:
        return check_alias(a)
    if a.proper:
        return check_proper(a)

    checked = lambda name: fnmatch.fnmatch(name, a.files)
    words = keys_of(a.dicts, checked)
    rows = []
    for name in sorted(os.listdir(a.dicts)):
        if not checked(name):
            continue
        for line in open(os.path.join(a.dicts, name), encoding='utf-8'):
            c = line.rstrip('\n').split('\t')
            if len(c) < 3 or not c[0] or c[0].startswith('#'):
                continue
            key = c[0]
            if any(ch.isascii() and ch != ' ' for ch in key) or key in words or not splits(key, words):
                continue
            rows.append((name, c[-1], key, c[2], c[3] if len(c) > 3 else '', c[1]))
    print(f'{len(rows)} rows split into words', file=sys.stderr)

    work = tempfile.mkdtemp()
    without_dir = os.path.join(work, 'dicts')
    shutil.copytree(a.dicts, without_dir, ignore=lambda d, names: [n for n in names if checked(n)])
    text = '\n'.join(a.frame.replace('{}', r[2]) for r in rows) + '\n'
    env = dict(os.environ, HDTRANS_CACHE_DIR='off')

    def read(d):
        p = subprocess.run([a.hdtrans, '--dicts', d, '--each'], input=text, capture_output=True, text=True, env=env)
        if p.returncode != 0:
            sys.exit(p.stderr)
        return p.stdout.split('\n')

    with_rows, without_rows = read(a.dicts), read(without_dir)
    shutil.rmtree(work)
    n = 0
    with open(a.out, 'w', encoding='utf-8') as out:
        out.write('file\tid\tkey\tclass\tsem\ttarget\twith\twithout\tsimilarity\n')
        for r, w, wo in zip(rows, with_rows, without_rows):
            if w == wo:
                continue
            sw, swo = syllables(w), syllables(wo)
            sim = len(sw & swo) / len(sw | swo) if sw and swo else 0.0
            title = r[4].startswith('QWK') and not KATAKANA.search(r[2])
            # A title that adds a comma the key lacks (俺俺 나야, 나) or that is a whole sentence,
            # so that the frame's copula follows a predicate (きっと大丈夫 분명 괜찮아였다), is no
            # reading of the key.
            added = title and ((',' in r[5] and not COMMA.search(r[2])) or (SENTENCE.search(w) and not SENTENCE.search(wo)))
            if not a.all and not ((KANA.search(r[2]) or title) and (sim < 0.4 or added) and swo and not JAPANESE.search(wo)):
                continue
            out.write('\t'.join([*r, w, wo, f'{sim:.2f}']) + '\n')
            n += 1
    print(f'{n} rows written to {a.out}', file=sys.stderr)


def charge(a, rows, read, without_dir):
    """Reads the lines of a.text that hold the key of a row with and without the rows, and writes every row
    that a changed line is charged to, most lines first."""
    by_key = collections.defaultdict(list)
    for r in rows:
        by_key[r[2]].append(r)
    lines = []
    for line in open(a.text, encoding='utf-8').read().split('\n'):
        if line and any(line[i:j] in by_key for i in range(len(line)) for j in range(i + 1, min(len(line), i + 12) + 1)):
            lines.append(line)
    text = '\n'.join(lines) + '\n'
    with_rows, without_rows = read(a.dicts, text), read(without_dir, text)
    charged = collections.defaultdict(list)
    for line, w, wo in zip(lines, with_rows, without_rows):
        if w == wo:
            continue
        ws, wos = w.replace(' ', ''), wo.replace(' ', '')
        hits = [r for i in range(len(line)) for j in range(i + 1, min(len(line), i + 12) + 1) for r in by_key.get(line[i:j], ())
                if r[5].replace(' ', '') and ws.count(r[5].replace(' ', '')) > wos.count(r[5].replace(' ', ''))]
        hits = [h for h in hits if not any(h[2] != g[2] and h[2] in g[2] for g in hits)]
        for h in dict.fromkeys(hits):
            charged[h].append((line, w, wo))
    with open(a.out, 'w', encoding='utf-8') as out:
        out.write('file\tid\tkey\tclass\tsem\ttarget\tlines\ttext\twith\twithout\n')
        for r, seen in sorted(charged.items(), key=lambda kv: -len(kv[1])):
            out.write('\t'.join([*r, str(len(seen)), *seen[0]]) + '\n')
    print(f'{len(charged)} rows written to {a.out}', file=sys.stderr)


def check_proper(a):
    checked = lambda name: fnmatch.fnmatch(name, a.files)
    words = proper_words(a.dicts)
    # The stems of the words with okurigana: the kanji part before the hiragana that ends them.
    stems = {re.sub('[ぁ-ゖ]+$', '', w) for w in words if KANA.search(w[-1:]) and re.search('[一-鿿]', w)}
    rows = []
    for name in sorted(os.listdir(a.dicts)):
        if not checked(name):
            continue
        for line in open(os.path.join(a.dicts, name), encoding='utf-8'):
            c = line.rstrip('\n').split('\t')
            if len(c) < 4 or not c[0] or c[0].startswith('#') or not proper(c):
                continue
            key = c[0]
            rid = c[9] if name == 'base.tsv' and len(c) > 9 else c[-1]
            if any(ch.isascii() and ch != ' ' for ch in key):
                continue
            likely = KANA.search(key) or key in words or key in stems or splits(key, words)
            if a.all or likely:
                rows.append((name, rid, key, c[2], c[3], c[1]))
    print(f'{len(rows)} proper rows checked', file=sys.stderr)

    work = tempfile.mkdtemp()
    without_dir = os.path.join(work, 'dicts')
    shutil.copytree(a.dicts, without_dir)
    for name in os.listdir(without_dir):
        if checked(name):
            path = os.path.join(without_dir, name)
            kept = [l for l in open(path, encoding='utf-8').read().split('\n') if not proper(l.split('\t') + [''] * 3)]
            open(path, 'w', encoding='utf-8').write('\n'.join(kept))
    env = dict(os.environ, HDTRANS_CACHE_DIR='off')

    def read(d, text):
        p = subprocess.run([a.hdtrans, '--dicts', d, '--each'], input=text, capture_output=True, text=True, env=env)
        if p.returncode != 0:
            sys.exit(p.stderr)
        return p.stdout.split('\n')

    if a.text:
        charge(a, rows, read, without_dir)
        shutil.rmtree(work)
        return

    text = '\n'.join(a.frame.replace('{}', r[2]) for r in rows) + '\n'
    with_rows, without_rows = read(a.dicts, text), read(without_dir, text)
    shutil.rmtree(work)
    n = 0
    with open(a.out, 'w', encoding='utf-8') as out:
        out.write('file\tid\tkey\tclass\tsem\ttarget\twith\twithout\tsimilarity\n')
        for r, w, wo in zip(rows, with_rows, without_rows):
            if w == wo:
                continue
            sw, swo = syllables(w), syllables(wo)
            sim = len(sw & swo) / len(sw | swo) if sw and swo else 0.0
            out.write('\t'.join([*r, w, wo, f'{sim:.2f}']) + '\n')
            n += 1
    print(f'{n} rows written to {a.out}', file=sys.stderr)


# A row whose target scores under this per character is no reading of its key.
ALIAS_SCORE = -3
SCORE = None  # what readings() learned, for worth() in the workers
SMALL = set('ぁぃぅぇぉゃゅょっんーァィゥェォャュョッン')


def characters(text):
    """The characters of a key, small kana, ん and ー with the kana before them."""
    out = []
    for ch in text:
        if ch in ' \u3000・=＝-':
            continue
        if out and ch in SMALL:
            out[-1] += ch
        else:
            out.append(ch)
    return out


def align(chars, korean, score):
    """The best split of korean over chars, up to five syllables for a kanji and three for a kana, as
    (total score, [(character, syllables)]), or None."""
    n = len(korean)
    best = [None] * (n + 1)
    best[0] = (0.0, None)
    for ch in chars:
        most = 5 if len(ch) == 1 and '一' <= ch <= '鿿' else 3
        after = [None] * (n + 1)
        for j, at in enumerate(best):
            if at is None:
                continue
            for k in range(j, min(n, j + most) + 1):
                v = at[0] + score(ch, korean[j:k])
                if after[k] is None or v > after[k][0]:
                    after[k] = (v, (at[1], ch, korean[j:k]))
        best = after
    if best[n] is None:
        return None
    pairs, node = [], best[n][1]
    while node:
        pairs.append(node[1:])
        node = node[0]
    return best[n][0], pairs


def readings(rows):
    """The score of a character read as some Hangul, learned from the N130 rows by four rounds of aligning."""
    train = [(characters(r[2]), hangul(r[5])) for r in rows if r[3] == 'N130' and 1 < len(r[2]) <= 8 and
             re.fullmatch('[一-鿿々ぁ-ゖァ-ヺー・]+', r[2])]
    train = [t for t in train if 0 < len(t[1]) <= 12]
    random.Random(1).shuffle(train)

    def score(ch, korean):
        return -abs(len(korean) - (1.6 if '一' <= ch <= '鿿' else 1)) - (0 if korean else 3)
    for size in (60000, 120000, 250000, 250000):
        seen = collections.defaultdict(collections.Counter)
        for chars, korean in train[:size]:
            for ch, part in (align(chars, korean, score) or (0, []))[1]:
                seen[ch][part] += 1
        total = {ch: sum(c.values()) for ch, c in seen.items()}

        # What one row alone shows is no evidence.
        def score(ch, korean, seen=seen, total=total):
            n = seen[ch][korean] if ch in seen else 0
            return math.log((max(0, n - 1) + 0.002 * 0.1 ** len(korean)) / (total.get(ch, 0) + 1))
    return score


def hangul(text):
    return ''.join(c for c in text if '가' <= c <= '힣')


def worth(r):
    """How well the target of a row (file, id, key, class, sem, target, reading) reads its key or its reading
    column, per character; 0 for a target without Hangul."""
    korean = hangul(r[5])
    if not korean:
        return 0.0
    found = [(align(chars, korean, SCORE), len(chars)) for chars in (characters(r[2]), characters(r[6])) if chars]
    return max((f[0] / n for f, n in found if f), default=float('-inf'))


def no_readings(every, words):
    """The rows whose target is no reading of their key, and the keys that each target is a reading of."""
    global SCORE
    SCORE = readings(every)
    if len(every) > 10000 and 'fork' in multiprocessing.get_all_start_methods():
        with multiprocessing.get_context('fork').Pool() as pool:
            values = pool.map(worth, every, chunksize=2000)
    else:
        values = list(map(worth, every))
    named = collections.defaultdict(set)
    for r, v in zip(every, values):
        if v > ALIAS_SCORE + 1 and r[4].startswith(('QPN', 'QCT')):
            named[hangul(r[5])].add(r[2])
    return [r[:6] for r, v in zip(every, values)
            if v < ALIAS_SCORE and len(r[2]) > 1 and r[2] not in words and not any(ch.isascii() for ch in r[2]) and
            (r[3] == 'N130' or named[hangul(r[5])] - {r[2]})], named


def kind_of(r, without, words, named):
    """added, words, shared or other (see --alias) for a row and its second reading in the frame."""
    literal, parts = hangul(FRAME_END.sub('', without)), r[5].split(' ')
    if literal in [hangul(' '.join(p)) for i in range(1, len(parts)) for p in (parts[:i], parts[i:])]:
        return 'added'
    if splits(r[2], words) or (r[2][:-1] in words and r[2][-1] in words):
        return 'words'
    return 'shared' if named[hangul(r[5])] - {r[2]} else 'other'


def self_test():
    """--alias on a small made-up name layer: readings pass, an alias and an added word are found."""
    heads = {'山': '야마', '川': '카와', '森': '모리', '石': '이시', '木': '키', '高': '타카'}
    tails = {'田': '다', '本': '모토', '口': '구치', '村': '무라', '下': '시타', '野': '노'}
    row = lambda key, target, reading='', sem='QPNVHn', cls='N130': ('names', key, key, cls, sem, target, reading)
    every = [row(h + t, heads[h] + tails[t]) for h in heads for t in tails]
    every += [row('非常食', '야마다'), row('最優秀賞', '모리 최우수상', sem='QWK'), row('石森', '이시모리'), row('大賞', '야마다', cls='N110'),
              row('小賞', '작은 상', cls='N110')]
    words = {'非常', '食', '最優秀賞品', '小賞品'}
    rows, named = no_readings(every, words)
    found = [r[2] for r in rows]
    assert found == ['非常食', '最優秀賞', '大賞'], found
    kinds = [kind_of(r, wo, words, named) for r, wo in zip(rows, ['비상식이었다.', '최우수상이었다.', '대상이었다.'])]
    assert kinds == ['words', 'added', 'shared'], kinds
    print('shadow-rows: self-test passed')


def check_alias(a):
    checked = lambda name: fnmatch.fnmatch(name, a.files)
    words = keys_of(a.dicts, lambda name: name.startswith(('names', 'pack-')) or name == 'seg-costs.tsv')
    every = []
    for name in sorted(os.listdir(a.dicts)):
        if not checked(name):
            continue
        for line in open(os.path.join(a.dicts, name), encoding='utf-8'):
            c = line.rstrip('\n').split('\t')
            if len(c) >= 13 and c[0] and not c[0].startswith('#') and c[0] != 'key':
                every.append((name, c[12], c[0], c[2], c[3], c[1], c[11]))
    rows, named = no_readings(every, words)
    print(f'{len(rows)} rows are no reading of their key', file=sys.stderr)

    work = tempfile.mkdtemp()
    without_dir = os.path.join(work, 'dicts')
    shutil.copytree(a.dicts, without_dir)
    ids = {r[1] for r in rows}
    for name in filter(checked, os.listdir(without_dir)):
        path = os.path.join(without_dir, name)
        kept = [l for l in open(path, encoding='utf-8').read().split('\n') if l.rsplit('\t', 1)[-1] not in ids]
        open(path, 'w', encoding='utf-8').write('\n'.join(kept))
    env = dict(os.environ, HDTRANS_CACHE_DIR='off')

    def read(d, text):
        p = subprocess.run([a.hdtrans, '--dicts', d, '--each'], input=text, capture_output=True, text=True, env=env)
        if p.returncode != 0:
            sys.exit(p.stderr)
        return p.stdout.split('\n')

    if a.text:
        charge(a, rows, read, without_dir)
        shutil.rmtree(work)
        return
    text = '\n'.join(a.frame.replace('{}', r[2]) for r in rows) + '\n'
    with_rows, without_rows = read(a.dicts, text), read(without_dir, text)
    shutil.rmtree(work)
    kinds = collections.Counter()
    with open(a.out, 'w', encoding='utf-8') as out:
        out.write('file\tid\tkey\tclass\tsem\ttarget\twith\twithout\tsimilarity\n')
        for r, w, wo in zip(rows, with_rows, without_rows):
            if w == wo or JAPANESE.search(wo):
                continue
            kind = kind_of(r, wo, words, named)
            kinds[kind] += 1
            out.write('\t'.join([*r, w, wo, kind]) + '\n')
    print(f'{sum(kinds.values())} rows written to {a.out}: {dict(kinds)}', file=sys.stderr)


if __name__ == '__main__':
    main()
