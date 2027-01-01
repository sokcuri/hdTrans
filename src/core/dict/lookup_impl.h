#pragma once
// The base records of a lookup of the word stage. Only lookup.cpp, for lines without ruby, and lookup_ruby.cpp include
// it: each compiles one copy, whose helpers the compiler inlines.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/dict/snapshot.h"
#include "core/text/utf8.h"

namespace hdTrans::dict {

namespace {

// The keys of the rows without text of modes 1..3, which only an empty text asks for.
constexpr std::array<std::string_view, 3> kSentinelKeys = {"D", "I", "V"};
constexpr int kBucketCount = 26;  // tags 'A'..'Z'
constexpr int kNil = -1;

// The ordering weight of an M (conjugation ending) candidate, keyed by its kind;
// higher sorts first.
int GobiInfValue(int8_t kind) {
    switch (kind) {
    case '9': case ':': return 0x63;
    case ';': case '=': return 0x62;
    case '0': return 0x61;
    case '1': return 0x60;
    case '2': return 0x5F;
    case '3': return 0x5E;
    case '4': return 0x5D;
    case '5': return 0x5C;
    case '6': return 0x5B;
    case '8': return 0x5A;
    case '<': return 0x59;
    case '7': return 0x58;
    }
    return 0x64;
}

// Candidates linked through child indexes while a lookup orders them.
struct Pool {
    struct Node {
        Candidate c;
        int child = kNil;
    };
    std::vector<Node> nodes;

    Pool() { nodes.reserve(32); }
    int Add(const Candidate& x) {
        nodes.push_back({x, kNil});
        return static_cast<int>(nodes.size()) - 1;
    }
    Candidate& At(int i) { return nodes[static_cast<std::size_t>(i)].c; }
    int8_t Tag(int i) const { return nodes[static_cast<std::size_t>(i)].c.codes->part.At(0); }
    std::size_t SourceLen(int i) const { return nodes[static_cast<std::size_t>(i)].c.source.size(); }
    int& Child(int i) { return nodes[static_cast<std::size_t>(i)].child; }
    int Tail(int i) {
        while (Child(i) != kNil) i = Child(i);
        return i;
    }
};

// Places c before the first candidate with a higher tag or the same tag and a
// shorter source.
int InsertUserCandidate(Pool& p, int list, int c) {
    const int8_t tag = p.Tag(c);
    if (list == kNil || p.Tag(list) > tag || (p.Tag(list) == tag && p.SourceLen(list) < p.SourceLen(c))) {
        p.Child(c) = list;
        return c;
    }
    int at = list;
    while (p.Child(at) != kNil) {
        const int next = p.Child(at);
        const int8_t t = p.Tag(next);
        if (t > tag || (t == tag && p.SourceLen(next) < p.SourceLen(c))) break;
        at = next;
    }
    p.Child(c) = p.Child(at);
    p.Child(at) = c;
    return list;
}

// Merges incoming into current by ascending tag, then longer source first. On equal
// tag and length the candidate from the prior dictionary wins; the current candidate
// gets "XXX" appended to its semantic codes when it loses to it, or when it is
// itself from the prior dictionary.
int MergeCandidates(Pool& p, int current, int incoming, std::string_view prior) {
    int head = kNil, last = kNil;
    auto take = [&](int x) {
        if (head == kNil) head = x;
        else p.Child(last) = x;
        last = x;
    };
    auto markXXX = [&](int x) {
        Candidate& c = p.At(x);
        c.codes = c.codes->withXXX;
    };
    while (current != kNil && incoming != kNil) {
        const int8_t c = p.Tag(current), i = p.Tag(incoming);
        const std::size_t cl = p.SourceLen(current), il = p.SourceLen(incoming);
        const Candidate& cur = p.At(current);
        const Candidate& inc = p.At(incoming);
        if (c < i || (c == i && cl > il)) {
            take(current);
            current = p.Child(current);
        } else if (c > i || cl < il) {
            take(incoming);
            incoming = p.Child(incoming);
        } else if (cur.codes->dict == prior) {
            markXXX(current);
            take(current);
            current = p.Child(current);
        } else if (inc.codes->dict == prior) {
            markXXX(current);
            take(incoming);
            incoming = p.Child(incoming);
        } else {
            take(current);
            current = p.Child(current);
        }
    }
    const int rest = current != kNil ? current : incoming;
    if (rest != kNil) take(rest);
    return head;
}

}  // namespace

// each(k, source, take) gives take the rows of key k, source.
template <class Each>
void Snapshot::BaseCandidatesOf(std::string_view text, LookupMode mode, const LookupContext& ctx, std::vector<Candidate>& list,
                                int& found, const Each& each) const {
    Pool pool;
    // User-dictionary matches.
    int out = kNil;
    int userCount = 0;
    for (const Dict* user : {&user_, ctx.user}) {
        if (!user) continue;
        user->Prefixes(text, [&](int k, std::size_t n) {
            user->EachRecord(k, [&](const Record& r) {
                userCount++;
                Candidate c;
                c.source = text.substr(0, n);
                c.target = r.target;
                c.codes = r.codes;
                out = InsertUserCandidate(pool, out, pool.Add(c));
                return true;
            });
        });
    }

    std::string_view query = text;
    const int m = static_cast<int>(mode);
    const bool sentinel = text.empty() && m >= 1 && m <= 3;
    if (sentinel) query = kSentinelKeys[static_cast<std::size_t>(m - 1)];
    std::array<int, 2 * kBucketCount> lists;
    lists.fill(kNil);
    int count = 0;
    base_.Prefixes(query, [&](int k, std::size_t n) {
        std::string_view source = query.substr(0, n);
        if (std::ranges::find(kSentinelKeys, source) != kSentinelKeys.end()) {
            // The letter in a text is no ending without text.
            if (!sentinel) return;
            source = {};
        }
        const Respelling* sp = Place(source);
        int mList = kNil;
        std::array<int, kBucketCount> insertAfter;
        insertAfter.fill(kNil);
        bool ended = false;
        each(k, source, [&](const Record& r) {
            if (r.codes->dict.SourceOnly()) return true;
            const PartCode major = r.codes->part;
            if (!major.LetterTag()) {
                ended = true;
                return false;
            }
            const char tag = major.Tag();
            if (!AcceptsTag(mode, tag)) return true;
            Candidate c;
            c.source = source;
            c.target = Respelled(sp, ctx.persons, source, r);
            c.codes = r.codes;
            c.rule = r.rule;
            c.id = r.id;
            const int data = pool.Add(c);
            const int bucket = tag - 'A';
            if (tag == 'M') {
                const int weight = GobiInfValue(major.At(3));
                if (mList == kNil || weight > GobiInfValue(pool.At(mList).codes->part.At(3))) {
                    pool.Child(data) = mList;
                    mList = data;
                } else {
                    int scan = mList;
                    while (pool.Child(scan) != kNil &&
                           weight <= GobiInfValue(pool.At(pool.Child(scan)).codes->part.At(3))) {
                        scan = pool.Child(scan);
                    }
                    pool.Child(data) = pool.Child(scan);
                    pool.Child(scan) = data;
                }
            } else if (!ctx.priorDict.empty() && r.codes->dict == ctx.priorDict) {
                pool.Child(data) = lists[static_cast<std::size_t>(kBucketCount + bucket)];
                lists[static_cast<std::size_t>(kBucketCount + bucket)] = data;
            } else if (insertAfter[static_cast<std::size_t>(bucket)] != kNil) {
                int& after = insertAfter[static_cast<std::size_t>(bucket)];
                pool.Child(data) = pool.Child(after);
                pool.Child(after) = data;
                after = data;
            } else {
                insertAfter[static_cast<std::size_t>(bucket)] = data;
                pool.Child(data) = lists[static_cast<std::size_t>(bucket)];
                lists[static_cast<std::size_t>(bucket)] = data;
            }
            count++;
            return true;
        });
        if (!ended && mList != kNil) {
            constexpr std::size_t kM = 'M' - 'A';
            pool.Child(pool.Tail(mList)) = lists[kM];
            lists[kM] = mList;
        }
    });

    if (mode == LookupMode::General) {
        // tail starts at the head of the user matches, so a prior bucket replaces every
        // user match after the first.
        int tail = out;
        for (int b = kBucketCount; b < 2 * kBucketCount; b++) {
            const int l = lists[static_cast<std::size_t>(b)];
            if (l == kNil) continue;
            if (out == kNil) out = l;
            else pool.Child(tail) = l;
            tail = pool.Tail(l);
        }
        for (int b = 0; b < kBucketCount; b++) {
            const int l = lists[static_cast<std::size_t>(b)];
            if (l == kNil) continue;
            out = out == kNil ? l : MergeCandidates(pool, out, l, ctx.priorDict);
        }
    } else {
        const std::size_t tag = static_cast<std::size_t>("UTSV"[m - 1] - 'A');
        if (lists[tag] != kNil) out = lists[tag];
        else if (lists[kBucketCount + tag] != kNil) out = lists[kBucketCount + tag];
    }
    found = userCount + count;
    list.clear();
    list.reserve(pool.nodes.size());
    for (int c = out; c != kNil; c = pool.Child(c)) list.push_back(pool.At(c));
}

}  // namespace hdTrans::dict
