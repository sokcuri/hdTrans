// Rendering of the accepted names as Hangul: the plain-dictionary rendering, the kana
// reading of the document, the readings table, a numbered name as its name and number,
// the head of a longer katakana name, the name layer's person rendering, and the katakana
// transliteration.
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/names/chars.h"
#include "core/names/readings.h"
#include "core/names/given.h"
#include "core/names/registry.h"
#include "core/dict/classes.h"
#include "core/text/hangul.h"
#include "core/word/kana.h"

namespace hdTrans::names {

using namespace internal;

namespace {

// s with each final ㄱ, ㄹ and ㅂ written as a syllable 크, 르 and 프 after its syllable (알 아르,
// 샬 샤르), the two spellings of a katakana ク, ル and プ after a vowel, but a final ㄹ before
// an initial ㄹ dropped (알렉 아렉, 필리 피리), the Korean spelling of a single ラ-row kana.
std::string OpenFinals(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        const text::Rune r = RuneAt(s, i);
        i += r.size;
        int open = -1;  // the initial of the syllable of the final
        switch (text::Final(r.cp)) {
            case text::kFinalGiyeok: open = text::kInitialKieuk; break;
            case text::kFinalRieul: open = text::kInitialRieul; break;
            case text::kFinalBieup: open = text::kInitialPieup; break;
        }
        if (open < 0) {
            text::AppendRune(out, r.cp);
            continue;
        }
        text::AppendRune(out, text::SetFinal(r.cp, text::kFinalNone));
        const auto next = i < s.size() ? text::Split(RuneAt(s, i).cp) : std::nullopt;
        if (open != text::kInitialRieul || !next || next->initial != text::kInitialRieul) {
            text::AppendRune(out, text::Join(open, text::kVowelEu, text::kFinalNone));
        }
    }
    return out;
}

// The leading syllables of kr, short of all of kr, that read x: they spell its
// transliteration, the last maybe without a final x lacks (유필리아 유피, 레온하르트 레오),
// with finals taken as OpenFinals writes them (아르가르드 아르, 알렉산드르 알렉); else they sound
// as it (text::SameSound), as many syllables before fewer or more. "" when none do.
std::string AlignedHead(const std::string& kr, std::string_view x) {
    std::string tr;
    if (!word::TransliterateName(x, tr) || !IsHangulText(tr)) return "";
    tr = OpenFinals(tr);
    const std::size_t n = RuneCount(tr);
    std::string head, best;
    int rank = 3;
    for (std::size_t i = 0; i < kr.size();) {
        const text::Rune r = RuneAt(kr, i);
        i += r.size;
        if (i >= kr.size() || !text::Split(r.cp)) break;
        std::string open = head;
        head += kr.substr(i - r.size, r.size);
        text::AppendRune(open, text::SetFinal(r.cp, text::kFinalNone));
        for (const std::string* h : {&head, &open}) {
            const std::string key = OpenFinals(*h);
            const int ra = key == tr ? 0 : !text::SameSound(key, tr) ? 3 : RuneCount(key) == n ? 1 : 2;
            if (ra < rank) {
                rank = ra;
                best = *h;
            }
        }
    }
    return best;
}

// The syllables of kr, the rendering of the katakana word x+y, that render x: the leading
// syllables that sound as x (AlignedHead), else kr less the transliteration of y when kr
// ends with it, else as many syllables as x has morae.
std::string SyllableHead(const std::string& kr, std::string_view x, std::string_view y) {
    if (std::string h = AlignedHead(kr, x); !h.empty()) return h;
    std::string tail;
    if (word::TransliterateName(y, tail) && !tail.empty() && kr.size() > tail.size() && kr.ends_with(tail)) {
        return kr.substr(0, kr.size() - tail.size());
    }
    const std::size_t n = RuneCount(text::FromKana(x, text::Preset::Fan));
    std::vector<std::size_t> starts;
    for (std::size_t i = 0; i < kr.size(); i += RuneAt(kr, i).size) starts.push_back(i);
    if (n > 0 && n < starts.size()) return kr.substr(0, starts[n]);
    return "";
}


// s written for comparing sound classes: a syllable that repeats the vowel of the one before it with no initial
// dropped (니이나 니나), and with finals, a final ㄹ written as 르 and 루 as 르 (일 이르, 이루 이르).
std::string SoundClassKey(std::string_view s, bool finals) {
    constexpr int kIeung = 11, kVowelU = 13;  // ㅇ, ㅜ
    std::string out;
    int prevVowel = -1;
    for (std::size_t i = 0; i < s.size();) {
        const text::Rune r = RuneAt(s, i);
        i += r.size;
        const auto syl = text::Split(r.cp);
        if (!syl) {
            text::AppendRune(out, r.cp);
            prevVowel = -1;
            continue;
        }
        if (syl->initial == kIeung && syl->final == text::kFinalNone && syl->vowel == prevVowel) continue;
        char32_t cp = r.cp;
        if (finals && syl->initial == text::kInitialRieul && syl->vowel == kVowelU && syl->final == text::kFinalNone) {
            cp = text::Join(text::kInitialRieul, text::kVowelEu, text::kFinalNone);
        }
        if (finals && syl->final == text::kFinalRieul) {
            text::AppendRune(out, text::SetFinal(cp, text::kFinalNone));
            text::AppendRune(out, text::Join(text::kInitialRieul, text::kVowelEu, text::kFinalNone));
        } else {
            text::AppendRune(out, cp);
        }
        prevVowel = syl->vowel;
    }
    return out;
}

// Whether the row Korean kr writes the transliteration tr's sound in another class only (SoundClassKey).
bool SameSoundClass(std::string_view kr, std::string_view tr, bool finals) {
    return SoundClassKey(kr, finals) == SoundClassKey(tr, finals);
}

}  // namespace

std::string Registry::Dict() {
    std::string b;
    for (const std::string& t : Names()) {
        const Name n = Accepted().at(t);
        const std::string kr = RenderName(t, n);
        if (kr.empty()) continue;
        // A listed name, a family name too, takes the spacing and particles of a person name.
        if (listed_.count(t) > 0) {
            b += t + "\t" + kr + "\tname\n";
            continue;
        }
        const DictFlags f = Flags(t);
        std::string pos = "n";
        // A place of the dictionaries that only a gloss names (五村（ごのむら）) stays a place.
        const bool place = f.city && !f.person && !n.label && hon_.count(t) == 0 && kanaHon_.count(t) == 0;
        if (!n.hasParts && (n.surname || (f.surname && !f.given))) {
            pos = "surname";
        } else if (place) {
            pos = "place";
        } else if (n.person) {
            pos = "name";
        }
        b += t + "\t" + kr + "\t" + pos + "\n";
    }
    // The kana of a common word the document repeats (がん 癌), a noun wherever it stands.
    for (const auto& [t, row] : kanaWords_) b += t + "\t" + row + "\n";
    if (!chan.empty()) b += "ちゃん\t" + chan + "\thon\n";
    return b;
}

std::string Registry::Render(std::string_view t) {
    const auto& acc = Accepted();
    const auto it = acc.find(std::string(t));
    if (it == acc.end()) return "";
    const Name n = it->second;
    return RenderName(t, n);
}

std::vector<Listed> Registry::Proposed() {
    std::vector<Listed> out;
    for (const auto& [t, n] : Accepted()) {
        // The names the document learned itself (BuildDocument) are proposed as it reads them.
        if (const auto l = listed_.find(t); l != listed_.end()) {
            if (l->second.source == kLearnedSource) out.push_back(l->second);
            continue;
        }
        if (n.rowPart) continue;
        std::string kr = RenderName(t, n);
        if (kr.empty()) continue;
        const DictFlags f = Flags(t);
        ListKind kind = ListKind::Given;
        if (n.hasParts) {
            kind = ListKind::Full;
        } else if (n.surname || (f.surname && !f.given)) {
            kind = ListKind::Family;
        } else if (f.city && !f.person && !n.label && hon_.count(t) == 0 && kanaHon_.count(t) == 0) {
            kind = ListKind::Place;
        }
        out.push_back(Listed{t, std::move(kr), kind, n.honorificOnly});
    }
    return out;
}

std::string Registry::RubyReading(std::string_view t) const {
    const auto r = reading_.find(std::string(t));
    return r == reading_.end() ? std::string() : r->second;
}

bool Registry::Guessed(std::string_view t) {
    const auto it = Accepted().find(std::string(t));
    const std::vector<std::string> parts = it != Accepted().end() && it->second.hasParts ? it->second.parts : std::vector<std::string>{std::string(t)};
    return std::any_of(parts.begin(), parts.end(), [&](const std::string& p) {
        if (!AllRunes(p, IsKanji) || listed_.count(p) > 0 || tables_->fixed.count(p) > 0 || rowParts_.count(p) > 0 || tables_->readings.count(p) > 0) return false;
        const auto r = reading_.find(p);
        if (const auto part = internal::NamePart(p); part && !part->one) return false;
        return (r == reading_.end() || r->second.empty()) && Flags(p).records == 0 && Flags(p).layerName.empty() && NonPlaceLayerReading(p).empty();
    });
}

std::string Registry::RenderName(std::string_view t, const Name& n) {
    if (const auto l = listed_.find(std::string(t)); l != listed_.end()) return l->second.ko;
    if (!n.hasParts) return n.layer.empty() ? RenderPart(t, true) : n.layer;
    std::string own, out;  // by the parts alone, and with the words of the full name's row
    for (std::size_t i = 0; i < n.parts.size(); i++) {
        // A common word that GivenSplit took for the surname is the person of the name layer there (氷室将嗣
        // 히무로 마사츠구, not 빙실).
        const auto surname = i == 0 ? commonSurnames_.find(n.parts[i]) : commonSurnames_.end();
        const bool read = reading_.count(n.parts[i]) > 0 || listed_.count(n.parts[i]) > 0;
        const std::string part = surname != commonSurnames_.end() && !surname->second.empty() && !read ? surname->second
                                    : RenderPart(n.parts[i], false, t.find("・") != std::string_view::npos || t.find("＝") != std::string_view::npos);
        if (part.empty()) return "";
        const bool byRow = n.row.size() == n.parts.size() && !ReadByUser(n.parts[i]) && !text::SameKana(part, n.row[i]);
        if (i > 0) {
            own += " ";
            out += " ";
        }
        own += part;
        out += byRow ? RowSpelling(n.parts[i], n.row[i]) : part;
    }
    if (!n.layer.empty() && (!text::SameKana(own, n.layer) || RuneCount(own) != RuneCount(n.layer))) return n.layer;
    return out;
}

bool Registry::ReadByUser(const std::string& part) const {
    const auto l = listed_.find(part);
    return !RubyReading(part).empty() || (l != listed_.end() && l->second.source != kLearnedSource) || tables_->fixed.count(part) > 0 ||
           tables_->loaded.count(part) > 0;
}

std::string Registry::RowReading(std::string_view t) {
    const auto& names = Accepted();
    const auto n = names.find(std::string(t));
    return n == names.end() || n->second.hasParts ? "" : n->second.layer;
}

std::string Registry::OwnSpelling(std::string_view part, const std::string& word) {
    for (const std::string& s : PersonSpellings(part)) {
        if (text::SameKana(s, word)) return s;
    }
    return "";
}

std::string Registry::RowSpelling(std::string_view part, const std::string& word) {
    const std::string own = OwnSpelling(part, word);
    return own.empty() ? word : own;
}

std::string Registry::Written(std::string_view kana) const {
    if (preset == text::Preset::FanShort && AllRunes(kana, IsKatakana)) return text::FromKana(kana, text::Preset::Fan);
    return text::FromKana(kana, preset, preset == text::Preset::FanShort);
}

std::string Registry::CompoundSpelling(std::string_view t) {
    std::vector<std::string> spellings;
    for (const dict::Record& rec : snap_->NameRecords(t)) {
        if (rec.codes != nullptr && rec.codes->sem.Text().starts_with("QPN") && IsHangulText(rec.target)) {
            spellings.emplace_back(rec.target);
        }
    }
    if (spellings.empty()) return "";
    for (auto it = kataRuns_.lower_bound(std::string(t)); it != kataRuns_.end() && it->starts_with(t); ++it) {
        if (it->size() == t.size()) continue;
        std::vector<std::string_view> targets;
        for (const dict::Record& rec : snap_->NameRecords(*it)) targets.push_back(rec.target);
        for (const dict::Candidate& rec : snap_->RetrieveRecords(*it, dict::LookupMode::General)) {
            if (rec.source == *it) targets.push_back(rec.target);
        }
        for (const std::string_view target : targets) {
            for (const std::string& sp : spellings) {
                if (target.starts_with(sp) && (target.size() == sp.size() || target.substr(sp.size()).starts_with(" "))) return sp;
            }
        }
    }
    return "";
}

std::string Registry::RenderPart(std::string_view t, bool whole, bool chain) {
    const std::string key(t);
    if (const auto l = listed_.find(key); l != listed_.end()) return l->second.ko;
    if (const auto f = tables_->fixed.find(key); f != tables_->fixed.end() && !f->second.empty()) return f->second;
    if (const auto r = reading_.find(key); r != reading_.end() && !r->second.empty()) {
        // A reading in katakana that is a person of the base dictionary keeps its Korean (金(キム) 김).
        if (snap_ != nullptr && AllRunes(r->second, IsKatakana)) {
            if (std::string kr = BasePersonReading(r->second); !kr.empty()) return kr;
        }
        return Written(r->second);
    }
    Accepted();
    if (const auto rp = rowParts_.find(key); rp != rowParts_.end()) return rp->second;
    if (const auto v = tables_->readings.find(key); v != tables_->readings.end() && !v->second.empty()) {
        if (IsKanaText(v->second)) return Written(v->second);
        return v->second;
    }
    if (const auto x = numbered_.find(key); x != numbered_.end()) {
        const std::string head = RenderPart(x->second, true);
        const std::string number = Written(std::string_view(key).substr(x->second.size()));
        if (!head.empty() && IsHangulText(number)) return head + number;
    }
    if (const std::string kr = ChainPart(t); !kr.empty()) return kr;
    const bool katakana = AllRunes(t, IsKatakana);
    if (const std::string kr = PrefixForm(t); !kr.empty()) return kr;
    // A katakana name with a person row reads as a line alone reads it: as the first row of the base dictionary
    // where a person row spells it so, else as the base dictionary's person row, else by its own sound where a
    // person row of the name layer sounds so (アイバン 아이반 beside 이반). A name no other dictionary has reads
    // as its first person row (マチルダ 마틸다, not 마치르다), else as a name-layer row of another kind that spells
    // the kana's own sound. The transliteration is for the rest.
    if (katakana && snap_ != nullptr) {
        const auto rowReading = [&]() -> std::string {
            const std::vector<dict::Record> rows = snap_->NameRecords(t);
            const std::string person = BasePersonReading(t);
            for (const dict::Candidate& rec : snap_->RetrieveRecords(t, dict::LookupMode::General)) {
                if (rec.codes == nullptr || rec.source != t) continue;
                if (IsHangulText(rec.target) &&
                    (rec.target == person || std::any_of(rows.begin(), rows.end(), [&](const dict::Record& r) {
                         return r.codes != nullptr && r.codes->sem.HasPrefix("QPN") && r.target == rec.target;
                     }))) {
                    return std::string(rec.target);
                }
                break;
            }
            if (!person.empty()) return person;
            const std::string fan = text::FromKana(t, text::Preset::Fan);
            const auto sounding = [&](bool ofPerson) -> std::string {
                for (const dict::Record& rec : rows) {
                    if (rec.codes == nullptr || rec.codes->part.Empty() || rec.codes->part.Tag() != 'N' || !IsHangulText(rec.target)) continue;
                    if (rec.codes->sem.HasPrefix("QPN") != ofPerson) continue;
                    if (!fan.empty() && text::SameSound(rec.target, fan)) return std::string(rec.target);
                }
                return "";
            };
            if (std::string kr = sounding(true); !kr.empty()) return kr;
            if (Flags(t).records == 0) {
                if (std::string kr = Flags(t).layerName; !kr.empty()) return kr;
                if (std::string kr = sounding(false); !kr.empty()) return kr;
            }
            return "";
        };
        if (std::string kr = rowReading(); !kr.empty()) {
            // The transliteration where the row only writes the same sound in more syllables: a long vowel as a
            // doubled syllable (ニーナ 니나, not 니이나), and in a part of a longer name a final ル as a syllable (イル 일,
            // but レイチェル keeps its row's 레이첼).
            if (std::string tr; word::TransliterateName(t, tr) && IsHangulText(tr) && tr != kr && RuneCount(tr) < RuneCount(kr) &&
                SameSoundClass(kr, tr, chain)) {
                return tr;
            }
            return kr;
        }
    }
    const std::string layer = Flags(t).layerName;
    if (snap_ != nullptr) {
        for (const dict::Candidate& rec : snap_->RetrieveRecords(t, dict::LookupMode::General)) {
            if (rec.codes == nullptr) continue;
            const std::string_view sem = rec.codes->sem.Text(), attr = rec.codes->gram.Text();
            if (sem.starts_with("QPN") || attr.starts_with("Wa") || attr.starts_with("Wb") || rec.target == layer) {
                if (IsHangulText(rec.target)) return std::string(rec.target);
            }
        }
    }
    const auto acc = Accepted().find(key);
    const bool given = acc != Accepted().end() && acc->second.given;
    // A common kanji word that honorifics have shown to be a person reads as the person of
    // the name layer (葉月さん 하즈키), not as the first row of the word.
    const bool called = acc != Accepted().end() && hon_.count(key) > 0 && AllRunes(t, IsKanji) && Flags(t).common &&
                        LayerReading(t);
    if (!layer.empty() && !katakana && ((!Flags(t).common && RuneCount(t) > 1) || given || called)) return layer;
    // A katakana name that starts a longer katakana word of the document reads as the dictionary reads it
    // there, by a spelling of the name layer that word's Korean starts with (グリッドマン 그리드맨 beside
    // グリッドマンユニバース 그리드맨 유니버스), not by a fresh reading of its kana (그릿드만).
    if (katakana && snap_ != nullptr) {
        if (std::string kr = CompoundSpelling(t); !kr.empty()) return kr;
    }
    if (std::string kr = whole && katakana && snap_ != nullptr ? snap_->NameReading(t) : PersonName(t);
        IsHangulText(kr)) {
        return kr;
    }
    if (katakana) {
        std::string tr;
        if (word::TransliterateName(t, tr) && IsHangulText(tr)) return tr;
    }
    // A name written in hiragana is written as it is spelled, long vowels too (ううっ).
    if (AllRunes(t, IsHiragana)) {
        if (std::string kr = text::FromKana(t, text::Preset::Fan); IsHangulText(kr)) return kr;
    }
    // A surname or given name the dictionaries have only inside full names: of two or more it comes before a guess, of
    // one after it (UnlistedName).
    const DictFlags pf = Flags(t);
    const bool part = (pf.partSurname || pf.partGiven) && framedOnly_.count(key) == 0;
    if (part && !pf.partOne) return std::string(internal::NamePart(t)->ko);
    if (const auto g = guessedGivens_.find(key); g != guessedGivens_.end() && IsHangulText(g->second)) return g->second;
    // A two-kanji name no dictionary reads takes the readings names give its kanji (千莉 치리).
    if (AllRunes(t, IsKanji) && Flags(t).records == 0 && !GuessedNameBlocked(t) && !OldFormWord(t)) {
        if (std::string kr = UnlistedName(t); IsHangulText(kr)) {
            // The name layer's own reading comes first (龍鳳 류호, 日村 히무라, 日代 히시로).
            if (std::string own = NonPlaceLayerReading(t); IsHangulText(own)) return own;
            return kr;
        }
    }
    return part ? std::string(internal::NamePart(t)->ko) : std::string();
}

// The reading the name layer gives t (龍鳳 류호, 隼鷹 준요: a ship read on its Chinese readings; 日代
// 히시로, a place a surname is named after), which a reading guessed from given names would replace; not
// a place reading that ends in the Korean word of a kind of place (岸村 기시촌). "" for none.
std::string Registry::NonPlaceLayerReading(std::string_view t) {
    if (snap_ == nullptr) return "";
    for (const dict::Record& r : snap_->NameRecords(t)) {
        if (r.codes == nullptr || !IsHangulText(r.target)) continue;
        if (r.codes->sem.HasPrefix("QCT")) {
            const text::Rune last = RuneBefore(r.target, r.target.size());
            if (InRunes(last.cp, "촌시군역강산섬읍면동리구현도정사궁성교")) continue;
        }
        return std::string(r.target);
    }
    return "";
}

// Whether a guessed reading of t may fall back to the readings names start with (spec LEX-4952): t is
// shown to be a name by an honorific or a person frame, and is no surname and given name of the name
// layer written together (堤司: 堤 and 司).
bool Registry::GuessFallback(std::string_view t) {
    if (honGuess_.count(std::string(t)) == 0 || RuneCount(t) != 2) return false;
    const text::Rune a = text::DecodeRune(t);
    const DictFlags fa = Flags(t.substr(0, a.size)), fb = Flags(t.substr(a.size));
    return !(fa.layerSurname && (fb.layerGiven || fb.person));
}

// Whether t holds an old form of a kanji whose modern spelling the dictionaries or the name layer know (萬平: 万平), which
// is read as that spelling rather than guessed (瀧昌 has none: 타키마사), unless the name layer reads t
// (飛龍 히류).
bool Registry::OldFormWord(std::string_view t) {
    std::string modern(t);
    for (const std::string_view pair : dict::ClassMembers(HDTRANS_CLASS("spelling.old-form"))) {
        const std::size_t eq = pair.find('=');
        if (eq == std::string_view::npos || eq == 0) continue;
        for (std::size_t at = modern.find(pair.substr(0, eq)); at != std::string::npos; at = modern.find(pair.substr(0, eq), at)) {
            modern.replace(at, eq, pair.substr(eq + 1));
        }
    }
    const DictFlags f = Flags(modern);
    return modern != t && (f.records > 0 || IsHangulText(NonPlaceLayerReading(modern))) && !IsHangulText(NonPlaceLayerReading(t));
}

bool Registry::GuessedNameBlocked(std::string_view t) {
    // The document writes the run twice or more, or once before an honorific: a run said once may
    // be a word read on its kanji's readings, which no guess from given names catches.
    const auto seen = runs_.find(std::string(t));
    // Before an honorific once is enough (宿海君, 日々間氏).
    const bool honoured = honGuess_.count(std::string(t)) != 0;
    if (!honoured && (seen == runs_.end() || seen->second < 2)) return true;
    // A shop (氷屋さん) is no name.
    if (t.ends_with("屋")) return true;
    // The last kanji and 様 make a word, which the 様 seen after the run belongs to (皆一様に: 一様).
    const text::Rune last = RuneBefore(t, t.size());
    return Flags(std::string(t.substr(t.size() - last.size)) + "様").records > 0;
}

std::string Registry::BasePersonReading(std::string_view t) const {
    if (snap_ == nullptr) return "";
    for (const dict::Candidate& rec : snap_->RetrieveRecords(t, dict::LookupMode::General)) {
        if (rec.codes != nullptr && rec.source == t && rec.codes->sem.HasPrefix("QPN") && IsHangulText(rec.target)) {
            return std::string(rec.target);
        }
    }
    return "";
}

std::string Registry::PersonReading(std::string_view t) {
    if (AllRunes(t, IsKatakana)) return RenderPart(t, true);
    if (std::string kr = BasePersonReading(t); !kr.empty()) return kr;
    return Flags(t).layerName;
}

std::string Registry::PersonName(std::string_view t) {
    if (snap_ == nullptr || !AllRunes(t, IsKatakana)) return "";
    const std::string kr = snap_->PersonName(t);
    return IsHangulText(kr) ? kr : "";
}

std::string Registry::ChainPart(std::string_view x) {
    const auto& names = Accepted();
    for (const std::string& t : chainNames_) {
        const Name& n = names.at(t);
        const auto at = std::find(n.parts.begin(), n.parts.end(), x);
        if (at == n.parts.end()) continue;
        const std::string layer = Flags(t).layerName;
        std::vector<std::string> words;
        for (std::size_t i = 0; i <= layer.size();) {
            const std::size_t sp = std::min(layer.find(' ', i), layer.size());
            if (sp > i) words.push_back(layer.substr(i, sp - i));
            i = sp + 1;
        }
        if (words.size() == n.parts.size()) return words[static_cast<std::size_t>(at - n.parts.begin())];
    }
    return "";
}

std::string Registry::PrefixForm(std::string_view x) {
    if (!AllRunes(x, IsKatakana)) return "";
    for (const std::string& t : Names()) {
        // A numbered name reads its head the way the head reads (RenderPart).
        if (!t.starts_with(x) || t.size() == x.size() || !AllRunes(t, IsKatakana) || numbered_.count(t) > 0) continue;
        const std::string_view y = std::string_view(t).substr(x.size());
        // A name with a person row keeps it beside a compound of it no dictionary has (アガット beside アガットフォン).
        if (Flags(t).records == 0 && Flags(t).layerName.empty() && !Flags(x).layerName.empty()) continue;
        // x drawn out (マチルダー) is x, not a longer name.
        if (AllRunes(y, [](char32_t c) { return c == U'ー' || InRunes(c, "ッァィゥェォャュョヮ"); })) continue;
        const std::string h = SyllableHead(RenderPart(t), x, y);
        if (!h.empty()) return h;
    }
    return "";
}

}  // namespace hdTrans::names
