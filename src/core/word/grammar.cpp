// Grammar passes of the text path: the readings of a verb's られ, and the conjugating
// targets of passive verbs that have no static family.
#include <algorithm>
#include <charconv>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/dict/char_readings.h"
#include "core/dict/classes.h"
#include "core/output/compose.h"
#include "core/output/korean.h"
#include "core/output/families.h"
#include "core/output/inflect.h"
#include "core/output/particle.h"
#include "core/text/hangul.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/tokenizer/classify.h"
#include "core/word/flush.h"
#include "core/word/strings.h"
#include "core/word/terminal.h"
#include "core/word/util.h"

namespace hdTrans::word {
namespace {

// Passive verbs written with a Korean passive rather than 지다, by the surface of the item.
// A class after the colon is the conjugation class of the Korean lemma.
struct PassiveLemma {
    std::string_view surface;
    std::string_view lemma;
};

constexpr PassiveLemma kPassiveLemmas[] = {
    {"恐れ", "두려움을 사다"}, {"褒め", "칭찬받다"}, {"助け", "도움을 받다"}, {"責め", "비난받다"}, {"認め", "인정받다"},
    {"求め", "요구되다"}, {"見つめ", "응시당하다"}, {"遠ざけ", "경원시되다"}, {"食べ", "먹히다"}, {"忘れ", "잊히다"},
    {"捕まえ", "붙잡히다"}, {"閉じ込め", "갇히다"}, {"見捨て", "버림받다"}, {"抱きしめ", "안기다"}, {"迎え", "환영받다"},
    {"苛め", "괴롭힘을 당하다"}, {"虐げ", "학대받다"}, {"慰め", "위로받다"}, {"称え", "칭송받다"}, {"讃え", "칭송받다"},
    {"崇め", "숭배받다"}, {"咎め", "문책당하다"}, {"舐め", "얕보이다:규칙"}, {"見下げ", "멸시당하다"}, {"教え", "가르침을 받다"},
    {"授け", "받다"}, {"告げ", "듣다:ㄷ"}, {"止め", "저지당하다"}, {"見せ", "보여지다"},
    {"押し付け", "떠맡겨지다"}, {"責め立て", "추궁당하다"}, {"追い詰め", "몰리다"}, {"攻め", "공격받다"},
    {"何を言", "무슨 말을 듣다:ㄷ"}, {"追い出", "쫓겨나다"}, {"叩き出", "쫓겨나다"}, {"脅", "협박당하다"}, {"乱入", "난입당하다"},
    {"閉め", "닫히다:규칙"}, {"開け", "열리다:규칙"}, {"連れ", "이끌리다:규칙"}, {"込め", "담기다:규칙"},
    {"括り付け", "묶이다:규칙"}, {"縛り付け", "묶이다:규칙"}, {"入れ替え", "바뀌다:규칙"}, {"取り替え", "바뀌다:규칙"},
    {"捨て", "버려지다:규칙"}, {"育て", "길러지다:규칙"}, {"命じ", "명령받다"},
};

// Korean verbs with a passive of their own (먹다 먹히다, 둘러싸다 둘러싸이다), which a
// passive item takes instead of 어지다.
struct KoreanPassive {
    std::string_view active;
    std::string_view passive;
};

constexpr KoreanPassive kKoreanPassives[] = {
    {"먹다", "먹히다"},     {"잡다", "잡히다"},     {"밟다", "밟히다"},     {"막다", "막히다"},
    {"찍다", "찍히다"},     {"뽑다", "뽑히다"},     {"박다", "박히다"},     {"둘러싸다", "둘러싸이다"},
    {"에워싸다", "에워싸이다"}, {"쌓다", "쌓이다"}, {"놓다", "놓이다"},     {"섞다", "섞이다"},
    {"꺾다", "꺾이다"},     {"덮다", "덮이다"},     {"묶다", "묶이다"},     {"쫓다", "쫓기다"},
    {"빼앗다", "빼앗기다"}, {"찢다", "찢기다"},     {"끊다", "끊기다"},     {"끌다", "끌리다"},
    {"물다", "물리다"},     {"팔다", "팔리다"},     {"밀다", "밀리다"},     {"누르다", "눌리다"},
    {"부르다", "불리다"},   {"자르다", "잘리다"},   {"흔들다", "흔들리다"}, {"잡아먹다", "잡아먹히다"},
    {"핥다", "핥이다"},
};

// The heads of a て ending that holds the existential 있 (1고 있다, 6 있다), the family of 있다 and
// the family of the honorifics in 시.
constexpr std::string_view kProgressiveHead = "1고 ";
constexpr std::string_view kResultativeHead = "6 ";
constexpr std::string_view kExistenceMarker = "&HN@";
constexpr std::string_view kHonorificMarker = "&AE@";

// The (ら)れ of the passive, potential and respectful forms, the に of an agent and its Korean,
// and the Korean of the potential.
constexpr std::string_view kRare = "られ";
constexpr std::string_view kRareRe = "れ";
constexpr std::string_view kIware = "言われ";
constexpr std::string_view kAgentNi = "に";
constexpr std::string_view kKoAgent = "에게";
constexpr std::string_view kKoCan = "수 있";
constexpr std::string_view kKoCannot = "수 없";

// Whether the 2-byte grammar codes gattr hold code.
bool GrammarCode(std::string_view gattr, std::string_view code) {
    for (std::size_t i = 0; i + 2 <= gattr.size(); i += 2) {
        if (gattr.substr(i, 2) == code) return true;
    }
    return false;
}

// Removes the two-byte grammar code from gattr.
void DropGrammarCode(std::string& gattr, std::string_view code) {
    for (std::size_t i = 0; i + 2 <= gattr.size();) {
        if (gattr.compare(i, 2, code) == 0) gattr.erase(i, 2);
        else i += 2;
    }
}

// Whether item p ends the clause a (ら)れ verb reads back through: another verb or adjective, an
// empty item or punctuation.
bool ClauseBreak(const Item* p) {
    const std::string_view s = p->group->surface;
    return p->detail->Yougo() || s.empty() || Has("、。,「」『』！？", s);
}

// The target of the passive lemma of surface; false when surface has none.
bool PassiveTarget(Flusher& f, std::string_view surface, std::string& target) {
    for (const PassiveLemma& p : kPassiveLemmas) {
        if (p.surface != surface) continue;
        const std::string_view lemma = p.lemma;
        const std::size_t colon = lemma.find(':');
        const std::string_view ko = lemma.substr(0, colon);
        const std::string_view cls = colon == std::string_view::npos ? std::string_view() : lemma.substr(colon + 1);
        output::Conjugated c = output::Conjugating(ko, '&', cls, f.families);
        if (!c.error.empty()) return false;
        target = std::move(c.target);
        return true;
    }
    return false;
}

// Whether the object of を, item o, is a part of the body or what one wears (VBp, VAc).
bool BodyObject(const Item* o) {
    if (o == nullptr) return false;
    const std::string_view attr = o->Attr(std::max(o->selected, 0));
    for (std::size_t i = 0; i + 3 <= attr.size(); i += 3) {
        const std::string_view c = attr.substr(i, 3);
        if (c == "VBp" || c == "VAc") return true;
    }
    return false;
}

// Whether stem is a compound verb of action on someone (睨み付け, 突きつけ, 投げかけ, 責め立て).
bool CompoundAction(std::string_view stem) {
    for (const std::string_view s : dict::ClassMembers(HDTRANS_CLASS("suffix.compound-action"))) {
        if (stem.ends_with(s) && stem.size() > s.size()) return true;
    }
    return false;
}

// A verb item with a record that takes an object (part code class 3 to 6).
bool Transitive(const Item* it) {
    const int count = static_cast<int>(it->group->entries.size());
    for (int slot = 0; slot < count; slot++) {
        const char c = At(it->Code(slot), 1);
        if (c >= '3' && c <= '6') return true;
    }
    return false;
}

// The passive reading of a られた, られて or られ、 with no other cue.
bool NarrativePassive(const Item* it, std::string_view rest) {
    if (!rest.starts_with("た") && !rest.starts_with("て") && !rest.starts_with(kJaComma)) return false;
    return it->detail->syntheticCausative ||
           !dict::InClass(HDTRANS_CLASS("verb.potential-rareta"), it->group->surface);
}

// Whether the clause before item it has an object を and no に (夜伽を命じられれば, not
// 証拠を上に見せられれば).
bool ObjectWithoutRecipient(const Item* it) {
    bool object = false;
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s == "に" || s == "には") return false;
        if (s == "を") object = true;
        if (ClauseBreak(p)) break;
    }
    return object;
}

// Whether the clause before item it has a に or には (彼に罵声を浴びせられる).
bool RecipientInClause(const Item* it) {
    for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        if (p->group->surface == "に" || p->group->surface == "には") return true;
    }
    return false;
}

// Whether the verb of item it, whose stem without (ら)れ is stem, is one of an act done to someone
// (verb.passive-after-object, verb.passive-any-object), the last verb of a phrase included (白い目を向け,
// と比べ).
// The verb that ends a phrase stem: the part after its last を or its first と (目を向け 向け, と比べ 比べ).
std::string_view PhraseVerb(std::string_view stem) {
    if (const std::size_t o = stem.rfind("を"); o != std::string_view::npos) return stem.substr(o + std::string_view("を").size());
    if (stem.starts_with("と")) return stem.substr(std::string_view("と").size());
    return stem;
}

bool DoneToSomeone(const Item* it, std::string_view stem) {
    const std::string_view verb = PhraseVerb(stem.empty() ? std::string_view(it->group->surface) : stem);
    return dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), verb) ||
           dict::InClass(HDTRANS_CLASS("verb.passive-any-object"), verb);
}

// Whether item p ends the clause before a verb that the words describing its nouns do not end (白い目を):
// another verb or punctuation.
bool VerbClauseBreak(const Item* p) {
    const std::string_view s = p->group->surface;
    return s.empty() || Has("、。,「」『』！？", s) ||
           (p->detail->Yougo() && At(p->Code(std::max(p->selected, 0)), 0) == '4');
}

// Whether a word of frequency (adverb.habitual) stands before item it in its clause.
bool FrequencyBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr && !VerbClauseBreak(p); p = p->prev) {
        if (dict::InClass(HDTRANS_CLASS("adverb.habitual"), p->group->surface)) return true;
    }
    return false;
}

// The passive reading of the られ of verb item it; rest is the text after られ:
//   - a conditional of a verb of verb.passive-after-object is passive after its object without a
//     recipient に;
//   - an act done to someone under a word of frequency (adverb.habitual) in a plain or polite non-past
//     is passive;
//   - a negative, conditional or volitional form and the polite non-past are potential;
//   - a verb of verb.suffered-act with no に in its clause is passive;
//   - a verb that takes no object is potential, unless it is listed or a compound action;
//   - ている, ていた, てる, ており are passive;
//   - going back through the clause, the nearest を (potential unless listed, or a narrative
//     form of a verb of verb.passive-after-object, after the body or before a noun it describes)
//     or an agent
//     に, から, によって, により after a thing-free word decides;
//   - listed verbs and narrative forms are passive;
//   - a subject は or が that is a thing makes the reading passive, unless the verb is the
//     plain non-past form;
//   - otherwise potential.
bool PassiveReading(const Worker& w, const Item* it, std::string_view rest) {
    // Being looked down on (verb.belittle-passive) with no object in its clause is the passive in the negative and
    // the condition as well (なめられないように 얕보이지 않도록, ナメられたら 얕보이면); with an object it is
    // licking, whose potential stays (飴をなめられない), and so does the potential of the plain form
    // (紙なんか舐められるか; spec GRM-4252).
    if (dict::InClass(HDTRANS_CLASS("verb.belittle-passive"), PhraseVerb(it->group->surface)) &&
        (dict::StartsWithMember(HDTRANS_CLASS("ending.rare-negative"), rest) > 0 ||
         dict::StartsWithMember(HDTRANS_CLASS("ending.voice-condition"), rest) > 0)) {
        bool object = false;
        for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p) && !object; p = p->prev) object = p->group->surface == "を";
        return !object;
    }
    if ((rest.starts_with("れば") || rest.starts_with("たら")) &&
        dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), it->group->surface)) {
        return ObjectWithoutRecipient(it);
    }
    // What keeps being done to one, an act done to someone under a word of frequency in a plain or polite
    // non-past (毎日罵声を浴びせられる, いつも比べられます), is the passive.
    if (DoneToSomeone(it, {}) && FrequencyBefore(it) &&
        (dict::StartsWithMember(HDTRANS_CLASS("ending.rare-potential"), rest) == 0 || rest.starts_with("ます"))) {
        return true;
    }
    // The な of ながら is no negative (喝采を浴びせられながら).
    if (dict::StartsWithMember(HDTRANS_CLASS("ending.rare-potential"), rest) > 0 && !rest.starts_with("ながら")) return false;
    // An act aimed at someone that one seldom speaks of being able to do (verb.suffered-act) with no recipient
    // に in its clause is done to one (罵声を浴びせられる 욕설을 듣는다; not 彼に罵声を浴びせられる者; spec LEX-5838).
    if (dict::InClass(HDTRANS_CLASS("verb.suffered-act"), PhraseVerb(it->group->surface)) && !RecipientInClause(it)) return true;
    const bool listed = dict::InClass(HDTRANS_CLASS("verb.passive-any-object"), PhraseVerb(it->group->surface)) ||
                        CompoundAction(it->group->surface);
    // A verb of an act done to someone takes an object, whatever the code of its chosen reading (なめられた).
    if (!listed && !Transitive(it) && !DoneToSomeone(it, {}) && !it->detail->syntheticCausative) return false;
    // ていい is て and いい, a leave or a gladness (食べられていい 먹을 수 있어서 좋다), no ている.
    if (dict::StartsWithMember(HDTRANS_CLASS("ending.rare-passive"), rest) > 0 &&
        dict::StartsWithMember(HDTRANS_CLASS("ending.rare-te-leave"), rest) == 0) {
        return true;
    }
    // Going along with what is done (連れられるまま) is the passive of an act done to someone only
    // (食べられるままに 먹을 수 있는 대로).
    if (dict::StartsWithMember(HDTRANS_CLASS("ending.done-to-passive"), rest) > 0 &&
        (DoneToSomeone(it, {}) || dict::InClass(HDTRANS_CLASS("verb.led-passive"), PhraseVerb(it->group->surface)))) {
        return true;
    }
    const Item* subject = nullptr;
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s == "を" && !listed &&
            (!NarrativePassive(it, rest) ||
             !(dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), it->group->surface) || BodyObject(p->prev) ||
               DescribedNoun(w, it)))) {
            return false;
        } else if (s == "に" || s == "から" || s == "によって" || s == "により") {
            const Item* a = p->prev;
            if (a != nullptr && !Thing(a->Attr(std::max(a->selected, 0)))) return true;
        } else if ((s == "は" || s == "が") && p->prev != nullptr && subject == nullptr) {
            subject = p->prev;
        } else if (ClauseBreak(p)) {
            break;
        }
    }
    if (listed || NarrativePassive(it, rest)) return true;
    return subject != nullptr && Thing(subject->Attr(std::max(subject->selected, 0))) && !rest.starts_with("る");
}

// The Korean passive of the Korean of a passive verb: a verb of kKoreanPassives, or a
// noun with 하다 as the noun with 되다, 받다 or 당하다; "" for others (a psych verb in 어하다).
std::string KoreanPassiveLemma(std::string_view lemma) {
    for (const KoreanPassive& k : kKoreanPassives) {
        if (lemma == k.active || (lemma.ends_with(k.active) && lemma[lemma.size() - k.active.size() - 1] == ' ')) {
            return std::string(lemma.substr(0, lemma.size() - k.active.size())) + std::string(k.passive);
        }
    }
    constexpr std::string_view kHada = "하다";
    if (!lemma.ends_with(kHada) || lemma.size() < kHada.size() + 6) return {};
    const std::string_view stem = lemma.substr(0, lemma.size() - kHada.size());
    const std::size_t space = stem.rfind(' ');
    const std::string_view noun = space == std::string_view::npos ? stem : stem.substr(space + 1);
    const char32_t last = DecodeLastRune(noun).cp;
    if (last < 0xAC00 || last > 0xD7A3 || noun.size() < 6) return {};
    // 좋아하다, 미워하다: a feeling in 어하다, whose passive is another word (미움받다).
    if (last == U'아' || last == U'어' || last == U'워' || last == U'여' || last == U'와') return {};
    if (dict::InClass(HDTRANS_CLASS("ko-noun.passive-eojida"), noun)) return {};
    const std::string_view by = dict::InClass(HDTRANS_CLASS("ko-noun.passive-batda"), noun)      ? "받다"
                                : dict::InClass(HDTRANS_CLASS("ko-noun.passive-danghada"), noun) ? "당하다"
                                                                                   : "되다";
    return std::string(stem) + std::string(by);
}

// Whether verb item it ends in its attributive form (る, た) before a noun in its token that
// names no clause (と言われた下女, not と言われるのが or と言われたこと); an auxiliary いる after
// its て form ends it instead (と言われている騎士団長).
bool ModifiesNoun(const Item* it) {
    if (const Item* aux = it->After(); aux != nullptr && aux->tokenIndex == it->tokenIndex && aux->detail->Yougo() &&
                                    (aux->group->surface == "い" || aux->group->surface == "お")) {
        it = aux;
    }
    const Item* n = it->After();
    const std::string_view own = it->text.substr(static_cast<std::size_t>(it->start), static_cast<std::size_t>(it->length));
    return n != nullptr && n->tokenIndex == it->tokenIndex && (own.ends_with("る") || own.ends_with("た")) &&
           At(n->Code(std::max(n->selected, 0)), 0) == '1' &&
           dict::StartsWithMember(HDTRANS_CLASS("noun.clause"), n->group->surface) == 0;
}

// Whether noun item n names someone the speaker honours.
bool HonouredPerson(const Item* n) {
    if (n == nullptr || n->detail->Yougo() || n->group->entries.empty()) return false;
    return dict::EndsWithMember(HDTRANS_CLASS("honorific.honoured-person"), n->group->surface) > 0;
}

// The Korean of the quote passive of item it (天才と言われた) that is not before a noun it
// describes, by the subject and the form:
//   - after a condition or a concession (と言われれば, と言われても) the impersonal 하다;
//   - with a subject は, が or も before a quoted noun (王子は天才と言われていた), the subject
//     is called (불리다), or told (라는 말을 듣다) when it is a person and the form is neither a
//     ている form nor the continuative before a comma (彼は天才と言われた);
//   - another quote with an honoured subject in the sentence is the respectful 言われる, which
//     the active reads (382さんは10体くらいと言われていました);
//   - with a person in に or から before a quote that holds no predicate (彼女にバカと言われていた),
//     told (라는 말을 듣다) in every form but before a comma;
//   - with no such subject: said by people (라고들 하다) in the ている forms, the impersonal
//     하다 before a comma, told otherwise (バカと言われたことがある 바보라는 말을 들은 적이 있다).
// head is the Korean before 라고 ((이)), rest the text after the item (われていた); "" keeps the
// active reading.
std::string QuotePassive(const Item* it, std::string_view head, std::string_view rest) {
    const std::string h(head);
    if (rest.starts_with("われ")) rest.remove_prefix(std::string_view("われ").size());
    for (const std::string_view c : {"れば", "たら", "ても", "ては", "ちゃ"}) {
        if (rest.starts_with(c) && !rest.starts_with("てはい") && !rest.starts_with("てはお")) return h + "라고 &AV@";
    }
    bool stative = false;
    for (const std::string_view p : {"てい", "てる", "てお", "てた", "ては"}) stative = stative || rest.starts_with(p);
    const bool comma = rest.starts_with(kJaComma) || rest.starts_with(",");
    const Item* quote = it->prev;
    if (quote == nullptr) return h + (stative ? "라고들 &AV@" : "라는 말을 &J6@");
    const Entry* label = quote->detail->Yougo() ? nullptr : quote->group->At(std::max(quote->selected, 0));
    if (const Item* p = quote->prev; label != nullptr && label->cls == 'N' && At(label->code, 0) == '1' &&
                                     p != nullptr && p->prev != nullptr && !p->prev->detail->Yougo() &&
                                     (p->group->surface == "は" || p->group->surface == "が" || p->group->surface == "も")) {
        const bool person = Person(p->prev->Attr(std::max(p->prev->selected, 0)));
        return h + (person && !stative && !comma ? "라는 말을 &J6@" : "라고 불&AA@");
    }
    bool agent = false;
    bool predicate = false;
    for (const Item* p = quote; p != nullptr && !Has("。！？!?「」『』", p->group->surface); p = p->prev) {
        const std::string_view s = p->group->surface;
        if ((s == "は" || s == "が" || s == "も") && p->prev != nullptr &&
            (HonouredPerson(p->prev) || p->prev->group->surface == "さん")) {
            return {};
        }
        if (!p->detail->Yougo() && !p->group->entries.empty()) {
            const Entry* e = p->group->At(std::max(p->selected, 0));
            predicate = predicate || (e != nullptr && (e->cls == 'M' || e->cls == 'H'));
        }
        if (!predicate && !agent && (s == "に" || s == "から") && p->prev != nullptr && !p->prev->detail->Yougo() &&
            Person(p->prev->Attr(std::max(p->prev->selected, 0)))) {
            agent = true;
        }
    }
    if (agent && !comma) return h + "라는 말을 &J6@";
    return h + (stative ? "라고들 &AV@" : comma ? "라고 &AV@" : "라는 말을 &J6@");
}

// The object of 듣다 for the Korean head of an object word in 言 before its 하다: the object
// with its particle (비꼬는 말을), without the 말 of 말하다 after it (의견을 말 의견을), or a
// bare noun of 하다 with 을/를 (불평 불평을).
std::string HeardObject(std::string_view head) {
    if (head.empty() || head.ends_with(" ")) return std::string(head);
    for (const std::string_view p : {"을 말", "를 말"}) {
        if (head.ends_with(p)) return std::string(head.substr(0, head.size() - std::string_view("말").size()));
    }
    const int final = text::Final(DecodeLastRune(head).cp);
    if (final < 0) return std::string(head);
    return std::string(head) + (final == text::kFinalNone ? "를 " : "을 ");
}

// Whether SayPassive writes the passive of item it: a word in 言 whose every candidate holds a
// quote (라고) or, after an object, ends in 하다.
bool SayPassiveApplies(const Item* it) {
    const std::string_view s = it->group->surface;
    if (!s.ends_with("言") || s == "言") return false;
    const bool object = s.ends_with("を言");
    const int count = static_cast<int>(it->group->entries.size());
    for (int slot = 0; slot < count; slot++) {
        const std::string_view t = it->EntryText(slot);
        if (!Has(t, "라고") && !(object && t.ends_with("&AV@"))) return false;
    }
    return true;
}

// The passive of a word in 言 (言う with what is said before it) has no 지다 passive in
// Korean: after a quote it is 불리다 before a noun it describes (無口と言われた下女 과묵이라고
// 불린 하녀) and otherwise QuotePassive; after an object 하다 becomes 듣다 (嫌味を言われる
// 비꼬는 말을 듣다). Other words in 言 keep their passive.
void SayPassive(Item* it) {
    if (!SayPassiveApplies(it)) return;
    const std::string_view s = it->group->surface;
    const std::string_view rest = From(it->text, it->start + static_cast<long>(s.size()));
    const int count = static_cast<int>(it->group->entries.size());
    std::vector<std::string> targets;
    for (int slot = 0; slot < count; slot++) {
        const std::string_view t = it->EntryText(slot);
        if (const std::size_t q = t.find("라고"); q != std::string_view::npos) {
            std::string target = ModifiesNoun(it) ? std::string(t.substr(0, q)) + "라고 불&AA@"
                                                  : QuotePassive(it, t.substr(0, q), rest);
            targets.push_back(target.empty() ? std::string(t) : std::move(target));
        } else {
            targets.push_back(HeardObject(t.substr(0, t.size() - std::string_view("&AV@").size())) + "&J6@");
        }
    }
    it->detail->record = 0;
    it->lexical = true;
    for (int slot = 0; slot < count; slot++) it->AssignEntrySurface(slot, targets[static_cast<std::size_t>(slot)]);
}

// Verbs of kPassiveLemmas whose lemma reads an attitude to a person (舐められる 얕보이다), with or
// without an agent; with an object of を, an animal before に or a body part in the clause the
// passive is the act done to the body (鈴口を舐められて, 犬に舐められた), which the verb's own
// reading gives (spec LEX-8121).
constexpr std::string_view kAttitudePassives[] = {"舐め"};

// Whether a を stands before item it in its clause.
bool ObjectBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s == "を") return true;
        if (ClauseBreak(p)) return false;
    }
    return false;
}

// Whether an object を stands before the item in its clause with no pause between (not 全滅するところを…
// 助けられた, where the を before the ellipsis is the moment, not what was done).
bool ActedObjectBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        if (p->AfterPause(false) && p->prev != nullptr && p->prev->group->surface == "を") return false;
        if (p->group->surface == "を") return true;
        if (ClauseBreak(p)) return false;
    }
    return false;
}

// Whether the passive verb item it of kAttitudePassives reads the attitude: no を object, no animal
// before に and no body part (VBp) before it in its clause.
bool AttitudePassive(const Item* it) {
    if (ObjectBefore(it)) return false;
    for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        if (p->detail->Yougo()) continue;
        const std::string_view attr = p->Attr(std::max(p->selected, 0));
        const bool agent = p->next != nullptr && p->next->group->surface == kAgentNi;
        for (std::size_t i = 0; i + 3 <= attr.size(); i += 3) {
            const std::string_view c = attr.substr(i, 3);
            if (c == "VBp" || (agent && Has("VAm QAA QAB QAD", c))) return false;
        }
    }
    return true;
}

// Writes a passive verb item of kPassiveLemmas as its Korean passive in the active voice.
void WriteLexicalPassive(Flusher& f, Item* it) {
    std::string lexical;
    if (InSet(kAttitudePassives, it->group->surface) && !AttitudePassive(it)) return;
    if (!PassiveTarget(f, it->group->surface, lexical)) {
        SayPassive(it);
        return;
    }
    it->detail->record = 0;
    it->lexical = true;
    const int count = static_cast<int>(it->group->entries.size());
    for (int slot = 0; slot < count; slot++) it->AssignEntrySurface(slot, lexical);
}

// Whether the text after ではな is a contrast that goes on (大した傷ではないが), which keeps the
// topic particle.
bool Contrast(std::string_view rest) {
    constexpr std::string_view kForms[] = {"い", "かった"};
    for (const std::string_view form : kForms) {
        if (!rest.starts_with(form)) continue;
        std::string_view after = rest.substr(form.size());
        if (after.starts_with(kJaComma)) after.remove_prefix(kJaComma.size());
        if (dict::StartsWithMember(HDTRANS_CLASS("particle.contrast"), after) > 0) return true;
    }
    return false;
}

}  // namespace

bool DescribedNoun(const Worker& w, const Item* it) {
    const Item* n = it->After();
    return n != nullptr && n->tokenIndex == it->tokenIndex && At(n->Code(std::max(n->selected, 0)), 0) == '1' &&
           !UtteranceEnd(w, n) && !RuneIn(text::DecodeRune(From(n->text, n->start + n->length)).cp, "、。！？!?…‥」』）)") &&
           dict::StartsWithMember(HDTRANS_CLASS("noun.clause"), n->group->surface) == 0;
}

// Dictionary attributes of a thing: some, none of them a person, an animal or a god.
std::string ItemLemma(Flusher& f, const Item* it, int slot) {
    return output::Lemma(it->EntryText(slot), f.families);
}

bool Thing(std::string_view attr) {
    if (attr.empty()) return false;
    constexpr std::string_view kPersons = "VHn VQw VQm VGn VAm QPN QNP";
    for (std::size_t i = 0; i + 3 <= attr.size(); i += 3) {
        const std::string_view c = attr.substr(i, 3);
        if (Has(kPersons, c) || (c >= "QAA" && c <= "QAH")) return false;
    }
    return true;
}

bool Person(std::string_view attr) { return !attr.empty() && !Thing(attr); }

namespace {

// Whether the sem codes attr name a person or an animal that Korean marks with 에게: not an insect
// or a microbe (모기에 물리다), nor what is only supernatural (VGn: 魔法, 天国).
bool Animate(std::string_view attr) {
    constexpr std::string_view kAnimate = "VHn VQw VQm VAm QPN QNP QAA QAB QAD";
    bool animate = false;
    for (std::size_t i = 0; i + 3 <= attr.size(); i += 3) {
        const std::string_view c = attr.substr(i, 3);
        if (c == "QAE" || c == "QAH") return false;
        animate = animate || Has(kAnimate, c);
    }
    return animate;
}

}  // namespace

bool ContrastFollows(const Item* it) {
    return Contrast(From(it->text, it->start + static_cast<long>(it->group->surface.size())));
}

bool KatakanaSurface(std::string_view s) {
    for (std::string_view t = s; !t.empty();) {
        const text::Rune r = text::DecodeRune(t);
        if (!((r.cp >= U'ァ' && r.cp <= U'ヶ') || r.cp == U'ー')) return false;
        t.remove_prefix(r.size == 0 ? 1 : r.size);
    }
    return !s.empty();
}

bool PauseOrEnd(const Item* it) {
    const std::string_view s = it->group->surface;
    return InSet(kCommaItems, s) || InSet(kSentenceEndItems, s) || InSet(kClosingQuoteItems, s) || s == "。";
}

bool NumberSurface(std::string_view s) {
    if (s.empty()) return false;
    for (std::string_view rest = s; !rest.empty(); rest.remove_prefix(text::DecodeRune(rest).size)) {
        const char32_t r = text::DecodeRune(rest).cp;
        const bool digit = (r >= U'0' && r <= U'9') || (r >= U'０' && r <= U'９');
        if (!digit && !RuneIn(r, "〇一二三四五六七八九十百千万億")) return false;
    }
    return true;
}

std::string_view TextBefore(const Worker& w, const Item* it, int& token) {
    std::string_view before = it->text.substr(0, static_cast<std::size_t>(std::max(it->start, 0)));
    for (token = it->tokenIndex;;) {
        before = TrimSpace(before);
        if (!before.empty() || token == 0) return before;
        before = w.Tok(--token).text;
    }
}

namespace {

// TextBefore without the stutter of the item (や、 of や、やばい, な、な、 of な、な、なんて), and
// without marks of mark.restart before it where restart is set (……な、なんて).
std::string_view TextBeforeStutter(const Worker& w, const Item* it, bool restart = false) {
    int token = 0;
    std::string_view before = TextBefore(w, it, token);
    const auto cut = [&](std::string_view& s) {
        bool any = CutStutter(s);
        if (!restart) return any;
        while (const std::size_t n = dict::EndsWithMember(HDTRANS_CLASS("mark.restart"), s)) {
            s.remove_suffix(n);
            any = true;
        }
        return any;
    };
    while (cut(before)) {
        before = TrimSpace(before);
        while (before.empty() && token > 0) before = TrimSpace(w.Tok(--token).text);
    }
    return before;
}

}  // namespace

bool StartsLine(const Worker& w, const Item* it) { return TextBeforeStutter(w, it, true).empty(); }

bool OpensLine(const Worker& w, const Item* it) {
    const std::string_view before = TextBeforeStutter(w, it);
    return before.empty() || RuneIn(DecodeLastRune(before).cp, "。．.！？!?");
}

bool AfterRestart(const Worker& w, const Item* it) {
    int token = 0;
    std::string_view before = TextBefore(w, it, token);
    bool mark = false;
    while (const std::size_t n = dict::EndsWithMember(HDTRANS_CLASS("mark.restart"), before)) {
        before.remove_suffix(n);
        mark = true;
    }
    if (!mark) return false;
    if (!TrimSpace(before).empty()) return true;
    while (token > 0) {
        if (!TrimSpace(w.Tok(--token).text).empty()) return true;
    }
    return false;
}

bool AfterLeaveTaking(const Worker& w, const Item* it) {
    const auto cues = dict::ClassMembers(HDTRANS_CLASS("word.leave-taking"));
    const auto has = [&](std::string_view s) {
        return std::ranges::any_of(cues, [&](std::string_view m) { return s.find(m) != std::string_view::npos; });
    };
    if (has(it->text.substr(0, static_cast<std::size_t>(std::max(it->start, 0))))) return true;
    for (int token = it->tokenIndex - 1; token >= 0; token--) {
        if (has(w.Tok(token).text)) return true;
    }
    return false;
}

bool AfterWonder(const Worker& w, const Item* it) {
    std::string before;
    for (int token = 0; token < it->tokenIndex; token++) before += w.Tok(token).text;
    before += it->text.substr(0, static_cast<std::size_t>(std::max(it->start, 0)));
    std::string_view s = before;
    for (const std::string_view open : {" ", "　", "「", "『"}) {
        while (s.starts_with(open)) s.remove_prefix(open.size());
    }
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("word.wonder"))) {
        if (!s.starts_with(m)) continue;
        std::string_view rest = s.substr(m.size());
        bool paused = false;
        for (const std::string_view mark : {"、", "…", "！", "!", "ー", "〜", "　", " "}) {
            while (rest.starts_with(mark)) {
                rest.remove_prefix(mark.size());
                paused = true;
            }
        }
        if (!paused) continue;
        bool ends = false;
        for (const std::string_view stop : {"。", "！", "？", "!", "?", "."}) ends = ends || rest.find(stop) != std::string_view::npos;
        if (!ends) return true;
    }
    return false;
}

bool AfterCallReply(const Worker& w, const Item* it, bool puzzled) {
    std::string before(w.settings.lineBefore);
    for (int token = 0; token < it->tokenIndex; token++) before += w.Tok(token).text;
    before += it->text.substr(0, static_cast<std::size_t>(std::max(it->start, 0)));
    std::string_view s = before;
    // The stutter marks (pipeline/restore.h kStutterMark, kStutterRest) stand where a stutter was cut
    // (はい……な、なんでしょう).
    static constexpr std::string_view kMarks[] = {"、", "，", ",", "…", "‥", "―", "？", "?", "！", "!", "　", " ", "\uE000", "\uE004"};
    bool marked = false;
    bool asked = false;
    for (bool more = true; more;) {
        more = false;
        for (const std::string_view mark : kMarks) {
            if (!s.ends_with(mark)) continue;
            s.remove_suffix(mark.size());
            asked = asked || mark == "？" || mark == "?";
            marked = more = true;
        }
    }
    if (!marked || (puzzled && !asked)) return false;
    // A stretched or clipped answer word (はいっ, んー, えぇ～).
    static constexpr std::string_view kStretch[] = {"ー", "～", "〜", "~", "っ", "ッ"};
    for (bool more = true; more;) {
        more = false;
        for (const std::string_view mark : kStretch) {
            if (!s.ends_with(mark)) continue;
            s.remove_suffix(mark.size());
            more = true;
        }
    }
    static constexpr std::string_view kOpens[] = {"「", "『", "（", "(", "、", "，", "。", ".", "．", "？", "?", "！", "!", "…", "　", " "};
    const auto members = puzzled ? dict::ClassMembers(HDTRANS_CLASS("word.puzzled")) : dict::ClassMembers(HDTRANS_CLASS("word.call-reply"));
    for (const std::string_view m : members) {
        if (!s.ends_with(m)) continue;
        const std::string_view rest = s.substr(0, s.size() - m.size());
        if (rest.empty() || std::ranges::any_of(kOpens, [&](std::string_view o) { return rest.ends_with(o); })) return true;
    }
    return false;
}

namespace {

// The end of the line's text up to the word where a question mark ends it, without its closing marks; else empty. Only
// the last kReach bytes of the line and of its tokens are read: what the word costs does not grow with the line.
std::string QuestionBefore(const Worker& w, const Item* it) {
    static constexpr std::size_t kReach = 96;
    const auto tail = [](std::string_view s) { return s.substr(s.size() - std::min(s.size(), kReach)); };
    std::string before(tail(it->text.substr(0, static_cast<std::size_t>(std::max(it->start, 0)))));
    for (int token = it->tokenIndex - 1; token >= 0 && before.size() < kReach; token--) before.insert(0, tail(w.Tok(token).text));
    if (before.size() < kReach) before.insert(0, tail(w.settings.lineBefore));
    bool asked = false;
    while (!before.empty()) {
        const text::Rune mark = DecodeLastRune(before);
        if (!RuneIn(mark.cp, "？?！!…‥ 　")) break;
        asked = asked || RuneIn(mark.cp, "？?");
        before.resize(before.size() - mark.size);
    }
    return asked ? before : std::string();
}

}  // namespace

bool AnswersAct(const Worker& w, const Item* it) {
    const std::string question = QuestionBefore(w, it);
    std::string_view s = question;
    if (!s.ends_with("の")) return false;
    s.remove_suffix(std::string_view("の").size());
    const std::string_view verb = it->group->surface;
    const std::size_t at = s.rfind(verb);
    if (at == std::string_view::npos) return false;
    // What stands between the verb and の is its dictionary ending or a ている: む, する, んでる, っている.
    s = s.substr(at + verb.size());
    const std::size_t kana = text::RuneCount(s);
    if (kana <= 2 && s.ends_with("する")) return true;
    if (kana == 1) return RuneIn(DecodeLastRune(s).cp, "うくぐすつぬぶむる");
    return kana <= 4 && (s.ends_with("てる") || s.ends_with("でる") || s.ends_with("ている") || s.ends_with("でいる"));
}

bool AfterHowQuestion(const Worker& w, const Item* it) {
    const std::string question = QuestionBefore(w, it);
    const std::size_t how = dict::EndsWithMember(HDTRANS_CLASS("question.how-is-it"), question);
    return how > 0 && TrimSpace(std::string_view(question).substr(0, question.size() - how)).ends_with("は");
}

bool SelectLemma(Flusher& f, Item* it, std::string_view lemma) {
    const int count = static_cast<int>(it->group->entries.size());
    for (int slot = 0; slot < count; slot++) {
        if (output::Lemma(it->EntryText(slot), f.families) == lemma) {
            it->SelectCandidate(slot, {Provenance::Rewrite});
            return true;
        }
    }
    return false;
}


namespace {

// Whether item p is ご自身, 御自身 or ご自分 with で, which names who does the act (先生ご自身で).
bool SelfBy(const Item* p) {
    for (const std::string_view self : {"ご自身", "御自身", "ご自分"}) {
        const std::string_view s = p->group->surface;
        if (!s.starts_with(self)) continue;
        const std::string_view rest = s.substr(self.size());
        if (rest == "で") return true;
        if (rest.empty() && p->next != nullptr && p->next->group != nullptr && p->next->group->surface == "で") return true;
    }
    return false;
}

// Whether verb item it describes the noun right after it that names a person the speaker honours
// (結婚式を挙げられるお客様, 数々の物語を生み出された方々, 来日された先生): that person does the act,
// which no subject or agent before it has to name (spec GRM-3871). The verb needs an object in its
// clause (ActedObjectBefore): without one the person is what the act is done to (追い込まれた会長, 呼ばれる王女), as with
// an object of a verb of taking away (verb.receiver-passive: 名前を秘された姫様). The noun follows with
// no space between (召されたか 父上 is a call), is a person (not 模様, 神殿, 神さま, a 様 alone), no 俺様
// or 貴様, and 方 is the person but not ほう before が and a judgment (見られる方がいい).
bool DescribesHonoured(const Item* it) {
    if (!ActedObjectBefore(it) || dict::StartsWithMember(HDTRANS_CLASS("verb.receiver-passive"), it->group->surface) > 0) return false;
    const Item* n = it->next;
    if (n == nullptr || n->group == nullptr || n->detail->Yougo() || n->group->entries.empty() || n->start != it->start + it->length) {
        return false;
    }
    const std::string_view s = n->group->surface;
    if (s == "様" || s == "さま" || s == "殿") return false;
    if (s == "方" || s == "方々" || s == "かた") {
        const Item* m = n->next;
        if (m == nullptr || m->group == nullptr || s != "方") return true;
        const std::string_view ms = m->group->surface;
        if (ms != "が" && !ms.starts_with("が")) return true;
        const Item* j = ms == "が" ? m->next : m;
        if (j == nullptr || j->group == nullptr) return true;
        const std::string_view js = ms == "が" ? j->group->surface : ms.substr(std::string_view("が").size());
        for (const std::string_view judged : {"いい", "良", "よ", "まし", "楽", "多", "少な", "上", "早", "先", "大"}) {
            if (js.starts_with(judged)) return false;
        }
        return true;
    }
    if (dict::StartsWithMember(HDTRANS_CLASS("pronoun.first-person"), s) > 0 ||
        dict::StartsWithMember(HDTRANS_CLASS("pronoun.rough-second-person"), s) > 0) {
        return false;
    }
    return HonouredPerson(n) && Animate(n->Attr(std::max(n->selected, 0)));
}

// Whether noun item n before a subject particle names someone honoured who can do an act: n names
// one (HonouredPerson) and is a person or an animal, or is the honorific alone right after a person
// (お祖父様); not a thing in 様 (模様, 文様). A name with さん is no such subject: さん is said of
// peers as well (多岐川さんが取り残された stays passive).
bool HonouredDoer(const Item* n) {
    if (n == nullptr || n->detail->Yougo() || n->group->entries.empty()) return false;
    const std::string_view s = n->group->surface;
    if (!HonouredPerson(n)) return false;
    if (Animate(n->Attr(std::max(n->selected, 0)))) return true;
    const Item* a = n->prev;
    return dict::InClass(HDTRANS_CLASS("honorific.honoured-person"), s) && a != nullptr && !a->detail->Yougo() &&
           !a->group->entries.empty() && a->start + a->length == n->start && Person(a->Attr(std::max(a->selected, 0)));
}

// The respectful reading of the passive or potential (ら)れ of item it: going back through the
// sentence, an agent に, には or から after a person, or によって or により, makes it the passive;
// otherwise the nearest は, が or も in the clause decides, respectful when the noun before it
// names someone the speaker honours (王子様がお見舞いに来られた, 陛下は手紙を書かれた), as does
// such a noun before ご自身 with no predicate between (先生ご自身で料理を振る舞われる), and so does
// a subject の right before an intransitive verb that holds no object (先生の言われる通り).
// A transitive verb also needs its object before that subject: without one its subject is what
// the act is done to (陛下が幽閉された, 姫様は許された, 社長が突き飛ばされた). Only a verb whose object
// is never a person (thingObject, verb.thing-object) cannot be done to its honoured subject, so the
// subject did it (部長が辞められた 그만두셨다, お祖父様が決められた 결정하신), and so does the subject の of such
// a verb right before it (先生の書かれた本 쓰신 책; spec GRM-4250).
// With no subject or agent, a noun after it that names someone honoured decides (DescribesHonoured).
// An intransitive verb (intransitive: a godan verb of verb.intransitive-godan, a verbal noun tagged Hi) has
// no passive of its own without an agent, so there its (ら)れ is respectful with no subject in the
// clause (じき戻られます, 留学されていた), and so it is with a subject called with さん (下村さんは
// 引っ越されてきた; spec GRM-3873).
bool RespectfulReading(const Item* it, bool transitive, bool intransitive = false, bool thingObject = false) {
    bool object = false;
    bool predicate = false;  // a predicate stands between: ご自身 is of another clause
    for (const Item* p = it->prev; p != nullptr; predicate = predicate || p->detail->Yougo(), p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s.starts_with("によ")) {
            return false;
        } else if ((s.starts_with("誰") || s.starts_with("だれ") || s.starts_with("何者")) && (s.ends_with("に") || s.ends_with("には") || s.ends_with("から"))) {
            return false;
        } else if (s == "に" || s == "には" || s == "から") {
            const Item* a = p->prev;
            if (a != nullptr && Person(a->Attr(std::max(a->selected, 0)))) return false;
            // Someone (誰かに入られた, 何者かに) is a doer too.
            if (a != nullptr && (a->group->surface.starts_with("誰") || a->group->surface.starts_with("だれ") ||
                                 a->group->surface.starts_with("何者"))) {
                return false;
            }
            // An intransitive verb's agent may be any doer, a thief too (賊に入られた).
            if (intransitive && a != nullptr && !a->group->entries.empty()) {
                const std::string_view attr = a->Attr(std::max(a->selected, 0));
                if (Animate(attr) || Has(attr, "UAq")) return false;
            }
        } else if (s == "を") {
            object = true;
        } else if (!predicate && SelfBy(p) && HonouredPerson(p->prev)) {
            return true;
        } else if (s == "の" && p == it->prev && (!transitive || thingObject) && !Has(it->group->surface, "を")) {
            return HonouredPerson(p->prev);
        } else if (transitive && !intransitive && !object && (s == "は" || s == "が" || s == "も")) {
            // A topic before a verb that describes a noun after it is another verb's subject (先生は書かれている名前を).
            if (!thingObject || (s == "は" && ModifiesNoun(it))) return false;
            return HonouredDoer(p->prev);
        } else if (s == "は" || s == "が" || s == "も") {
            // A topic that is no noun (今までは) is no subject of an intransitive verb.
            if (intransitive && s == "は" && p->prev != nullptr && !p->prev->detail->Yougo() && !p->prev->group->entries.empty() &&
                At(p->prev->Code(std::max(p->prev->selected, 0)), 0) != '1') {
                continue;
            }
            return HonouredPerson(p->prev) ||
                   (intransitive && p->prev != nullptr && !p->prev->detail->Yougo() && p->prev->group->surface.ends_with("さん"));
        } else if (s.empty() || Has("。！？「」『』!?", s) ||
                   ((s == "、" || s == ",") && p->prev != nullptr && p->prev->detail->Yougo())) {
            break;
        }
    }
    return intransitive || DescribesHonoured(it);
}

// Whether item n is a noun whose する takes an object: any noun but one tagged Hi (気絶, 崩御,
// 到着), whose する is done by its subject alone.
bool SinoNounTakesObject(const Item* n) {
    if (n == nullptr || n->detail->Yougo() || n->group->entries.empty()) return false;
    const int slot = std::max(n->selected, 0);
    return At(n->Code(slot), 0) == '1' && !GrammarCode(n->GAttr(slot), "Hi");
}

// Whether item n is a verbal noun tagged Hi (留学, 活躍, 気絶), whose する is done by its subject alone.
// A noun of noun.attitude-sareru (失望, 挨拶) is felt or done toward someone, whose passive that
// someone is (失望されたくない, 挨拶されて), so it is none here.
bool IntransitiveNoun(const Item* n) {
    if (n == nullptr || n->detail->Yougo() || n->group->entries.empty() || dict::InClass(HDTRANS_CLASS("noun.attitude-sareru"), n->group->surface)) {
        return false;
    }
    const int slot = std::max(n->selected, 0);
    return At(n->Code(slot), 0) == '1' && GrammarCode(n->GAttr(slot), "Hi");
}

// Whether verb item it is the (ら)れ form of a godan verb of verb.intransitive-godan (戻られ, 行かれ; after
// a particle in the item: に移られた), said of someone else: not before a negative, which may be the
// potential, or しまう, which suffers it, not after a て form, where 行かれ and 来られ
// are the passive of a compound (置いて行かれる, 連れて行かれて) or an old potential (飛んで行かれる),
// not with the speaker before it in the sentence (私でも極楽へ行かれます), and not in a condition (川に
// 入られると手が出ない, 行かれたら困る), which is suffered, unless a suggestion follows (戻られたらいかが).
bool IntransitiveGodan(const Item* it) {
    const std::string_view text = From(it->text, it->start);
    const std::size_t size = it->group->surface.size();
    std::size_t n = 0, at = 0;
    n = dict::StartsWithMember(HDTRANS_CLASS("verb.intransitive-godan"), text);
    for (const std::string_view particle : {"に", "へ", "を", "で", "と", "は", "が", "も"}) {
        if (n > 0 || !text.starts_with(particle) || particle.size() >= size) continue;
        n = dict::StartsWithMember(HDTRANS_CLASS("verb.intransitive-godan"), text.substr(particle.size()));
        if (n > 0) at = particle.size();
    }
    if (n == 0) return false;
    const std::string_view before = std::string_view(it->text).substr(0, static_cast<std::size_t>(it->start) + at);
    if (before.ends_with("て") || before.ends_with("で")) return false;
    // A verb stem right before makes a compound (いい寄られる: 言い寄る), whose passive it may be.
    if (const Item* p = it->prev; at == 0 && p != nullptr && p->group != nullptr && p->detail->Yougo() && p->start + p->length == it->start) {
        return false;
    }
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view ps = p->group->surface;
        if (Has("。！？!?「」『』", ps)) break;
        if (dict::StartsWithMember(HDTRANS_CLASS("pronoun.first-person"), ps) > 0) return false;
    }
    const std::string_view after = text.substr(at + n);
    // A negative may be the potential (聞かずに入られなかった), and しまう after it says the act was
    // suffered (帰られてしまった).
    for (const std::string_view ending : {"な", "ず", "ぬ", "ん", "てしま", "ちゃ", "ちま"}) {
        if (after.starts_with(ending)) return false;
    }
    for (const std::string_view condition : {"たら", "ては", "ちゃ", "れば", "ても", "ると"}) {
        if (!after.starts_with(condition)) continue;
        for (const Item* q = it->next; q != nullptr && q->group != nullptr; q = q->next) {
            const std::string_view qs = q->group->surface;
            if (qs.starts_with("いかが") || qs.starts_with("如何") || qs.starts_with("どうで")) return true;
            if (Has("。！？!?「」『』、", qs)) break;
        }
        return false;
    }
    return true;
}

// The passive endings by the conjugation kinds (the last digit of the part code) of the verbs
// they follow; '?' is 行く.
constexpr std::string_view kPassiveEndings[][2] = {
    {"られ", "78"}, {"され", "3"}, {"かれ", "1?"}, {"がれ", "2"}, {"たれ", "4"}, {"なれ", "<"},
    {"ばれ", "6"},  {"まれ", "5"}, {"われ", "0"},
};

// Whether a verb part code without its tag takes an object (class 3 to 6: 431 書く; not 418 帰る).
bool TransitiveCode(std::string_view code) { return At(code, 1) >= '3' && At(code, 1) <= '6'; }

// Whether a verb candidate with that code and sem codes takes an object: a verb of motion (UMv,
// 行く) takes none.
bool TakesObject(std::string_view code, std::string_view attr) { return TransitiveCode(code) && !Has(attr, "UMv"); }

// How an honorific word of its own takes the いる of its て form: as the plain verb of its stem
// (말씀하고 계신다), as itself (드시고 계신다), or not at all (계시다 is the いる; 돌아가셨다 the state).
enum class OwnProgressive { Stem, Itself, None };

struct Suppletive {
    std::string_view plain, honorific;
    OwnProgressive progressive;
};

// Verbs with their own honorific word.
constexpr Suppletive kSuppletive[] = {
    {"말하다", "말씀하시다", OwnProgressive::Stem}, {"먹다", "드시다", OwnProgressive::Itself},
    {"마시다", "드시다", OwnProgressive::Itself},   {"자다", "주무시다", OwnProgressive::Itself},
    {"있다", "계시다", OwnProgressive::None},       {"죽다", "돌아가시다", OwnProgressive::None},
};

// The honorific 시 with the dictionary ending, which ends every honorific lemma (쓰시다).
constexpr std::string_view kHonorificDa = "시다";

// The honorific target of the conjugating verb target text (쓰&AF@ 쓰시다); "" when it has none.
std::string HonorificTarget(Flusher& f, std::string_view text) {
    if (text.size() < 4 || text.back() != '@' || text[text.size() - 4] != '&') return {};
    const std::string_view head = text.substr(0, text.size() - 4);
    std::string lemma;
    const std::string plain = output::Lemma(text, f.families);
    for (const auto& [verb, honorific, progressive] : kSuppletive) {
        if (plain == verb || plain.ends_with(" " + std::string(verb))) {
            lemma = plain.substr(0, plain.size() - verb.size()) + std::string(honorific);
        }
    }
    if (lemma.empty()) {
        const std::string_view stem = LookupSource(std::string(text.substr(text.size() - 4)) + "A", f.families);
        if (stem.empty()) return {};
        lemma = std::string(head) + std::string(stem) + std::string(kHonorificDa);
    }
    output::Conjugated c = output::Conjugating(lemma, '&', "", f.families);
    return c.error.empty() ? std::move(c.target) : std::string();
}

// The records of the verb whose (ら)れ form is spelled (書かれ 書く, 調べられ 調べる): the verb
// before an ending of kPassiveEndings, of a conjugation kind of that ending, in lookup order; base
// is that verb's stem. None when the dictionary has no such verb.
std::vector<const Record*> BaseVerbRecords(Flusher& f, std::string_view spelled, std::string_view& base) {
    std::vector<const Record*> verbs;
    for (const auto& [ending, kinds] : kPassiveEndings) {
        if (!spelled.ends_with(ending) || spelled.size() == ending.size()) continue;
        base = f.w.arena.Keep(std::string(spelled.substr(0, spelled.size() - ending.size())));
        const Lookup found = f.w.DoLookup(base, kModeGeneral);
        for (const Record* r = found.records; r != nullptr; r = r->child) {
            if (r->source == base && At(r->partCode, 1) == '4' && Has(kinds, std::string(1, At(r->partCode, 3))) &&
                r->target.ends_with("@")) {
                verbs.push_back(r);
            }
        }
        break;
    }
    return verbs;
}

// The record the defaults choose among verbs: the first coded XXX, else the first.
const Record* DefaultRecord(const std::vector<const Record*>& verbs) {
    for (const Record* r : verbs) {
        if (Has(r->semantic, "XXX")) return r;
    }
    return verbs.front();
}

// The honorific target of the verb whose passive stem is surface (書かれ 書 쓰&AF@ 쓰시다), its
// default record first, and the verb's own target in plain; "" when the dictionary has no such
// verb.
std::string BaseVerbTarget(Flusher& f, std::string_view surface, bool& transitive, std::string& plain) {
    std::string_view base;
    const std::vector<const Record*> verbs = BaseVerbRecords(f, surface, base);
    if (verbs.empty() || dict::InClass(HDTRANS_CLASS("verb.passive-any-object"), base) || dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), base) ||
        dict::InClass(HDTRANS_CLASS("verb.receiver-passive"), base)) {
        return {};
    }
    const Record* verb = DefaultRecord(verbs);
    transitive = TakesObject(verb->partCode.substr(1), verb->semantic);
    plain = verb->target;
    return HonorificTarget(f, verb->target);
}

// Whether the verb whose (ら)れ form is spelled takes an object, by its default record.
bool BaseTakesObject(Flusher& f, std::string_view spelled) {
    std::string_view base;
    const std::vector<const Record*> verbs = BaseVerbRecords(f, spelled, base);
    if (verbs.empty()) return false;
    const Record* verb = DefaultRecord(verbs);
    return TakesObject(verb->partCode.substr(1), verb->semantic);
}

// Reads verb item it, whose (ら)れ form is spelled, as the passive of the verb it is made from, the
// way the analysis reads such a verb (調べられた 조사되었다, 掴まれた); false, with nothing changed,
// without that verb.
bool ReadAsBaseVerb(Flusher& f, Item* it, std::string_view spelled) {
    std::string_view base;
    const std::vector<const Record*> verbs = BaseVerbRecords(f, spelled, base);
    if (verbs.empty()) return false;
    std::vector<Entry*> entries;
    for (const Record* r : verbs) {
        Entry* e = f.w.NewEntry(*r);
        e->gattr += "Pi";
        entries.push_back(e);
    }
    it->group->entries = std::move(entries);
    it->group->surface.assign(base);
    it->group->length = static_cast<int>(base.size());
    it->detail->record = 1;
    return true;
}

// The plain verb of the honorific verb target text (읽으&AE@ 읽다, 입원하&AE@ 입원하다) as a
// conjugating target: the verb of the passive stem surface when the dictionary has one (作られ
// 만들다), else the verb whose honorific is text (its stem without the syllable before 시, the
// 으 that HonorificTarget puts after a final consonant, or the stem itself), or the honorific
// itself as kSuppletive says (드시고 계신다); "" for an honorific suffix alone, 계시다 and 돌아가시다.
std::string PlainOfHonorific(Flusher& f, std::string_view surface, std::string_view text) {
    const std::string lemma = output::Lemma(text, f.families);
    if (!lemma.ends_with(kHonorificDa) || lemma.size() == kHonorificDa.size()) return {};
    for (const Suppletive& own : kSuppletive) {
        if (!lemma.ends_with(own.honorific)) continue;
        if (own.progressive == OwnProgressive::None) return {};
        if (own.progressive == OwnProgressive::Itself) return std::string(text);
    }
    // なされ is the respectful する, whose plain verb is 하다 (生活なされている 생활하고 계신다).
    if (surface == "なされ") return "&AV@";
    bool transitive = false;
    std::string plain;
    if (!BaseVerbTarget(f, surface, transitive, plain).empty() && !plain.empty()) return plain;
    const std::string_view head = std::string_view(lemma).substr(0, lemma.size() - kHonorificDa.size());
    for (const std::string_view stem : {head.substr(0, head.size() - DecodeLastRune(head).size), head}) {
        if (stem.empty()) continue;
        output::Conjugated c = output::Conjugating(std::string(stem) + std::string(kKoDa), '&', "", f.families);
        if (!c.error.empty()) continue;
        if (output::Lemma(HonorificTarget(f, c.target), f.families) == lemma) return std::move(c.target);
    }
    return {};
}

std::string ExistentialToVerb(Flusher& f, std::string_view rest);

// The honorific of the existential 있다 (계&AE@ 계시다).
std::string HonorificExistence(Flusher& f) { return HonorificTarget(f, kExistenceMarker); }

// The ending written for the existential 있 in rest (있다, 있으니까, 있었다) for its honorific
// 계시다 (계신다, 계시니까, 계셨다); "" for an ending ExistentialToVerb does not cover.
std::string HonorificExistential(Flusher& f, std::string_view rest) {
    const std::string verb = ExistentialToVerb(f, rest);
    const std::string honorific = HonorificExistence(f);
    if (verb.empty() || honorific.size() < 4) return {};
    const std::string_view family = std::string_view(honorific).substr(honorific.size() - 4);
    const std::string_view row = LookupSource(std::string(family) + verb[0], f.families);
    if (row.empty()) return {};
    return honorific.substr(0, honorific.size() - 4) + std::string(row) + verb.substr(1);
}

// The respectful verb item it before the auxiliary いる of its て form in its token is the plain
// verb with 고 and the honorific of いる (書かれている 쓰고 계신다, 置かれていた 두고 계셨다): the
// auxiliary takes the honorific. A verb whose ending holds the いる (書かれてる 1고 있다) takes
// 고 and 계시다 in its ending. False, with nothing changed, when no such auxiliary follows.
bool HonorificProgressive(Flusher& f, Item* it) {
    if (it->DirectIndex() < 0) return false;
    const std::string_view ending = it->DirectText(it->DirectIndex());
    Item* aux = it->After();
    if (aux == nullptr || aux->tokenIndex != it->tokenIndex || !aux->detail->Yougo() || aux->group->surface != "い" ||
        aux->selected < 0 || ItemLemma(f, aux, aux->selected) != "있다") {
        for (const std::string_view head : {kProgressiveHead, kResultativeHead}) {
            if (!ending.starts_with(head)) continue;
            const std::string honorific = HonorificExistential(f, ending.substr(head.size()));
            if (honorific.empty()) return false;
            it->AssignDirectSlot(it->DirectIndex(), std::string(kProgressiveHead) + honorific);
            return true;
        }
        return false;
    }
    if (ending != "6" && ending != "1고") return false;
    const std::string honorific = HonorificTarget(f, aux->EntryText(aux->selected));
    if (honorific.empty()) return false;
    aux->AssignEntrySurface(aux->selected, honorific);
    // 계시다 takes the present of a verb (계신다), not the 있다 of gram Va.
    if (Entry* e = aux->group->At(aux->selected); e != nullptr) DropGrammarCode(e->gattr, "Va");
    it->AssignDirectSlot(it->DirectIndex(), "1고");
    return true;
}

// The object that the passive made a subject is the object again before the respectful verb item
// it (本を説明された 책을).
void ObjectAgain(Item* it) {
    for (Item* p = it->prev; p != nullptr; p = p->prev) {
        if (p->group->surface != "を") continue;
        if (p->selected >= 0 && p->EntryText(p->selected) == "(이)가") p->AssignEntrySurface(p->selected, "(을)를");
        break;
    }
}

// The kind of (ら)れ a verb item carries: the れ of a godan passive (書かれ, record 1), the られ of
// an ichidan or くる verb (食べられ, 来られ, record 4), the potential of a godan verb in ーaる that
// also spells the passive of the shorter verb before its a-row kana (絡まれ, 掴まれ, record 4), or
// a dictionary word that ends in (ら)れ (見られ, 盗まれ, され).
enum class VoiceForm { None, Godan, Rare, Shorter, Lexical };

// The empty ending of a folded causative has both the causative's S52 and the potential's S54
// candidates until voice is known. S54 carries 수 itself, leaving only the causative to compose.
bool CausativeEnding(Item* it, bool potential) {
    Detail& d = *it->detail;
    if (!d.syntheticCausative || d.kind != 2 || d.group == nullptr) return false;
    bool found = false;
    for (std::size_t i = 0; i < d.group->entries.size(); i++) {
        const char form = At(d.group->entries[i]->code, 1);
        if (form != '2' && form != '4') continue;
        if (i < d.enabled.size()) {
            d.enabled[i] = d.enabled[i] && form == (potential ? '4' : '2');
            found = found || (potential && d.enabled[i]);
        }
    }
    return found;
}

// The slot the defaults choose before any rule: the first candidate coded XXX, else the first.
int DefaultSlot(const Item* it) {
    const int count = static_cast<int>(it->group->entries.size());
    for (int slot = 0; slot < count; slot++) {
        if (Has(it->Attr(slot), "XXX")) return slot;
    }
    return 0;
}

bool ExperiencedCausative(const Item* it, int slot) {
    return std::ranges::any_of(dict::ClassMembers(HDTRANS_CLASS("verb.cp-experience")),
                               [&](std::string_view word) { return IsWord(it, word, slot); }) ||
           dict::StartsWithMember(HDTRANS_CLASS("noun.cp-change"), it->group->surface) > 0;
}

// The form of the (ら)れ of verb item it. stem is the verb before it, rest the text after it,
// spelled the verb with it (for Shorter, 絡まれ) and ichidan whether it is the られ of an ichidan or
// くる verb.
VoiceForm VoiceFormOf(Flusher& f, const Item* it, std::string_view& stem, std::string_view& rest, std::string& spelled,
                      bool& ichidan) {
    const int record = it->detail->record;
    const bool synthetic = record == 5 && it->detail->syntheticCausative;
    if (!synthetic && record != 0 && record != 1 && record != 4) return VoiceForm::None;
    const std::string_view surface = it->group->surface;
    rest = From(it->text, it->start + static_cast<long>(surface.size()));
    stem = surface;
    if (synthetic) {
        const int slot = it->selected >= 0 ? it->selected : DefaultSlot(it);
        const bool copula = output::CopulaTarget(it->EntryText(slot), f.families);
        const bool particle = GrammarCode(it->GAttr(slot), "Pj");
        const bool experienced = ExperiencedCausative(it, slot);
        // Selection runs later; mixed classifications cannot authorize a new potential reading.
        for (int candidate = 0; candidate < static_cast<int>(it->group->entries.size()); candidate++) {
            if (output::CopulaTarget(it->EntryText(candidate), f.families) != copula ||
                GrammarCode(it->GAttr(candidate), "Pj") != particle ||
                ExperiencedCausative(it, candidate) != experienced) {
                return VoiceForm::None;
            }
        }
        if (copula || (particle && HonouredPerson(it->prev))) return VoiceForm::None;
        const std::size_t rare = rest.find(kRare);
        if (rare == std::string_view::npos ||
            surface.size() + rare + kRare.size() > static_cast<std::size_t>(it->length)) {
            return VoiceForm::None;
        }
        spelled.assign(surface);
        spelled += rest.substr(0, rare);
        stem = spelled;
        rest.remove_prefix(rare + kRare.size());
        // A following noun such as なし is not a conjugated negative.
        const Item* n = it->After();
        if (n != nullptr && !n->group->surface.empty() && n->Code(0).starts_with("1") &&
            rest.starts_with(n->group->surface) &&
            dict::StartsWithMember(HDTRANS_CLASS("ending.rare-potential"), rest) > 0) {
            return VoiceForm::None;
        }
        ichidan = true;
        return VoiceForm::Rare;
    }
    // The れ comes right after the stem or after its one a-row kana.
    const std::size_t re = rest.substr(0, 2 * kRareRe.size()).find(kRareRe);
    if (record == 1) {
        if (re == std::string_view::npos) return VoiceForm::None;
        rest.remove_prefix(re + kRareRe.size());
        return VoiceForm::Godan;
    }
    if (record == 4) {
        const char k = At(it->Code(0), 2);
        if ((k == '7' || k == ';' || k == '=') && rest.starts_with(kRare)) {
            rest.remove_prefix(kRare.size());
            ichidan = true;
            return VoiceForm::Rare;
        }
        // The passive of a shorter verb, of more than one kana.
        if (k != '8' || re != 0) return VoiceForm::None;
        spelled.assign(surface);
        spelled += kRareRe;
        std::string_view base;
        const std::vector<const Record*> verbs = BaseVerbRecords(f, spelled, base);
        if (verbs.empty() || (text::RuneCount(base) < 2 && !text::IsKanji(text::DecodeRune(base).cp))) return VoiceForm::None;
        rest.remove_prefix(kRareRe.size());
        stem = base;
        return VoiceForm::Shorter;
    }
    if (it->detail->cls != kDetailVerb) return VoiceForm::None;
    for (const auto& [ending, kinds] : kPassiveEndings) {
        // A word needs a verb before its ending, except the bare される (kind 3); なれ is なれる.
        if (!surface.ends_with(ending) || (surface.size() == ending.size() && kinds != "3")) continue;
        stem = surface.substr(0, surface.size() - ending.size());
        spelled.assign(surface);
        ichidan = Has(kinds, "7");
        return VoiceForm::Lexical;
    }
    return VoiceForm::None;
}

// The agent of the (ら)れ of verb item it, the verb stem before it: going back through its clause,
// the nearest に, によって or により after a person or an animal (Animate), not a に that ends a
// quotation (次の王になんて言われたら: particle.quote right after it). A verb whose に names the other party
// (gram Rc, verb.transfer: 任せ, 借り; the acts done to someone of verb.passive-after-object) has
// none in に, which the clause decides (PassiveReading), and the に right before a bare される is
// what one is made into (バカにされる). The particle item, nullptr without one; ni tells whether it
// is に.
Item* AnimateAgent(const Item* it, std::string_view stem, bool& ni) {
    bool recipient = dict::InClass(HDTRANS_CLASS("verb.transfer"), stem) || dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), stem);
    // The から of a person before a verb of an act done to someone is who does it (観客から罵声を浴びせられる,
    // 皆から白い目を向けられる).
    if (DoneToSomeone(it, stem)) {
        for (Item* p = it->prev; p != nullptr && !VerbClauseBreak(p); p = p->prev) {
            const Item* a = p->prev;
            if (p->group->surface == "から" && a != nullptr && !a->detail->Yougo() && Animate(a->Attr(std::max(a->selected, 0)))) {
                ni = false;
                return p;
            }
        }
    }
    for (int slot = 0; slot < static_cast<int>(it->group->entries.size()); slot++) {
        recipient = recipient || GrammarCode(it->GAttr(slot), "Rc");
    }
    for (Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        ni = s == kAgentNi;
        if (ni && p == it->prev && stem.empty()) return nullptr;
        if ((ni && !recipient) || dict::InClass(HDTRANS_CLASS("particle.voice-agent"), s)) {
            const Item* a = p->prev;
            const Item* n = p->next;
            if (a != nullptr && !a->detail->Yougo() && Animate(a->Attr(std::max(a->selected, 0))) &&
                (n == nullptr || !dict::InClass(HDTRANS_CLASS("particle.quote"), n->group->surface))) {
                return p;
            }
        } else if (ClauseBreak(p)) {
            break;
        }
    }
    return nullptr;
}

// Whether a word of noun.ability-condition with なら stands before item it in its clause: the
// situation that makes the act possible (これなら, ここなら).
bool AbilityCondition(const Item* it) {
    for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        if (p->group->surface == "なら" && p->prev != nullptr &&
            dict::InClass(HDTRANS_CLASS("noun.ability-condition"), p->prev->group->surface)) {
            return true;
        }
    }
    return false;
}

// Whether an adverb of adverb.at-last (やっと, ようやく) stands before item it in its clause, after which
// the られ of an ichidan verb may say what one at last managed to do (やっと彼女に話しかけられた).
bool AtLastBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        if (dict::InClass(HDTRANS_CLASS("adverb.at-last"), p->group->surface)) return true;
    }
    return false;
}

// Whether a word of word.ability-scope (誰でも, 自分で), or a particle of particle.even-person after a
// person (子供でも), stands before item it in its clause, whose (ら)れ, followed by rest, is no
// condition.
bool AbilityScope(const Item* it, std::string_view rest) {
    if (dict::StartsWithMember(HDTRANS_CLASS("ending.voice-condition"), rest) > 0) return false;
    for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        const std::string_view s = p->group->surface;
        if (dict::InClass(HDTRANS_CLASS("word.ability-scope"), s)) return true;
        if (dict::InClass(HDTRANS_CLASS("particle.even-person"), s) && p->prev != nullptr &&
            Person(p->prev->Attr(std::max(p->prev->selected, 0)))) {
            return true;
        }
    }
    return false;
}

// Whether the (ら)れ of item it, followed by rest, is a condition whose main clause right after it
// is a trouble of stem.adverse-outcome (見られたら困る).
bool AdverseCondition(const Item* it, std::string_view rest) {
    if (dict::StartsWithMember(HDTRANS_CLASS("ending.voice-condition"), rest) == 0) return false;
    const Item* n = it->After();
    return n != nullptr && dict::StartsWithMember(HDTRANS_CLASS("stem.adverse-outcome"), n->group->surface) > 0;
}

// Whether a noun of noun.suffered-act, or a noun that ends in こと (同じこと), stands right before
// item it, or before a を right before it (どんなことされた, 何をされた).
bool SufferedActBefore(const Item* it) {
    const Item* p = it->prev;
    if (p != nullptr && p->group->surface == "を") p = p->prev;
    if (p == nullptr || p->detail->Yougo()) return false;
    const std::string_view s = p->group->surface;
    return dict::InClass(HDTRANS_CLASS("noun.suffered-act"), s) || s.ends_with("こと");
}

// Whether the (ら)れ of verb item it, followed by rest, is a condition (ending.voice-condition but ては)
// with an object of を before it in its clause or in the word (服を着られたら, 銃口を向けられても).
bool ConditionWithObject(const Item* it, std::string_view rest) {
    // たらしい is a guess, not a condition (話を振られたらしく), and ては also strings acts one after another
    // (胸を揉まれては、はだけ).
    return dict::StartsWithMember(HDTRANS_CLASS("ending.voice-condition"), rest) > 0 && !rest.starts_with("たらし") &&
           !rest.starts_with("ては") && (Has(it->group->surface, "を") || ActedObjectBefore(it));
}

// Whether a noun before a subject or topic particle (が, は, も), or a person or an animal before a
// particle in に or before から, によって or により, stands before item it in its sentence: who the
// passive is done to (私がこんな演劇を見せられたら, モデルはカメラを向けられると) or who may do it
// (嬉野さんに俺たちが付き合っていることを知られたら, 誰にだって), though another clause stands between.
bool PassiveRoleInSentence(const Item* it) {
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s.empty() || Has("。！？!?「」『』", s)) break;
        const Entry* e = p->detail->Yougo() ? nullptr : p->group->At(std::max(p->selected, 0));
        const Item* a = p->prev;
        if (e == nullptr || e->cls != 'P' || a == nullptr || a->detail->Yougo()) continue;
        if (s == "が" || s == "は" || s == "も") return true;
        if ((s.starts_with(kAgentNi) || s == "から" || s.starts_with("によ")) && Person(a->Attr(std::max(a->selected, 0)))) {
            return true;
        }
    }
    return false;
}

// Whether surface has a Korean passive lemma of its own in kPassiveLemmas (褒め 칭찬받다), not one in
// 지다 that only puts 어지다 on a verb (見せ 보여지다).
bool OwnPassiveLemma(std::string_view surface) {
    for (const PassiveLemma& p : kPassiveLemmas) {
        if (p.surface == surface) return !p.lemma.substr(0, p.lemma.find(':')).ends_with("지다");
    }
    return false;
}

// Whether every candidate of the dictionary word item it reads its passive with 어지다 or 되다 (知られ
// 알려지다), no Korean passive word that takes an object.
bool WordlessPassive(Flusher& f, const Item* it) {
    for (int slot = 0; slot < static_cast<int>(it->group->entries.size()); slot++) {
        const std::string lemma = ItemLemma(f, it, slot);
        if (!lemma.ends_with("지다") && !lemma.ends_with("되다")) return false;
    }
    return !it->group->entries.empty();
}

// The voice that candidate slot of item it reads: the potential (볼 수 있다, gram Ke), the
// respectful form in 시, or else none.
Voice CandidateVoice(Flusher& f, const Item* it, int slot) {
    if (it->EntryText(slot).ends_with(kHonorificMarker)) return Voice::Respectful;
    const std::string lemma = ItemLemma(f, it, slot);
    if (GrammarCode(it->GAttr(slot), "Ke") || Has(lemma, kKoCan) || Has(lemma, kKoCannot)) return Voice::Potential;
    return Voice::None;
}

// Whether the dictionary word item it has a candidate in the potential that carries no marker of the
// older negative rules (gram Ma: 決められ 결정할 수, whose negative those rules wrote), which then
// reads it as it stands (耐えられ 견딜 수).
bool PlainPotentialCandidate(Flusher& f, const Item* it) {
    for (int slot = 0; slot < static_cast<int>(it->group->entries.size()); slot++) {
        if (CandidateVoice(f, it, slot) == Voice::Potential && !GrammarCode(it->GAttr(slot), "Ma")) return true;
    }
    return false;
}

// Keeps the candidates of item it that read voice v (the passive and the spontaneous form: neither
// the potential nor the respectful form) and reports whether one does.
bool KeepVoiceCandidates(Flusher& f, Item* it, Voice v) {
    const Voice want = v == Voice::Potential || v == Voice::Respectful ? v : Voice::None;
    std::vector<Entry*> kept;
    for (int slot = 0; slot < static_cast<int>(it->group->entries.size()); slot++) {
        if (CandidateVoice(f, it, slot) == want) kept.push_back(it->group->entries[static_cast<std::size_t>(slot)]);
    }
    if (kept.empty()) return false;
    it->group->entries = std::move(kept);
    return true;
}

// Whether the (ら)れ of verb item it, followed by rest, asks the listener politely about an act of
// theirs: only kana up to a polite form of ending.voice-polite (no other word between) and a question
// at the end of its sentence (mark.voice-question), no particle of particle.voice-subject before it
// in its clause, and an object unless the verb takes none (何を読まれているんですか, 確認されますか).
bool ListenerQuestion(const Item* it, std::string_view rest, bool transitive) {
    std::string_view sentence = rest;
    for (const std::string_view mark : dict::ClassMembers(HDTRANS_CLASS("mark.voice-end"))) sentence = sentence.substr(0, sentence.find(mark));
    const std::string_view after = From(rest, static_cast<long>(sentence.size()));
    if (dict::StartsWithMember(HDTRANS_CLASS("mark.voice-question"), after) == 0 && dict::EndsWithMember(HDTRANS_CLASS("mark.voice-question"), sentence) == 0) {
        return false;
    }
    std::size_t polite = std::string_view::npos;
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("ending.voice-polite"))) polite = std::min(polite, sentence.find(m));
    if (polite == std::string_view::npos) return false;
    for (std::string_view t = sentence.substr(0, polite); !t.empty();) {
        const text::Rune r = text::DecodeRune(t);
        if (tokenizer::ClassFlags(r.cp, 2) != tokenizer::kClassHiragana) return false;
        t.remove_prefix(r.size == 0 ? 1 : r.size);
    }
    for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        if (dict::InClass(HDTRANS_CLASS("particle.voice-subject"), p->group->surface)) return false;
    }
    return !transitive || ObjectBefore(it);
}

// Whether WriteLexicalPassive makes the passive verb item it a word of its own (褒められ
// 칭찬받다, と言われ 라고 불리다), which keeps the passive reading.
bool LexicalPassive(Flusher& f, const Item* it) {
    std::string target;
    if (InSet(kAttitudePassives, it->group->surface) && !AttitudePassive(it)) return false;
    return PassiveTarget(f, it->group->surface, target) || SayPassiveApplies(it);
}

// Whether the (ら)れ verb item it is of a verb whose object is never a person (verb.thing-object, matched
// on the text from the verb: 書かれ, 決められ), so that an honoured subject before it with no object did
// the act: not the last verb of a compound (取り決められ, whose stem stands right before), nor the られ
// of an ichidan verb before a negative (ending.rare-negative), which stays the potential (社長は決められない
// 결정할 수 없다; spec GRM-4250).
bool ThingObjectVerb(const Item* it, std::string_view rest, bool ichidan) {
    if (dict::StartsWithMember(HDTRANS_CLASS("verb.thing-object"), From(it->text, it->start)) == 0) return false;
    if (ichidan && dict::StartsWithMember(HDTRANS_CLASS("ending.rare-negative"), rest) > 0) return false;
    const Item* p = it->prev;
    return p == nullptr || p->group == nullptr || !p->detail->Yougo() || p->start + p->length != it->start;
}

// Whether the られ of ichidan verb item it reads as the respectful act of someone the report speaks of,
// whom the sentence does not name (感謝の意を述べられました 감사의 뜻을 말씀하셨습니다): the polite past right after
// it (ending.reported-past, not ending.reported-past-not), its object in the clause with no pause, no subject,
// recipient or agent (は, が, も, に, から, によって, により) in its sentence, a verb whose object is never a person
// (ThingObjectVerb) and not one whose affirmative られた is mostly the potential (verb.potential-rareta), nor an
// object that is the body or what one wears (足を踏みつけられました, which befell the speaker), and no cue of the
// potential (adverb.at-last, adverb.managed, AbilityScope: なんとか宿題を終えられました 끝낼 수 있었습니다; spec GRM-4251).
bool ReportedRespectful(const Item* it, std::string_view stem, std::string_view rest) {
    if (dict::StartsWithMember(HDTRANS_CLASS("ending.reported-past"), rest) == 0 ||
        dict::StartsWithMember(HDTRANS_CLASS("ending.reported-past-not"), rest) > 0 || !ActedObjectBefore(it) ||
        AbilityScope(it, rest) || !ThingObjectVerb(it, rest, true)) {
        return false;
    }
    std::string_view verb = PhraseVerb(stem.empty() ? std::string_view(it->group->surface) : stem);
    if (verb.ends_with(kRare)) verb.remove_suffix(kRare.size());
    if (dict::InClass(HDTRANS_CLASS("verb.potential-rareta"), verb)) return false;
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s.empty() || Has("。！？「」『』!?", s)) break;
        if (s == "は" || s == "が" || s == "も" || s == "に" || s == "には" || s == "から" || s.starts_with("によ")) return false;
        if (s == "を" && BodyObject(p->prev)) return false;
        // What is reached at last or managed is what one could do (やっと感想を述べられました 말할 수 있었습니다).
        if (dict::InClass(HDTRANS_CLASS("adverb.at-last"), s) || dict::InClass(HDTRANS_CLASS("adverb.managed"), s)) return false;
    }
    return true;
}

// The respectful reading of the (ら)れ of verb item it of the given form (RespectfulReading): not
// for a verb whose (ら)れ is the passive by itself, a potential before a negative or a condition, or
// a passive that a Korean word of its own reads; a dictionary word needs a candidate in 시 or a
// verb it is made from.
bool Respectful(Flusher& f, const Item* it, VoiceForm form, std::string_view stem, std::string_view rest, bool passive,
                bool ichidan) {
    const std::string_view surface = it->group->surface;
    if (form == VoiceForm::Shorter) return false;
    if (form != VoiceForm::Lexical) {
        if (dict::InClass(HDTRANS_CLASS("verb.passive-any-object"), surface) || dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), surface) ||
            dict::InClass(HDTRANS_CLASS("verb.receiver-passive"), surface) || CompoundAction(surface)) {
            return false;
        }
        if (form == VoiceForm::Rare && !passive &&
            (dict::InClass(HDTRANS_CLASS("verb.potential-rareta"), surface) || rest.starts_with("な") || rest.starts_with("ず") ||
             rest.starts_with("ぬ") || rest.starts_with("ん") || rest.starts_with("れば") || rest.starts_with("たら"))) {
            return false;
        }
        if (passive && LexicalPassive(f, it)) return false;
        const int slot = DefaultSlot(it);
        const bool transitive = TakesObject(it->Code(slot), it->Attr(slot));
        const bool intransitive = form == VoiceForm::Godan && IntransitiveGodan(it);
        return RespectfulReading(it, transitive, intransitive, ThingObjectVerb(it, rest, form == VoiceForm::Rare)) ||
               (form == VoiceForm::Godan && ListenerQuestion(it, rest, transitive)) ||
               (form == VoiceForm::Rare && !passive && ReportedRespectful(it, stem, rest));
    }
    // The られ of an ichidan or くる word asks for what the listener can do as well (来られますか), so
    // only a subject makes it respectful. Without an object a verb reads respectful in the most
    // clauses; no lookup when not even then.
    const bool asks = !ichidan && ListenerQuestion(it, rest, false);
    const bool reported = ichidan && ReportedRespectful(it, stem, rest);
    if (!RespectfulReading(it, false, true) && !asks && !reported) return false;
    bool transitive = false;
    const int count = static_cast<int>(it->group->entries.size());
    bool honorific = false;
    for (int slot = 0; slot < count; slot++) honorific = honorific || it->EntryText(slot).ends_with(kHonorificMarker);
    if (honorific) {
        transitive = stem.empty() && SinoNounTakesObject(it->prev);
    } else if (surface != kIware) {
        std::string plain;
        if (BaseVerbTarget(f, surface, transitive, plain).empty()) return false;
    }
    // A verbal noun tagged Hi before され, or a word made from a verb of verb.intransitive-godan (行かれ).
    const bool intransitive = honorific && stem.empty() ? IntransitiveNoun(it->prev) : !ichidan && IntransitiveGodan(it);
    return RespectfulReading(it, transitive, intransitive, !honorific && ThingObjectVerb(it, rest, ichidan)) ||
           (asks && ListenerQuestion(it, rest, transitive)) ||
           (reported && transitive);
}

// A forcing adverb in the same clause names a forced act, even when its predicate is negative.
bool ForcingInClause(const Item* it) {
    for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        if (dict::StartsWithMember(HDTRANS_CLASS("adverb.forcing"), p->group->surface) > 0) return true;
    }
    return false;
}

// たら, たり, affirmative ます and the presumptive よう alone do not establish ability after a
// derived causative.
bool CausativePotentialEnding(std::string_view rest) {
    return dict::StartsWithMember(HDTRANS_CLASS("ending.rare-potential"), rest) > 0 &&
           !rest.starts_with("たら") && !rest.starts_with("たり") && !rest.starts_with("ます") && !rest.starts_with("よう");
}

// Whether the nearest subject before verb item it in its clause (a noun before が) names no person; an
// object of を before it comes first and makes it none. A topic in は may be the object (要望は決められない).
bool ThingSubjectBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s == "を") return false;
        if (s == "が" && p->prev != nullptr && !p->prev->detail->Yougo()) {
            return !Person(p->prev->Attr(std::max(p->prev->selected, 0)));
        }
    }
    return false;
}

// Whether the dictionary word item it in the られ of the ichidan or くる verb stem, followed by rest, is
// the potential as the analysed られ before a negative is (決められない 결정할 수 없다, 連れてこられない
// 데려올 수 없다; spec GRM-50): not when its subject in が is no person (食事が与えられず), a verb whose られ is
// the passive whatever its object or of what is taken away (求められ, 取り上げられ), one of acts done to
// someone after its object or しか in a narrative form (食事を与えられず 식사가 주어지지 않고), a passive of something
// wished for (褒められない, GRM-36), a feeling (感じられない), a person or 誰 before に, にも, には or から
// (誰にも見られない) but the other party of verb.transfer, or ないように and ないうちに.
bool LexicalNegativePotential(Flusher& f, const Item* it, std::string_view stem, std::string_view rest) {
    const std::string_view surface = it->group->surface;
    // The ん of くる's られ is its negative (連れてこられん); after another verb it may be the る said
    // short (考えられんの), and な starts ながら or なさい as well.
    if (surface.ends_with("こられ") || surface.ends_with("来られ")) {
        if (dict::StartsWithMember(HDTRANS_CLASS("ending.rare-negative"), rest) == 0) return false;
    } else {
        if (dict::StartsWithMember(HDTRANS_CLASS("ending.lexical-potential-negative"), rest) == 0) return false;
        // られ also ends the passive of a godan verb in る (守られ), which has no potential of this form.
        std::string_view base;
        const std::vector<const Record*> verbs = BaseVerbRecords(f, surface, base);
        if (verbs.empty() || At(DefaultRecord(verbs)->partCode, 3) != '7') return false;
    }
    if (dict::InClass(HDTRANS_CLASS("verb.passive-any-object"), stem) || dict::InClass(HDTRANS_CLASS("verb.receiver-passive"), stem) ||
        dict::InClass(HDTRANS_CLASS("verb.spontaneous"), stem) || dict::EndsWithMember(HDTRANS_CLASS("verb.unattained"), surface) > 0) {
        return false;
    }
    if (dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), stem) &&
        (rest.starts_with("なかっ") || rest.starts_with("ず") || rest.starts_with("ぬ"))) {
        for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
            if (p->group->surface == "を" || p->group->surface == "しか") return false;
        }
    }
    // Not doing it so that, or before, someone does it to one is the passive (誰にも見られないように).
    if (rest.starts_with("ないよう") || rest.starts_with("ないうち")) return false;
    // The person in に of a verb of giving or showing is the other party (姉さんには見せられない 언니에게는 보일 수 없다).
    const bool recipient = dict::InClass(HDTRANS_CLASS("verb.transfer"), stem);
    for (const Item* p = it->prev; !recipient && p != nullptr && !ClauseBreak(p); p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s != "に" && s != "にも" && s != "には" && s != "から") continue;
        const Item* a = p->prev;
        if (a != nullptr && !a->detail->Yougo() &&
            (Person(a->Attr(std::max(a->selected, 0))) || a->group->surface.starts_with("誰"))) {
            return false;
        }
    }
    return !ThingSubjectBefore(it);
}

// The voice of the (ら)れ of verb item it, first signal first (spec GRM-10): an agent that is a
// person or an animal makes the passive; then the respectful form; a godan passive, and たい after
// it, the passive; a word of ability the potential; a trouble after its condition the passive; a
// verb of feeling the spontaneous form; the form of an ichidan or くる verb and its clause the rest
// (PassiveReading). The potential of a verb in ーaる that spells a shorter verb's passive reads only
// its own signals. A dictionary word no signal decides keeps its candidates (None).
// Whether a word read with 에게 (誰かに 누군가에게, 彼女に) stands before the item in its clause: someone the act
// is done by or to, which makes a られ the passive.
bool PersonRecipientBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view ps = p->group->surface;
        if ((ps.starts_with("誰") || ps.starts_with("だれ")) && Has(ps, "に")) return true;
        if (ps.ends_with("に") || ps.ends_with("にも") || ps.ends_with("には")) {
            for (int slot = 0; slot < static_cast<int>(p->group->entries.size()); slot++) {
                if (Has(p->EntryText(slot), "에게")) return true;
            }
        }
        if (ClauseBreak(p)) break;
    }
    return false;
}

// Whether the dictionary word it, the られ form of the verb of stem, may read as that verb's potential
// with an object (spec GRM-3871): its verb is an ichidan verb (止められ: 止める; not 知られ of 知る), and no
// verb of giving, telling, taking or doing to someone whose passive keeps its object (与えられる, 認められる,
// 取り上げられる, verb.object-passive: 傷をつけられる).
bool IchidanObjectPotential(Flusher& f, const Item* it, std::string_view stem) {
    std::string_view base;
    if (BaseVerbRecords(f, it->group->surface, base).empty() || base.empty()) return false;
    const char32_t last = DecodeLastRune(base).cp;
    if (std::u32string_view(U"いきぎしじちぢにひびぴみりえけげせぜてでねへべぺめれ").find(last) == std::u32string_view::npos &&
        base != "見" && base != "着" && base != "出" && base != "寝") {
        return false;
    }
    return !dict::InClass(HDTRANS_CLASS("verb.object-passive"), base) &&
           !dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), base) && !dict::InClass(HDTRANS_CLASS("verb.passive-any-object"), base) &&
           !dict::InClass(HDTRANS_CLASS("verb.receiver-passive"), base) && !dict::InClass(HDTRANS_CLASS("verb.passive-after-object"), stem) &&
           !dict::InClass(HDTRANS_CLASS("verb.passive-any-object"), stem);
}

Voice VoiceOf(Flusher& f, const Item* it, VoiceForm form, std::string_view stem, std::string_view rest, bool passive,
              bool ichidan, const Item* agent) {
    // The shorter verb's passive (腕を掴まれた), with its object or after an agent in a narrative form;
    // else the potential of the verb in ーaる stays (繋がれると思った).
    if (form == VoiceForm::Shorter) {
        if (ObjectBefore(it) || (agent != nullptr && NarrativePassive(it, rest))) return Voice::Passive;
        // A て form, a progressive or たまま is a state one is put in (後ろから掴まれて, 呪いで繋がれたまま), not
        // what one manages: but for ても and a partner in と right before (佐藤さんと繋がれて).
        // A thing of noun.hold-on in に before 掴まる or 捕まる is what one holds on to (手すりに掴まれて), not
        // who grabs (触手に掴まれて stays passive).
        const bool partner = it->prev != nullptr && it->prev->group->surface == "と";
        const std::string_view surface = it->group->surface;
        bool heldThing = false;
        if (surface.starts_with("掴") || surface.starts_with("捕") || surface.starts_with("つか")) {
            for (const Item* p = it->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
                const std::string_view s = p->group->surface;
                if (s != "に" && s != "にも" && s != "には") continue;
                const Item* a = p->prev;
                heldThing = a != nullptr && dict::EndsWithMember(HDTRANS_CLASS("noun.hold-on"), a->group->surface) > 0;
                break;
            }
        }
        return !partner && !heldThing && ((rest.starts_with("て") && !rest.starts_with("ても")) || rest.starts_with("たまま"))
                   ? Voice::Passive
                   : Voice::None;
    }
    // The られ of an ichidan verb that takes no object has no Korean passive (寝られたら困る), so only
    // its form and clause decide it; an object in its clause or in the word (服を着) shows one.
    const std::string_view surface = it->group->surface;
    const bool synthetic = it->detail->record == 5 && it->detail->syntheticCausative;
    const bool object = synthetic || form != VoiceForm::Rare || dict::InClass(HDTRANS_CLASS("verb.passive-any-object"), surface) ||
                        CompoundAction(surface) || Transitive(it) || DoneToSomeone(it, stem) || ObjectBefore(it) || Has(surface, "を");
    if ((synthetic && ForcingInClause(it)) || (agent != nullptr && object)) return Voice::Passive;
    if (synthetic && !CausativePotentialEnding(rest) &&
        (NarrativePassive(it, rest) || rest.starts_with("ちゃ") || rest.starts_with("ちま"))) {
        return Voice::Passive;
    }
    if (Respectful(f, it, form, stem, rest, passive, ichidan)) return Voice::Respectful;
    if (form == VoiceForm::Godan || (form == VoiceForm::Lexical && stem.empty() && SufferedActBefore(it))) {
        return Voice::Passive;
    }
    if (object && (dict::StartsWithMember(HDTRANS_CLASS("ending.voice-desire"), rest) > 0 ||
                   dict::StartsWithMember(HDTRANS_CLASS("ending.voice-readily"), rest) > 0)) {
        return Voice::Passive;
    }
    if (AbilityScope(it, rest)) return Voice::Potential;
    // The られ of an ichidan verb with an object before しまう (てしまう, ちゃう, ちまう) is what befell
    // someone (猫に食べられちゃった 먹혀 버렸다, 見られてしまった), not an ability: one does not "end up able to",
    // but where a word of ability scope says one can (誰でも食べられちゃう). A verb with no object has no
    // Korean passive and is left to the rules below.
    if (ichidan && object && dict::StartsWithMember(HDTRANS_CLASS("ending.voice-shimau"), rest) > 0) return Voice::Passive;
    // A trouble and a verb of feeling tell the passive from the potential, which only the られ of an
    // ichidan or くる verb also reads.
    if (ichidan && object && AdverseCondition(it, rest)) return Voice::Passive;
    if (ichidan && object && dict::InClass(HDTRANS_CLASS("verb.spontaneous"), stem)) return Voice::Spontaneous;
    if (synthetic) {
        // A derived causative needs a potential cue; unmarked られる keeps the causative-passive.
        // An object alone does not turn an experienced event into an ability.
        // The presumptive よう reads the potential only after a condition that makes the act possible.
        const bool potentialEnding = CausativePotentialEnding(rest) || (rest.starts_with("よう") && AbilityCondition(it));
        const int slot = it->selected >= 0 ? it->selected : DefaultSlot(it);
        if (ExperiencedCausative(it, slot) && !potentialEnding) return Voice::Passive;
        return !passive && potentialEnding ? Voice::Potential : Voice::Passive;
    }
    if (form == VoiceForm::Rare) return passive ? Voice::Passive : Voice::Potential;
    // A dictionary word in られ of an ichidan verb before a form of what is done to one (ending.rare-passive:
    // 見られながら 보이면서, 着せられたまま) is the passive, as the analysed られ of PassiveReading is (spec LEX-6021);
    // ていい is て and いい, a leave (避けられていい 피할 수 있어도 좋다).
    if (form == VoiceForm::Lexical && ichidan && dict::StartsWithMember(HDTRANS_CLASS("ending.rare-passive"), rest) > 0 &&
        !rest.starts_with("ていい")) {
        return Voice::Passive;
    }
    if (form == VoiceForm::Lexical && ichidan && LexicalNegativePotential(f, it, stem, rest)) return Voice::Potential;
    // A dictionary word that is the られ form of an ichidan verb with an object を in its clause and no
    // agent is the potential, as an analysed られ is (PassiveReading: 魔力を止められる 마력을 멈출 수 있다,
    // 感想を伝えられます 감상을 전할 수 있습니다) (spec GRM-3871).
    // Only a form that is no narrative past or て (取り上げられた, 縛られた stay passive), and no causative
    // passive (させられます).
    if (form == VoiceForm::Lexical && ichidan && agent == nullptr && !rest.starts_with("た") && !rest.starts_with("て") &&
        !rest.starts_with("ちゃ") && !rest.starts_with("ちま") && !surface.ends_with("せられ") && ActedObjectBefore(it) && ObjectWithoutRecipient(it) && !PersonRecipientBefore(it) &&
        IchidanObjectPotential(f, it, stem) && !PassiveReading(f.w, it, rest)) {
        return Voice::Potential;
    }
    return Voice::None;
}

// The e-row kana that ends the potential of a godan verb and the conjugation kind (the last digit of
// the part code) of that verb (撮れ 撮る 8, 書け 書く 1).
constexpr std::string_view kPotentialKana[][2] = {
    {"え", "0"}, {"け", "1?"}, {"げ", "2"}, {"せ", "3"}, {"て", "4"}, {"ね", "<"}, {"べ", "6"}, {"め", "5"}, {"れ", "8"},
};

// Whether item p, before a verb, names the place where it is done: ここで, そこで, どこで, or で, では
// after a noun of a place (VPl).
bool PlaceDe(const Item* p) {
    const std::string_view s = p->group->surface;
    if (s == "ここで" || s == "そこで" || s == "あそこで" || s == "どこで" || s == "ここでは" || s == "そこでは") return true;
    const Item* a = p->prev;
    return (s == "で" || s == "では") && a != nullptr && !a->detail->Yougo() && Has(a->Attr(std::max(a->selected, 0)), "VPl");
}

// Whether the clause before verb item it, followed by rest, asks for the potential of a godan verb
// rather than the intransitive word of the same spelling (spec GRM-10): an object of を, a word of
// word.ability-scope, or a place of で before a negative or a polite non-past (ここで写真は撮れません).
bool PotentialClause(const Item* it, std::string_view rest) {
    if (ObjectBefore(it) || AbilityScope(it, rest)) return true;
    const bool form = rest.starts_with("な") || rest.starts_with("ず") || rest.starts_with("ぬ") || rest.starts_with("ませ") ||
                      rest.starts_with("ます");
    for (const Item* p = it->prev; form && p != nullptr && !ClauseBreak(p); p = p->prev) {
        if (PlaceDe(p)) return true;
    }
    return false;
}

// A dictionary word that spells the potential of a godan verb (撮れ 撮る) and reads only the Korean
// passive of that verb (찍히다 of 찍다) is read as that potential when its clause asks for one
// (PotentialClause): the godan verb analysed at its place, as the analysis reads a godan potential
// (ここで写真は撮れません 사진은 찍을 수 없습니다).
void SpelledPotential(Flusher& f, Item* it) {
    if (it->detail->record != 0 || it->detail->cls != kDetailVerb || it->Fixed() || it->group->entries.empty()) return;
    const std::string_view surface = it->group->surface;
    const text::Rune last = DecodeLastRune(surface);
    if (surface.size() <= last.size || !text::IsKanji(text::DecodeRune(surface).cp)) return;
    const std::string_view kana = surface.substr(surface.size() - last.size);
    std::string_view kinds;
    for (const auto& [k, kind] : kPotentialKana) {
        if (kana == k) kinds = kind;
    }
    if (kinds.empty()) return;
    const std::string_view base = f.w.arena.Keep(std::string(surface.substr(0, surface.size() - kana.size())));
    const Lookup found = f.w.DoLookup(base, kModeGeneral);
    std::vector<std::string> passives;
    for (const Record* r = found.records; r != nullptr; r = r->child) {
        if (r->source != base || At(r->partCode, 1) != '4' || !Has(kinds, std::string(1, At(r->partCode, 3)))) continue;
        if (std::string p = KoreanPassiveLemma(output::Lemma(r->target, f.families)); !p.empty()) passives.push_back(std::move(p));
    }
    for (int slot = 0; slot < static_cast<int>(it->group->entries.size()); slot++) {
        if (At(it->Code(slot), 2) != '7' || std::ranges::find(passives, ItemLemma(f, it, slot)) == passives.end()) return;
    }
    const std::string_view rest = From(it->text, it->start + static_cast<long>(surface.size()));
    if (!PotentialClause(it, rest)) return;
    Item* potential = f.w.InsertLateCandidate(it->text, it->start, it->tokenIndex, found.records);
    if (potential == nullptr || potential->detail->record != 4 || potential->length != it->length ||
        potential->group->surface != base) {
        return;
    }
    it->group = potential->group;
    it->detail = potential->detail;
    it->detail->voice = Voice::Potential;
}

// Reads the dictionary word item it in the られ of the ichidan or くる verb stem as the potential of that
// verb, analysed at its place as the analysis reads an ichidan potential (続けられ 계속할 수); false, with
// nothing changed, when the analysis reads no such verb of the same length.
bool ReadAsBasePotential(Flusher& f, Item* it, std::string_view stem) {
    if (stem.empty()) return false;
    const std::string_view base = f.w.arena.Keep(std::string(stem));
    const Lookup found = f.w.DoLookup(base, kModeGeneral);
    Item* potential = f.w.InsertLateCandidate(it->text, it->start, it->tokenIndex, found.records);
    if (potential == nullptr || (potential->detail->record != 0 && potential->detail->record != 4) ||
        potential->length != it->length || potential->group->surface != base) {
        return false;
    }
    // The analysis reads an ichidan られ in record 0 with the endings of its forms; it is the potential
    // only with an ending of the potential (class 54, 3 수) among them.
    if (potential->detail->record == 0) {
        const Group* endings = potential->detail->group;
        if (endings == nullptr ||
            std::ranges::none_of(endings->entries, [](const Entry* e) { return At(e->code, 1) == '4'; })) {
            return false;
        }
    }
    // The voice step runs before selection, so no candidate of the old group is selected yet.
    it->group = potential->group;
    it->detail = potential->detail;
    it->detail->voice = Voice::Potential;
    return true;
}

// Whether surface is a dictionary word in (ら)れ made from a godan verb (知られ 知る), whose (ら)れ
// with an object is the passive; that of an ichidan verb (受け止められ) is as often the potential.
bool GodanPassiveWord(Flusher& f, std::string_view surface) {
    std::string_view base;
    const std::vector<const Record*> verbs = BaseVerbRecords(f, surface, base);
    return !verbs.empty() && At(DefaultRecord(verbs)->partCode, 3) != '7' && !PassiveBaseVerb(f, surface).empty();
}

// Whether the Korean that verb item it selected reads a passive that takes no object: 어지다 yet to be
// written (record 1), a one-word lemma in 지다 or in a noun with 되다 (not the 게 되다 of a
// causative-passive), or one of ko-verb.passive-subject.
bool SubjectOnlyPassive(Flusher& f, const Item* it) {
    const std::string lemma = output::Lemma(it->EntryText(it->selected), f.families);
    // A Korean verb in 지다 takes no 어지다: it is written as it is, an active verb (데리고 사라지다).
    if (it->detail->record == 1 && !it->lexical) return !lemma.ends_with("지다");
    if (it->detail->record != 0) return false;
    constexpr std::string_view kDoeda = "되다";
    // A phrase takes its object with its first verb (데리고 사라지다).
    if (Has(lemma, " ")) return false;
    return lemma.ends_with("지다") ||
           (lemma.ends_with(kDoeda) && lemma.size() > kDoeda.size() && lemma[lemma.size() - kDoeda.size() - 1] != ' ') ||
           dict::InClass(HDTRANS_CLASS("ko-verb.passive-subject"), lemma);
}

// The object of a passive whose Korean takes none is its subject (名前を呼ばれた 이름이 불렸다, 秘密を
// 知られた 비밀이 알려졌다): the を before verb item it in its clause, with no pause, no other particle and
// no verbal noun between, is (이)가, unless a subject が stands before it in the clause (彼が手紙を書かれた), which would
// make two.
// The passive is the reading the voice step decided, or a dictionary word in (ら)れ of a godan verb
// that no signal decided (知られ 알려지다).
void ObjectAsSubject(Flusher& f, Item* it) {
    const bool passive = it->detail->voice == Voice::Passive || it->detail->voice == Voice::Spontaneous ||
                         (it->detail->voice == Voice::None && GodanPassiveWord(f, it->group->surface));
    // The (ら)れ of the auxiliary しまう (姿を隠してしまわれた) is respectful, and its object is the verb's.
    const std::string_view surface = it->group->surface;
    if (!passive || dict::InClass(HDTRANS_CLASS("verb.respectful"), surface) || surface.ends_with("てしま") || surface.ends_with("でしま") ||
        !SubjectOnlyPassive(f, it)) {
        return;
    }
    // The られ of an ichidan verb with an object outside the past and the て form is as often the
    // potential (これなら奴らをやっつけられる), but not that of an act one suffers (刃を突きつけられる 칼날이 들이대어진다).
    const std::string_view rest = From(it->text, it->start + static_cast<long>(surface.size()));
    if (const char k = At(it->Code(it->selected), 2);
        (k == '7' || k == ';' || k == '=') && rest.starts_with(kRare) && !dict::InClass(HDTRANS_CLASS("verb.suffered-act"), surface)) {
        const std::string_view form = From(rest, static_cast<long>(kRare.size()));
        if (!form.starts_with("た") && !form.starts_with("て")) return;
    }
    for (Item* p = it->prev; p != nullptr; p = p->prev) {
        if (p->AfterPause(false) && p->prev != nullptr && p->prev->group->surface == "を") return;
        // A particle or a verbal noun between belongs to a word of its own (解消を前提に結ばれた,
        // 一生を本に囲まれて, ビームを反射するために作られた).
        if (const Entry* e = p->detail->Yougo() ? nullptr : p->group->At(std::max(p->selected, 0));
            e != nullptr && ((e->cls == 'P' && p->group->surface != "を") || GrammarCode(e->gattr, "Hd"))) {
            return;
        }
        if (p->group->surface == "を") {
            for (const Item* q = p->prev; q != nullptr && !ClauseBreak(q); q = q->prev) {
                if (q->group->surface == "が" && q->prev != nullptr && !q->prev->detail->Yougo()) return;
            }
            if (!p->Fixed() && p->selected >= 0 && p->EntryText(p->selected) == "(을)를") {
                p->AssignEntrySurface(p->selected, "(이)가");
            }
            return;
        }
        if (ClauseBreak(p)) return;
    }
}

}  // namespace

void DecideVoice(Flusher& f) {
    std::string spelled;
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!it->detail->Yougo() || it->group->entries.empty()) continue;
        std::string_view stem, rest;
        bool ichidan = false;
        const VoiceForm form = VoiceFormOf(f, it, stem, rest, spelled, ichidan);
        if (form == VoiceForm::None) {
            CausativeEnding(it, false);
            SpelledPotential(f, it);
            continue;
        }
        const bool passive = form == VoiceForm::Godan || (form == VoiceForm::Rare && PassiveReading(f.w, it, rest));
        bool ni = false;
        Item* agent = AnimateAgent(it, stem, ni);
        Voice v = VoiceOf(f, it, form, stem, rest, passive, ichidan, agent);
        const dict::PackRow* packed = PackVoice(f, it, stem, v, ichidan && AtLastBefore(it));
        if (packed != nullptr && !packed->agent.empty()) {
            // The agent phrase of the row's reading: the animate agent the voice step found (に, によって,
            // により), else the nearest から after an animate noun in the verb's clause, not a quote's.
            Item* p = agent;
            for (Item* q = it->prev; p == nullptr && q != nullptr && !ClauseBreak(q); q = q->prev) {
                const Item* a = q->prev;
                const Item* n = q->next;
                if (q->group->surface == "から" && a != nullptr && !a->detail->Yougo() &&
                    Animate(a->Attr(std::max(a->selected, 0))) &&
                    (n == nullptr || !dict::InClass(HDTRANS_CLASS("particle.quote"), n->group->surface)))
                    p = q;
            }
            // A row that names the agent's class in dat= found it in the nearest に of the clause, when the
            // noun has no animate code (ネコに逃げられた, 蝉に鳴かれて: the frame classes said who it is).
            const bool dat = std::any_of(packed->atoms.begin(), packed->atoms.end(), [](const dict::PackAtom& a) { return a.slot == "dat"; });
            for (Item* q = it->prev; dat && p == nullptr && q != nullptr && !ClauseBreak(q); q = q->prev) {
                if (q->group->surface == "に" && q->prev != nullptr && !q->prev->detail->Yougo()) p = q;
            }
            if (p != nullptr && !p->Fixed()) {
                it->packAgent = p;
                it->packAgentText = packed->agent;
            }
        }
        if (packed != nullptr && (v == Voice::None || !packed->lexeme.empty())) {
            // A pack row reads the verb in the active, or as the Korean verb it names (docs/packs.md):
            // the verb it is made from, no passive, potential or respectful form written.
            if (form == VoiceForm::Lexical || form == VoiceForm::Shorter) ReadAsBaseVerb(f, it, spelled);
            it->detail->record = 0;
            it->detail->voice = v;
            for (Entry* e : it->group->entries) {
                if (e->gattr.ends_with("Pi") || e->gattr.ends_with("Ka")) e->gattr.resize(e->gattr.size() - 2);
            }
            if (!packed->lexeme.empty()) {
                it->lexical = true;
                it->packLexeme = packed->lexeme;
                // A respectful reading writes its Korean verb with -시- (respectful:오다 오셨다).
                if (v == Voice::Respectful) {
                    if (std::string honorific = HonorificTarget(f, packed->lexeme); !honorific.empty()) it->packLexeme = honorific;
                }
                for (int slot = 0; slot < static_cast<int>(it->group->entries.size()); slot++) {
                    if (At(it->Code(slot), 0) == '4') it->AssignEntrySurface(slot, it->packLexeme, {Provenance::Pack, packed->global});
                }
            }
            continue;
        }
        if (it->detail->record == 5 && it->detail->syntheticCausative) {
            it->detail->voice = v == Voice::Potential ? Voice::Potential : Voice::Passive;
            if (CausativeEnding(it, v == Voice::Potential)) it->detail->record = 2;
            if (v == Voice::Potential) it->AppendRuleCandidateMarker("Ka");
            continue;
        }
        it->detail->voice = v;
        const bool passiveVoice = v == Voice::Passive || v == Voice::Spontaneous;
        // The candidates of a word no rule may change (a user's word) stay as they are.
        const bool own = it->Fixed();
        // A passive in a condition with its object and no agent whose Korean has no passive word
        // of its own (a dictionary word no signal decides reads the passive of its candidates) is
        // left to the analysed passive, which condition-active writes in the active (服を着られたら
        // 옷을 입으면, 正体を知られても 정체를 알아도).
        const bool doerLeftOut = (passiveVoice || (form == VoiceForm::Lexical && v == Voice::None)) && !own &&
                                 agent == nullptr && ConditionWithObject(it, rest) && !PassiveRoleInSentence(it);
        it->detail->doerLeftOut = doerLeftOut;
        if (form == VoiceForm::Lexical) {
            // A word whose candidates all read the potential is read as the passive of the verb it is
            // made from when that verb takes an object (調べられた 조사되었다); one with no candidate in
            // the potential is read as the potential of that verb (続けられなかった 계속할 수 없었다).
            if (!own && v == Voice::Potential) {
                if (PlainPotentialCandidate(f, it) || !ReadAsBasePotential(f, it, stem)) KeepVoiceCandidates(f, it, v);
            } else if (!own && v != Voice::None && !KeepVoiceCandidates(f, it, v) && passiveVoice &&
                BaseTakesObject(f, spelled) && ReadAsBaseVerb(f, it, spelled)) {
                WriteLexicalPassive(f, it);
            } else if (doerLeftOut && WordlessPassive(f, it)) {
                ReadAsBaseVerb(f, it, spelled);
            }
        } else if (form == VoiceForm::Shorter) {
            if (!own && passiveVoice && ReadAsBaseVerb(f, it, spelled)) WriteLexicalPassive(f, it);
        } else if (passiveVoice || (v == Voice::Respectful && passive)) {
            if (form == VoiceForm::Rare) {
                it->detail->record = 1;
                for (Entry* e : it->group->entries) {
                    if (e->gattr.ends_with("Ka")) e->gattr = e->gattr.substr(0, e->gattr.size() - 2) + "Pi";
                }
            }
            // A passive with a person before に and an object is that person's act (voice-agent,
            // GRM-2): no Korean passive word is written for it (弟にケーキを食べられた 남동생이
            // 케이크를 먹었다, not 먹혔다).
            if (passiveVoice && !(agent != nullptr && ni && ActedObjectBefore(it)) &&
                !(doerLeftOut && !OwnPassiveLemma(it->group->surface) && !SayPassiveApplies(it))) {
                WriteLexicalPassive(f, it);
            }
        }
        // The agent of a passive after a person or an animal is 에게 (猫に引っかかれた 고양이에게).
        if (passiveVoice && agent != nullptr && ni && !agent->Fixed()) {
            std::vector<Entry*> kept;
            for (Entry* e : agent->group->entries) {
                if (e->dst == kKoAgent) kept.push_back(e);
            }
            if (!kept.empty()) agent->group->entries = std::move(kept);
        }
    }
}

void OwnPassives(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!it->detail->Yougo() || it->detail->record != 1 || it->lexical || it->selected < 0) continue;
        const std::string passive = KoreanPassiveLemma(output::Lemma(it->EntryText(it->selected), f.families));
        if (passive.empty()) {
            // Without a Korean passive word Korean says such a passive in the active (服を着られたら
            // 옷을 입으면), not with 어지다 and an object.
            if (it->detail->doerLeftOut) it->detail->record = 0;
            continue;
        }
        // A passive in 이다 is a plain verb, not the copula.
        output::Conjugated c = output::Conjugating(passive, '&', passive.ends_with("이다") ? "규칙" : "", f.families);
        if (!c.error.empty()) continue;
        it->detail->record = 0;
        it->lexical = true;
        it->AssignEntrySurface(it->selected, c.target);
    }
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (it->detail->Yougo() && it->selected >= 0) ObjectAsSubject(f, it);
    }
}

std::string PassiveBaseVerb(Flusher& f, std::string_view surface) {
    bool transitive = false;
    std::string plain;
    BaseVerbTarget(f, surface, transitive, plain);
    return plain;
}

void RespectfulPassive(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!it->detail->Yougo() || it->group->entries.empty() || it->selected < 0 || it->lexical) continue;
        const std::string_view surface = it->group->surface;
        const int record = it->detail->record;
        if (record == 1 && surface.ends_with("にな")) {
            // なられ has no passive: お休みになられる is お休みになる said with more respect.
            it->detail->record = 0;
            if (it->EntryText(it->selected).ends_with("&AE@")) continue;
            const std::string target = HonorificTarget(f, it->EntryText(it->selected));
            if (!target.empty()) it->AssignEntrySurface(it->selected, target);
            continue;
        }
        const bool respectful = it->detail->voice == Voice::Respectful;
        if (respectful && (record == 1 || record == 4)) {
            if (HonorificProgressive(f, it)) {
                it->detail->record = 0;
                continue;
            }
            const int count = static_cast<int>(it->group->entries.size());
            std::vector<std::string> targets(static_cast<std::size_t>(count));
            bool ok = true;
            for (int slot = 0; slot < count && ok; slot++) {
                targets[static_cast<std::size_t>(slot)] = HonorificTarget(f, it->EntryText(slot));
                ok = !targets[static_cast<std::size_t>(slot)].empty();
            }
            if (!ok) continue;
            it->detail->record = 0;
            it->lexical = true;
            for (int slot = 0; slot < count; slot++) it->AssignEntrySurface(slot, targets[static_cast<std::size_t>(slot)]);
            continue;
        }
        // A (ら)れ word or a respectful verb (verb.respectful) read as an honorific already (読まれ
        // 읽으시다, 入院され 입원하시다, 仰 말씀하시다) before the auxiliary いる is the plain verb with
        // 고 and the honorific of いる.
        const bool stemRe = surface.ends_with("れ");
        if (record == 0 && it->EntryText(it->selected).ends_with(kHonorificMarker)) {
            if (!stemRe && !dict::InClass(HDTRANS_CLASS("verb.respectful"), surface)) continue;
            const std::string plain = PlainOfHonorific(f, surface, it->EntryText(it->selected));
            if (!plain.empty() && HonorificProgressive(f, it)) it->AssignEntrySurface(it->selected, plain);
            if (respectful) ObjectAgain(it);
            continue;
        }
        // A word written as a passive or potential stem (され, 来られ, 書かれ): its honorific
        // candidate, or the honorific of the verb it is made from.
        if (!respectful || record != 0 || !stemRe) continue;
        // 言われ read as 듣다 (言われた通り 들은 대로) is the respectful 言う, 말씀하시다 (陛下が言われた
        // こと 말씀하신 것).
        if (surface == kIware && ItemLemma(f, it, it->selected) == "듣다") {
            if (const std::string target = HonorificTarget(f, "말&AV@"); !target.empty()) {
                it->AssignEntrySurface(it->selected, target);
            }
            continue;
        }
        // Only a passive or potential Korean (ko-verb.voice-end), not a verb of its own (生まれ 태어나다).
        const std::string chosen = ItemLemma(f, it, it->selected);
        if (dict::EndsWithMember(HDTRANS_CLASS("ko-verb.voice-end"), chosen) == 0) {
            continue;
        }
        const int count = static_cast<int>(it->group->entries.size());
        int honorific = -1;
        for (int slot = 0; slot < count && honorific < 0; slot++) {
            if (it->EntryText(slot).ends_with("&AE@")) honorific = slot;
        }
        if (honorific >= 0) {
            it->SelectCandidate(honorific, {Provenance::Rewrite});
            // Before いる it is the plain verb with 고 and 계시다 (読まれてる 읽고 계신다).
            if (const std::string plain = PlainOfHonorific(f, surface, it->EntryText(honorific));
                !plain.empty() && HonorificProgressive(f, it)) {
                it->AssignEntrySurface(honorific, plain);
            }
            ObjectAgain(it);
            continue;
        }
        bool transitive = false;
        std::string plain;
        const std::string target = BaseVerbTarget(f, surface, transitive, plain);
        if (target.empty()) continue;
        // The state of the passive (gram Dx, 書かれている 쓰여 있다) is no state of the active.
        if (Entry* e = it->group->At(it->selected); e != nullptr) DropGrammarCode(e->gattr, "Dx");
        it->AssignEntrySurface(it->selected, HonorificProgressive(f, it) ? plain : target);
    }
}

namespace {

// Whether stem is a result verb of verb.result-state, or a compound or phrase that ends in one of
// two or more characters that starts with a kanji (根性が曲が 曲が, 折れ曲が 曲が); a single kanji
// matches only itself (目立 is no 立). 掛か hangs only after the place に (壁に掛か, 罠に掛か):
// after a verb かかる begins, approaches or assaults (取り掛かる, 差し掛かる, 襲い掛かる) and after
// が it takes time or comes as a call (時間が掛かる), none of them a state; the compounds that
// are one (引っ掛かる, 寄り掛かる) are listed.
bool ResultVerbStem(std::string_view stem) {
    // 見惚れる is gazing, not having fallen for someone.
    static constexpr std::string_view kActions[] = {"見惚れ", "見とれ"};
    constexpr std::string_view kHang = "掛か";
    if (dict::InClass(HDTRANS_CLASS("verb.result-state"), stem)) return true;
    if (InSet(kActions, stem)) return false;
    for (const std::string_view v : dict::ClassMembers(HDTRANS_CLASS("verb.result-state"))) {
        if (stem.size() > v.size() && stem.ends_with(v) && text::RuneCount(v) >= 2 && text::IsKanji(text::DecodeRune(v).cp) &&
            (v != kHang || stem.substr(0, stem.size() - v.size()).ends_with("に"))) {
            return true;
        }
    }
    return false;
}

std::string ExistentialToVerb(Flusher& f, std::string_view rest);
bool PassiveStem(std::string_view stem);

// The past of a verb ending written for the existential 있 (A니까 → 5으니까, 0 → 8,
// 0 것 같다 → 8 것 같다, 0데 → 5는데); "" for an ending it does not cover.
std::string PastOfVerbEnding(std::string_view ending) {
    if (ending.empty()) return {};
    const std::string after(ending.substr(1));
    switch (ending[0]) {
        case '0': return after.empty() || after.starts_with(" ") ? "8" + after : "5는" + after;
        case '1':
        case '4':
        case '5': return "5" + after;
        case '2':
        case 'A': return "5으" + after;
        case '3': return "5을" + after;
        case '6': return "5어" + after;
        case '7': return "5습" + after;
        case '8': return "8" + after;
        default: return {};
    }
}

// The ending with 고 있다 of a contracted ている that explains or guesses, which e gives as the plain present (何やってんだ 뭐 하는 거야,
// 寝てんだろうな 자겠지); "" for any other ending (寝るんだ) and for a verb whose ている is the plain present (Xj: 気に入ってんだ 마음에 드는 거야).
std::string OngoingEnding(const Item* it, const Entry& e) {
    const std::string_view te = it->DirectSurface();
    if (e.code != "570" || (!te.starts_with("ん") && !te.starts_with("るん")) || GrammarCode(it->GAttr(it->selected), "Xj")) return {};
    if (e.dst.starts_with("0 거") || e.dst.starts_with("0 것")) return "1고 있는" + e.dst.substr(1);
    if (e.dst.starts_with("1겠지")) return "1고 있" + e.dst.substr(1);
    return {};
}

// Whether an adverb of gradual change stands before it in its sentence.
bool GradualBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        if (dict::StartsWithMember(HDTRANS_CLASS("adverb.gradual"), p->group->surface) > 0) return true;
    }
    return false;
}

// Whether verb item v is an auxiliary after the て form of the verb before it (近づいて来る).
bool AfterTeForm(const Item* v) {
    const Item* p = v->prev;
    return p != nullptr && p->tokenIndex == v->tokenIndex && p->detail->Yougo() &&
           (p->DirectSurface().ends_with(kJaTe) || p->DirectSurface().ends_with(kJaDe));
}

// Whether the て form before the auxiliary 来る, item v, is a move that ends where the speaker
// is (帰ってきている 돌아와 있다, 転属してきている 전속해 와 있다): a verb of verb.arrival-te or a
// verbal noun of noun.arrival-suru with its する. An approach or a change (近づいてきている,
// 寒くなってきている) is none.
bool ArrivalBefore(const Item* v) {
    const Item* p = v->prev;
    if (p == nullptr || p->selected < 0) return false;
    if (dict::InClass(HDTRANS_CLASS("verb.arrival-te"), p->group->surface)) return true;
    const Item* noun = p->prev;
    return p->EntryText(p->selected) == "&AV@" && noun != nullptr && noun->tokenIndex == p->tokenIndex &&
           dict::InClass(HDTRANS_CLASS("noun.arrival-suru"), noun->group->surface);
}

// Whether a noun of noun.coming-flow is the subject of 来る, item v: right before it or before
// its が, は or も.
bool FlowBefore(const Item* v) {
    const Item* p = v->prev;
    if (p != nullptr && (p->group->surface == "が" || p->group->surface == "は" || p->group->surface == "も")) p = p->prev;
    return p != nullptr && dict::InClass(HDTRANS_CLASS("noun.coming-flow"), p->group->surface);
}

// The verb in its 連用形 (the bare stem or its one i-row kana) that an unlisted 込む, item n,
// follows in the same token (詰め込む, 惚れ込んでいる); nullptr when n is no such 込む.
Item* InwardVerb(Item* n) {
    Item* it = n->prev;
    if (it == nullptr || n->tokenIndex != it->tokenIndex || n->selected < 0 || n->DirectIndex() < 0 ||
        n->detail->cls != kDetailVerb) {
        return nullptr;
    }
    const std::string_view surface = n->group->surface;
    if (surface != "込" && !(surface == "こ" && At(n->Code(n->selected), 2) == '5')) return nullptr;
    if (it->selected < 0 || it->DirectIndex() < 0 || it->detail->cls != kDetailVerb) return nullptr;
    const std::string_view stem = it->DirectSurface();
    constexpr std::string_view kIRow = "いきしちにひみりぎじび";
    if (!stem.empty() && (text::RuneCount(stem) != 1 || kIRow.find(stem) == std::string_view::npos)) return nullptr;
    return it;
}

// Whether verb item it is an honorific before the いる of its て form: its Korean is an honorific
// (돌아가&AE@), or the いる is 계시다, in the auxiliary after it or in its ending (来られてる 1고
// 계신다).
bool HonorificAspect(Flusher& f, const Item* it) {
    if (it->selected >= 0 && it->EntryText(it->selected).ends_with(kHonorificMarker)) return true;
    const std::string honorific = HonorificExistence(f);
    if (const Item* n = it->After(); n != nullptr && n->selected >= 0 && n->detail->Yougo() && n->EntryText(n->selected) == honorific) {
        return true;
    }
    if (honorific.size() <= kHonorificMarker.size() || it->DirectIndex() < 0) return false;
    const std::string ending = std::string(kProgressiveHead) + honorific.substr(0, honorific.size() - kHonorificMarker.size());
    return it->DirectText(it->DirectIndex()).starts_with(ending);
}

// Whether a word of adverb.destination-state stands before verb item v in its sentence, past a comma but not past
// another predicate (彼は今、東京に行っている, すでに東京に行っていた, どこに行っているの).
bool StateCueBefore(const Item* v) {
    for (const Item* p = v->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s.empty() || s == "。" || s == "「" || s == "」" || s == "！" || s == "？") return false;
        // A word of state marked as the topic with は sets that time against another (今は大学に行っている 다니고
        // 있다), no state.
        if (dict::InClass(HDTRANS_CLASS("adverb.destination-state"), s) && !(p->next != nullptr && p->next->group->surface == "は")) {
            return true;
        }
        if (p->detail->Yougo()) return false;  // another predicate begins a clause of its own
    }
    return false;
}

// Whether the いる after verb item it, or its own contracted てる, ends in the explanatory ん or の of a past or present
// (行っていたんだ, 行ってたんです, 行っているのよ).
bool ExplanatoryIru(const Item* it) {
    if (it->start < 0 || static_cast<std::size_t>(it->start) > it->text.size()) return false;
    std::string_view rest = std::string_view(it->text).substr(static_cast<std::size_t>(it->start));
    // The いる of the verb: its て, then い or nothing (行っていたんだ, 行ってたんです), then the ending.
    const std::size_t te = rest.find("て");
    if (te == std::string_view::npos || te > 6) return false;
    rest.remove_prefix(te + std::string_view("て").size());
    if (rest.starts_with("い")) rest.remove_prefix(std::string_view("い").size());
    for (const std::string_view head : {"たん", "たの", "るん", "るの"}) {
        if (rest.starts_with(head)) return true;
    }
    return false;
}

// Whether a word of adverb.frequency (何度も, 三回, 毎週末, ずっと), or a word of noun.period-topic before the particle
// は (小学生の頃は, 昔は), stands before verb item v in its sentence.
bool PeriodCueBefore(const Item* v) {
    for (const Item* p = v->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s.empty() || s == "。" || s == "「" || s == "」" || s == "！" || s == "？") return false;
        if (dict::InClass(HDTRANS_CLASS("adverb.frequency"), s)) return true;
        if (const Item* n = p->next; n != nullptr && n->group->surface == "は" && dict::InClass(HDTRANS_CLASS("noun.period-topic"), s)) {
            return true;
        }
        if (p->detail->Yougo()) return false;
    }
    return false;
}

// Whether a word of adverb.habit stands before verb item v in its clause (毎日学校に行っている).
bool HabitBefore(const Item* v) {
    for (const Item* p = v->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s.empty() || s == "、" || s == "。" || s == "「" || s == "」" || s == "！" || s == "？" || s == ",") return false;
        if (dict::InClass(HDTRANS_CLASS("adverb.habit"), s)) return true;
        if (p->detail->Yougo()) return false;  // another predicate begins a clause of its own
    }
    return false;
}

// The もう, 既に, すでに, とっくに or もはや that stands before verb item v in its clause, or null.
Item* AlreadyBefore(Item* v) {
    static constexpr std::string_view kAlready[] = {"もう", "既に", "すでに", "とっくに", "もはや"};
    for (Item* p = v->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s.empty() || s == "、" || s == "。" || s == "「" || s == "」" || s == "！" || s == "？" || s == ",") return nullptr;
        if (InSet(kAlready, s)) return p;
        if (p->detail->Yougo()) return nullptr;  // another predicate begins a clause of its own
    }
    return nullptr;
}

}  // namespace

namespace {
// LEX-5017: whether the している of a change, item suru after item noun, is the change going on: an adverb of
// gradual change or of this very moment in the clause (徐々に劣化している, 今まさに沈没している) or a noun of the
// midst after it (崩壊している最中, 沈没しているところ).
bool OngoingChange(const Item* noun, const Item* suru) {
    for (const Item* p = noun->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
        if (dict::StartsWithMember(HDTRANS_CLASS("adverb.gradual"), p->group->surface) > 0 ||
            dict::InClass(HDTRANS_CLASS("adverb.this-moment"), p->group->surface))
            return true;
        if (p->detail->Yougo()) break;
    }
    if (dict::EndsWithMember(HDTRANS_CLASS("noun.midst"), suru->DirectSurface()) > 0) return true;
    const Item* n = suru->After();
    return n != nullptr && n->group != nullptr && dict::InClass(HDTRANS_CLASS("noun.midst"), n->group->surface);
}
}  // namespace

void ResultState(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        // LEX-5017: the している of a verbal noun of a change that leaves a state (noun.result-suru-state: 全壊, 倒壊,
        // 浸水) is the state, 되어 있다 (全壊していた 완파되어 있었다), not 하고 있다, and before a noun the change done, 된
        // (全壊している家 완파된 집); the plain する of one whose Korean takes 되다 alone (noun.result-suru-become) is
        // 되다 too (全壊した 완파되었다, 全壊した家 완파된 집; 停止します 정지합니다 stays). A noun whose
        // Korean is a 하다 verb of its own (noun.result-suru-state-ha: 沈没, 腐敗) is 해 있다 (沈没している 침몰해 있다).
        // With an object in its clause (道路を封鎖している) the する is done to it, as written.
        const Item* noun = it->prev != nullptr && it->prev->group != nullptr && !it->prev->detail->Yougo() ? it->prev : nullptr;
        const bool resultNoun = noun != nullptr && dict::InClass(HDTRANS_CLASS("noun.result-suru-state"), noun->group->surface);
        const bool resultNounHa = noun != nullptr && dict::InClass(HDTRANS_CLASS("noun.result-suru-state-ha"), noun->group->surface);
        const bool becomes = noun != nullptr && dict::InClass(HDTRANS_CLASS("noun.result-suru-become"), noun->group->surface);
        const auto objectBefore = [&] {
            for (const Item* p = noun->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
                if (p->group->surface == "を") return true;
                if (p->detail->Yougo()) break;
            }
            return false;
        };
        const std::string_view suru = it->group->surface;
        // A change still going on keeps 하고 있다, 되고 있다: an adverb of gradual change or of this very moment in the
        // clause (徐々に劣化している, 今まさに沈没している) or a noun of the midst after it (崩壊している最中, 沈没しているところ).
        // A noun one does to a thing (noun.result-suru-transitive: 封鎖, 閉鎖, 停止, 凍結) is a state only with a が
        // subject that is no agent (道路が封鎖している); alone, after an agent or with an object it is done (封鎖している
        // 봉쇄하고 있다, 警察が封鎖している 경찰이 봉쇄하고 있다). Either way the する of noun.result-suru-become is 하다 again.
        const auto ongoing = [&] { return OngoingChange(noun, it); };
        // a が subject that is not a person or an organization (道路が封鎖している; 警察が封鎖している is done)
        const auto doneTo = [&] {
            if (!dict::InClass(HDTRANS_CLASS("noun.result-suru-transitive"), noun->group->surface)) return false;
            for (const Item* p = noun->prev; p != nullptr && !ClauseBreak(p); p = p->prev) {
                if (p->group->surface == "が" && p->prev != nullptr && p->prev->group != nullptr) {
                    const Item* subject = p->prev;
                    return Person(subject->Attr(std::max(subject->selected, 0))) ||
                           dict::EndsWithMember(HDTRANS_CLASS("noun.organization"), subject->group->surface) > 0 ||
                           dict::EndsWithMember(HDTRANS_CLASS("noun.public-body"), subject->group->surface) > 0;
                }
                if (p->detail->Yougo()) break;
            }
            return true;
        };
        if ((resultNoun || resultNounHa) && (suru == "する" || suru.starts_with("し")) && it->selected >= 0) {
            const bool done = objectBefore() || doneTo();
            if (done || ongoing()) {
                const std::string_view t = it->EntryText(it->selected);
                if (!done && becomes && t.starts_with("하고 ") && (suru.starts_with("してい") || suru.starts_with("してお")))
                    it->AssignEntrySurface(it->selected, "되고 " + std::string(t.substr(std::string_view("하고 ").size())));
                else if ((done || !becomes) && t == "&C6@")
                    it->AssignEntrySurface(it->selected, "&AV@");
                continue;
            }
        }
        if ((resultNoun || resultNounHa) && it->selected >= 0 && (suru == "する" || suru.starts_with("し")) && !objectBefore()) {
            const std::string t(it->EntryText(it->selected));
            const Entry* e = it->DirectIndex() >= 0 ? it->DirectEntry(it->DirectIndex()) : nullptr;
            const std::string_view going = "하고 ", plain = "하지 ";
            const bool aspect = suru.starts_with("してい") || suru.starts_with("してお");
            if (aspect && resultNoun && t == "하고 &HN@" && e != nullptr && e->dst == "0") {
                // written whole, as a marker after a noun with no 하다 code stands apart (붕괴 된)
                it->AssignEntrySurface(it->selected, "된    ");
                it->AssignDirectSlot(it->DirectIndex(), "");
                continue;
            }
            if (aspect && t.starts_with(going)) {
                it->AssignEntrySurface(it->selected, (resultNoun ? "되어 " : "해 ") + t.substr(going.size()));
                continue;
            }
            if (becomes && t == "&AV@") it->AssignEntrySurface(it->selected, "&C6@");
            else if (becomes && t.starts_with(plain)) it->AssignEntrySurface(it->selected, "되지 " + t.substr(plain.size()));
        }
        if (!it->detail->Yougo() || it->DirectIndex() < 0) continue;
        // An unlisted 込む holds the ending of the verb before it, which decides (惚れ込んでいる
        // 반해 있다); InwardAuxiliary moves the ending onto that verb later.
        const Item* v = InwardVerb(it);
        if (v == nullptr) v = it;
        const std::string_view stem = v->group->surface;
        const char c1 = At(v->Code(v->selected), 1);
        const bool object = c1 >= '3' && c1 <= '6';
        if ((stem == "な" || stem == "にな" || stem.ends_with("くな")) && GradualBefore(v)) continue;
        if (stem == "にな" && v->prev != nullptr && dict::InClass(HDTRANS_CLASS("noun.ongoing-ninaru"), v->prev->group->surface)) {
            continue;
        }
        const bool nounPassive =
            stem == "され" && v->prev != nullptr && dict::InClass(HDTRANS_CLASS("noun.result-sareru"), v->prev->group->surface);
        // A られ word of a kanji verb read as an honorific (亡くなられている, 倒れられている) has the
        // aspect of its verb; the なる of お慕いになられる is the respectful form.
        std::string_view verb = stem;
        if (v->detail->record == 0 && stem.size() > kRare.size() && stem.ends_with(kRare) &&
            text::IsKanji(text::DecodeRune(stem).cp) && HonorificAspect(f, it)) {
            verb.remove_suffix(kRare.size());
        }
        // 来る written in kana after a noun or a particle (手紙きてる 편지 와 있어); after a verb
        // or a て form it is the auxiliary (練習してきている 연습해 오고 있다, 違ってきている).
        if (verb == "き" && v->selected >= 0 && v->EntryText(v->selected) == "&AH@") {
            const Item* p = v->prev;
            const bool afterTe = p != nullptr && p->selected >= 0 &&
                                 (p->group->surface.ends_with("て") ||
                                  (p->group->surface.ends_with("で") && At(p->Code(p->selected), 0) != '2'));
            if (ArrivalBefore(v) || (!afterTe && (p == nullptr || p->selected < 0 || At(p->Code(p->selected), 0) != '4'))) {
                verb = "来";
            }
        }
        // The irregular 来る with the contracted てるぞ takes the aspect of 来ている, the stem 来 (校門に
        // 来てるぞ 와 있어); 来てる alone stays the act going on (横から来てるよ 오고 있어).
        if (verb == "来る" && v == it && v->selected >= 0 && v->EntryText(v->selected) == "&AH@" && it->DirectSurface().ends_with("るぞ")) {
            verb = "来";
        }
        // What keeps coming, as wind or waves, comes on (いい風きてる 좋은 바람 오고 있어).
        if (verb == "来" && FlowBefore(v)) continue;
        // 来る and 帰る after もう, 既に or とっくに in their clause have come or gone already: the past (もう来てる
        // もう 왔어, 彼はもう帰ってる 벌써 돌아갔어; spec GRM-21), not the act going on.
        Item* alreadyWord = v->detail->record == 0 ? AlreadyBefore(const_cast<Item*>(v)) : nullptr;
        const bool already = (verb == "来" || verb == "来る" || verb == "帰") && alreadyWord != nullptr;
        // What a thing is made of in で (愛情でできている) is no change that came to pass.
        const bool madeOf = (verb == "でき" || verb == "出来") && v->prev != nullptr && v->prev->group->surface.ends_with("で");
        // The する of a verbal noun of a change done once (noun.result-suru-past) is the state it left, the
        // past (もう結婚してる 벌써 결혼했어; spec LEX-4766), not the act going on.
        const bool nounPast = (verb == "する" || verb == "し") && v->detail->record == 0 && v->prev != nullptr && v->prev->group != nullptr &&
                              dict::InClass(HDTRANS_CLASS("noun.result-suru-past"), v->prev->group->surface);
        const bool past = already || nounPast ||
                          (!madeOf && v->detail->record == 0 && !v->lexical && dict::InClass(HDTRANS_CLASS("verb.result-state-past"), verb));
        // the same noun read as a する verb of its own (半壊 반파&AV@): 반파되어 있다
        const bool ownNoun = v == it && v->detail->record == 0 && it->selected >= 0 &&
                             dict::InClass(HDTRANS_CLASS("noun.result-suru-state"), verb) &&
                             (it->EntryText(it->selected).ends_with("&AV@") || it->EntryText(it->selected).ends_with("&C6@"));
        // going on (だんだん麻痺している) it is no state, though one of noun.result-suru-become is still 되다 (마비되고 있다)
        const bool ownOngoing = ownNoun && OngoingChange(it, it->After() != nullptr ? it->After() : it);
        const bool ownNounVerb = ownNoun && !ownOngoing;
        if ((ownNounVerb || (ownOngoing && dict::InClass(HDTRANS_CLASS("noun.result-suru-become"), verb))) &&
            it->EntryText(it->selected).ends_with("&AV@")) {
            const std::string_view t = it->EntryText(it->selected);
            it->AssignEntrySurface(it->selected, std::string(t.substr(0, t.size() - std::string_view("&AV@").size())) + "&C6@");
        }
        // before a noun the change done, 된 (全壊している家 완파된 집)
        if (ownNounVerb && it->DirectIndex() >= 0 && it->DirectEntry(it->DirectIndex()) != nullptr &&
            it->DirectEntry(it->DirectIndex())->dst == "1고") {
            Item* n = it->After();
            const Entry* ne = n != nullptr && n->selected >= 0 && n->DirectIndex() >= 0 ? n->DirectEntry(n->DirectIndex()) : nullptr;
            if (ne != nullptr && n->group->surface == "い" && n->EntryText(n->selected) == "&HN@" && ne->dst == "0") {
                it->AssignDirectSlot(it->DirectIndex(), "8");
                n->AssignEntrySurface(n->selected, "    ");
                n->AssignDirectSlot(n->DirectIndex(), "");
                continue;
            }
        }
        const bool nounState = ((verb == "する" || verb == "し") && v == it && v->detail->record == 0 && resultNoun) || ownNounVerb;
        // A verb of going after a place, a noun in に or へ, has gone there (spec LEX-5655): in the explanatory ていたんだ,
        // ていたのだ, ていたんです or ていたのよ unless a word of habit or of a period (昔は, 毎週, 三回) or a place one attends
        // (学校, 会社) makes it the going done again (トイレに行っていたんだ 화장실에 가 있던 거야, 小学生の頃は学校に
        // 行っていたんだ 가고 있던 거야); in a plain ている or ていた only with a word of state (すでに東京に行っていた 가 있었다,
        // 今どこに行っているの), the going or attending otherwise (学校に行っていた 가고 있었다). A word of habit keeps the going
        // in both (毎日学校に行っている).
        bool destination = false;
        if (v->detail->record == 0 && !v->lexical && dict::InClass(HDTRANS_CLASS("verb.destination-state"), verb) &&
            v->prev != nullptr && (v->prev->group->surface == "に" || v->prev->group->surface == "へ") && v->prev->prev != nullptr &&
            v->prev->prev->selected >= 0 && At(v->prev->prev->Code(v->prev->prev->selected), 0) == '1' && !HabitBefore(v)) {
            destination = ExplanatoryIru(it) ? !PeriodCueBefore(v) &&
                                                   !dict::InClass(HDTRANS_CLASS("noun.attended-place"), v->prev->prev->group->surface)
                                             : StateCueBefore(v);
        }
        const bool state = past || nounState || destination || (v->detail->record == 0 && !v->lexical && (ResultVerbStem(verb) || nounPassive) && !object) ||
                           ((v->detail->record == 1 || v->lexical) && dict::InClass(HDTRANS_CLASS("verb.result-passive"), stem)) ||
                           (v->detail->record <= 1 && GrammarCode(v->GAttr(v->selected), "Dx") &&
                            !v->EntryText(v->selected).ends_with("&HN@"));
        if (!state) continue;
        // A verb that is also a て auxiliary (来る) is a change or approach after a て form
        // (近づいて来られている 가까워져 오고 계신다), no state of its own, unless the move ends
        // here (ArrivalBefore).
        if (dict::InClass(HDTRANS_CLASS("aux.te-start"), verb) && AfterTeForm(v) && !ArrivalBefore(v)) continue;
        Entry* e = it->DirectEntry(it->DirectIndex());
        if (e == nullptr) continue;
        // The contracted てるの of a question, read 6 for an act going on (何してるの？ 뭐해?), is the past of a change
        // done as its てる is (結婚してるの？ 결혼했어?, もう来てんの？ 벌써 왔어?; spec LEX-5052).
        if (past && e->dst == "6" && (it->DirectSurface().ends_with("るの") || it->DirectSurface().ends_with("んの"))) {
            it->AssignDirectSlot(it->DirectIndex(), "1고 있어");
            e = it->DirectEntry(it->DirectIndex());
            if (e == nullptr) continue;
        }
        const bool ownExistence = it->selected >= 0 && it->EntryText(it->selected).ends_with("&HN@");
        const bool potential = (verb == "でき" || verb == "出来") && ownExistence;
        // A state keeps its 있다 in a contraction that explains (財布が落ちてんだ 떨어져 있는 거야). A passive, a move in てくる and what is
        // done again and again (毎日生きてんだ) may as well be going on, and a row with an 있다 of its own needs no other.
        std::string lemma = OngoingEnding(it, *e);
        if (lemma.empty() || v->detail->record != 0 || ownExistence != potential || PassiveStem(stem) || AfterTeForm(v) || stem.ends_with(kJaTe) ||
            HabitBefore(v)) {
            lemma = output::Lemma(e->dst, f.families);
        }
        if (!lemma.starts_with("1고")) continue;
        const std::string_view rest = std::string_view(lemma).substr(std::string_view("1고").size());
        // the honoured ている of a finished change (結婚してはる 결혼하고 계시다) keeps its 계시다
        if (nounPast && !already && rest.find("계시") != std::string_view::npos) continue;
        // できる read as the potential (할 수 있다) after a noun of getting ready (noun.ready-dekiru) is the
        // readiness that is there, 다 되다 (準備できてる 준비 다 됐어; spec GRM-21); after another noun or verb it
        // stays the ability (集中できてる 집중할 수 있다).
        if (potential) {
            if (v != it || v->prev == nullptr || !dict::InClass(HDTRANS_CLASS("noun.ready-dekiru"), v->prev->group->surface) ||
                !rest.starts_with(" 있")) {
                continue;
            }
            it->AssignEntrySurface(it->selected, " 다 &C6@");
        }
        // A guess after it (来てるかもしれない 와 있을지도) keeps the state rather than the past.
        const Item* n1 = it->After();
        const Item* n2 = n1 != nullptr ? n1->After() : nullptr;
        const bool guess = n1 != nullptr && n2 != nullptr && (n1->group->surface == "も" || n1->group->surface == "かも") &&
                           (n2->group->surface.starts_with("しれ") || n2->group->surface.starts_with("知れ"));
        if (past && rest.starts_with(" 있") && !(already && guess)) {
            if (const std::string ending = PastOfVerbEnding(ExistentialToVerb(f, rest.substr(1))); !ending.empty()) {
                it->AssignDirectSlot(it->DirectIndex(), ending);
                // もう before the past result is already, 벌써 (もうみんな来てる 벌써 다 왔어), not 이제.
                if (alreadyWord != nullptr && alreadyWord->group->surface == "もう" && alreadyWord->selected >= 0 &&
                    alreadyWord->EntryText(alreadyWord->selected) == "이제") {
                    alreadyWord->AssignEntrySurface(alreadyWord->selected, "벌써");
                }
                continue;
            }
        }
        if (Item* n = it->After(); past && rest.empty() && n != nullptr && n->group->surface == "い" && n->selected >= 0 &&
                                n->DirectIndex() >= 0 && ItemLemma(f, n, n->selected).starts_with("있")) {
            const Entry* d = n->DirectEntry(n->DirectIndex());
            if (const std::string ending = d != nullptr ? PastOfVerbEnding(d->dst) : std::string(); !ending.empty()) {
                it->AssignDirectSlot(it->DirectIndex(), ending);
                n->AssignEntrySurface(n->selected, "");
                n->AssignDirectSlot(n->DirectIndex(), "");
                continue;
            }
        }
        // The honorific 계시다 of the auxiliary is its 있다 (座られている 앉아 계신다).
        const std::string auxiliary = rest.empty() && it->After() != nullptr ? ItemLemma(f, it->After(), it->After()->selected) : "";
        const std::string honorific = HonorificExistence(f);
        const bool honorificRest = honorific.size() > 4 && rest.starts_with(" " + honorific.substr(0, honorific.size() - 4));
        if (rest.starts_with(" 있") || honorificRest || auxiliary.starts_with("있") || auxiliary == "계시다") {
            it->AssignDirectSlot(it->DirectIndex(), "6" + std::string(rest));
        }
    }
}

namespace {

// Ends of the stems of the verbs of saying (言っていた 말했다), which keep the progressive like
// verb.say-teiru.
constexpr std::string_view kSayEnds[] = {"言", "云"};

enum class Aspect { None, State, Say };

// Whether a verb's Korean ends in a marker family of an adjective (困って 곤란&Mf@), or in a
// family that verbs share with a stem that ends like an adjective of ko-adjective.stem-end
// (腹が減って 배가 고&Aa@ 고프다, そうになって 뻔&AV@ 뻔하다): an adjective takes neither 고 있다
// nor 어 있다.
// verbFamily tells that the family is a verb's and the stem made it an adjective.
bool AdjectiveTarget(std::string_view target, bool* verbFamily = nullptr) {
    if (verbFamily != nullptr) *verbFamily = false;
    if (target.size() < 4 || !target.ends_with("@") || target[target.size() - 4] != '&') return false;
    const output::internal::KoreanFamily* family = output::internal::FindKoreanFamily(target.substr(target.size() - 4));
    if (family == nullptr || family->inflectionClass == output::internal::InflectionClass::Copula) return false;
    if (family->partOfSpeech == output::internal::KoreanPartOfSpeech::Adjective) return true;
    const std::string stem = std::string(target.substr(0, target.size() - 4)) + std::string(family->stem);
    const bool adjective = dict::EndsWithMember(HDTRANS_CLASS("ko-adjective.stem-end"), stem) > 0;
    if (verbFamily != nullptr) *verbFamily = adjective;
    return adjective;
}

// state: the row has the code Sv, a verb that says how things are (合う 맞다, 似合う 어울리다; spec LEX-8315).
Aspect SimpleAspectOf(std::string_view stem, std::string_view target, bool state) {
    if (state || target.ends_with("&Ml@") || dict::InClass(HDTRANS_CLASS("verb.state-teiru"), stem) || stem.ends_with("思") || AdjectiveTarget(target)) return Aspect::State;
    if (dict::InClass(HDTRANS_CLASS("verb.say-teiru"), stem) ||
        std::any_of(std::begin(kSayEnds), std::end(kSayEnds), [&](std::string_view e) { return stem.ends_with(e); })) {
        return Aspect::Say;
    }
    return Aspect::None;
}

// Whether a verb of saying keeps its progressive before ending, the simple form's ending.
bool KeepsProgressive(Aspect aspect, std::string_view ending) {
    return aspect == Aspect::Say && (ending.starts_with("4") || ending.starts_with("1지"));
}

// The ending of a verb that takes the place of 있 and what follows it in an ending of the
// existential family (있었다 → 5다, 있는데 → 0데, 있으면 → 2면); "" when rest starts otherwise.
std::string ExistentialToVerb(Flusher& f, std::string_view rest) {
    char code = 0;
    std::string_view row;
    for (const char k : std::string_view("0123456789AB")) {
        const std::string_view r = LookupSource("&HN@" + std::string(1, k), f.families);
        if (!r.empty() && rest.starts_with(r) && r.size() > row.size()) {
            code = k;
            row = r;
        }
    }
    if (code == 0) return {};
    const std::string_view after = rest.substr(row.size());
    if ((code == '1' || code == '4') && after.starts_with(kKoDa) && !after.starts_with("다가")) code = '4';
    return std::string(1, code) + std::string(after);
}

}  // namespace

namespace {

// Whether it is the second verb of a compound: it runs on from a verb with no て (送り合っている 서로 보내고 있다).
bool SecondOfCompound(const Item* it) {
    const Item* p = it->prev;
    if (p == nullptr || p->detail == nullptr || !p->detail->Yougo() || p->start + p->length != it->start) return false;
    const std::string_view te = p->DirectIndex() >= 0 ? p->DirectSurface() : std::string_view();
    return !te.ends_with("て") && !te.ends_with("で");
}

// Whether it is すぎる after an adjective or an adjectival noun, which writes both: its ている is that adjective (高すぎてる 너무 높다), unless
// that is a verb in Korean (Av: 知らなすぎてる 너무 모르고 있다).
bool ExcessOfAdjective(const Item* it) {
    const Item* p = it->prev;
    return (it->group->surface == "すぎ" || it->group->surface == "過ぎ") && p != nullptr && p->detail != nullptr && p->tokenIndex == it->tokenIndex &&
           p->selected >= 0 && (p->detail->cls == kDetailKeiyo || p->detail->cls == kDetailDakeiyo) && !GrammarCode(p->GAttr(p->selected), "Av");
}

}  // namespace

void SimpleAspect(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!it->detail->Yougo() || it->DirectIndex() < 0 || it->detail->cls != kDetailVerb || it->detail->record != 0) {
            continue;
        }
        const bool excess = ExcessOfAdjective(it);
        const bool state = (GrammarCode(it->GAttr(it->selected), "Sv") && !SecondOfCompound(it)) || excess;
        const Aspect aspect = SimpleAspectOf(it->group->surface, it->EntryText(it->selected), state);
        Entry* e = it->DirectEntry(it->DirectIndex());
        if (aspect == Aspect::None || e == nullptr) continue;
        const std::string_view te = it->DirectSurface();
        const std::string progressive(kProgressiveHead);
        const std::string resultative(kResultativeHead);
        const bool contracted = std::string_view(e->dst).starts_with(progressive) ||
                                (std::string_view(e->dst).starts_with(resultative) && AdjectiveTarget(it->EntryText(it->selected)));
        if (contracted) {
            const std::size_t cut = e->dst.starts_with(progressive) ? progressive.size() : resultative.size();
            std::string simple = ExistentialToVerb(f, std::string_view(e->dst).substr(cut));
            bool verbFamily = false;
            const bool adjective = AdjectiveTarget(it->EntryText(it->selected), &verbFamily);
            // The form 8 of an adjective is no past (곤란한): 있던 there is its past adnominal (곤란했던).
            if (const std::span<const std::string_view> past = dict::ClassMembers(HDTRANS_CLASS("ko.adjective-past-adnominal"));
                simple.starts_with("8") && !past.empty() && adjective) {
                simple = std::string(past.front()) + simple.substr(1);
            }
            // A family of verbs read as an adjective takes the adjective forms 8 and 1 for the verb
            // forms 0 and 4 (腹が減っておる 배가 고프다).
            if (verbFamily && (simple.starts_with("0") || simple.starts_with("4"))) simple[0] = simple[0] == '0' ? '8' : '1';
            if (!simple.empty() && !KeepsProgressive(aspect, simple)) it->AssignDirectSlot(it->DirectIndex(), simple);
            continue;
        }
        Item* n = it->After();
        if ((e->dst != "1고" && e->dst != "6") || (!te.ends_with("て") && !te.ends_with("で")) || n == nullptr ||
            n->group->surface != "い" || n->selected < 0 || n->DirectIndex() < 0 ||
            !ItemLemma(f, n, n->selected).starts_with("있") || n->DirectSurface().ends_with("っけ")) {
            continue;
        }
        if (excess && GrammarCode(n->GAttr(n->selected), "Da")) continue;  // the composer reads the adjective with this いる
        const Entry* d = n->DirectEntry(n->DirectIndex());
        if (d == nullptr || d->dst.empty() || KeepsProgressive(aspect, d->dst)) continue;
        // An adjective target has no verb form 0 or 4 (있는, 있다); the composer reads it with its
        // いる (苛々している 초조하다).
        bool verbFamily = false;
        const bool adjective = AdjectiveTarget(it->EntryText(it->selected), &verbFamily);
        std::string simple = d->dst;
        // A family of verbs has the verb forms 0 and 4 (고프는, 고픈다); an adjective takes 8 and 1
        // there (고픈, 고프다).
        if (verbFamily && (simple[0] == '0' || simple[0] == '4')) simple[0] = simple[0] == '0' ? '8' : '1';
        else if (adjective && (simple[0] == '0' || simple[0] == '4')) continue;
        if (const std::span<const std::string_view> past = dict::ClassMembers(HDTRANS_CLASS("ko.adjective-past-adnominal"));
            d->dst[0] == '8' && !past.empty() && verbFamily) {
            simple = std::string(past.front()) + simple.substr(1);
        }
        it->AssignDirectSlot(it->DirectIndex(), simple);
        n->AssignEntrySurface(n->selected, "");
        n->AssignDirectSlot(n->DirectIndex(), "");
    }
}

// A verb continuative before も and する is the verb itself, said with emphasis: V-지도 않다
// when the する is negative, V-기도 하다 otherwise (立ち上がりもせず 일어서지도 않고, 読みもしません
// 읽지도 않습니다, 読みもした 읽기도 했다). The negative of する moves onto the verb's ending
// and the する writes nothing. Before は and a negative する it is V-지는 않다 (負けはせん 지지는 않아).
void EmphaticMo(Flusher& f) {
    const std::string jido = "1" + std::string(kKoJi) + "도";
    const std::string jinun = "1" + std::string(kKoJi) + "는";
    const std::string ji = "1" + std::string(kKoJi) + " ";
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!it->detail->Yougo() || it->selected < 0 || it->DirectIndex() < 0) continue;
        const std::string_view own = it->DirectText(it->DirectIndex());
        const bool mo = own == jido && it->DirectSurface().starts_with("も");
        const bool wa = own == jinun && it->DirectSurface().starts_with("は");
        if (!mo && !wa) continue;
        Item* n = it->After();
        if (n == nullptr || !n->detail->Yougo() || n->group->surface != "する" || n->selected < 0 ||
            n->DirectIndex() < 0) {
            continue;
        }
        const std::string_view d = n->DirectText(n->DirectIndex());
        if (d.starts_with(ji)) {
            it->AssignDirectSlot(it->DirectIndex(), std::string(own) + " " + std::string(d.substr(ji.size())));
            n->AssignEntrySurface(n->selected, "");
            n->AssignDirectSlot(n->DirectIndex(), "");
        } else if (mo && !d.starts_with("1" + std::string(kKoJi))) {
            it->AssignDirectSlot(it->DirectIndex(), "1기도");
        }
    }
}

void InwardAuxiliary(Flusher& f) {
    for (Item* n = f.w.chain.head; n != nullptr; n = n->next) {
        Item* it = InwardVerb(n);
        if (it == nullptr) continue;
        const Entry* d = n->DirectEntry(n->DirectIndex());
        if (d == nullptr || d->dst.empty()) continue;
        it->AssignDirectSlot(it->DirectIndex(), d->dst);
        // GRM-4351: the voice of 込む (縫い込まれている, 詰め込ませる) is the voice of the verb that carries the action.
        if (it->detail->record == 0) it->detail->record = n->detail->record;
        n->AssignEntrySurface(n->selected, "");
        n->AssignDirectSlot(n->DirectIndex(), "");
    }
}

namespace {

// The perfect of an ending of the existential 있다 that follows a て form, for a verb whose
// state is the result of what it did: the present reads as done (4다 5다, 0 8, 7니다 5습니다,
// 2니까 5으니까); a condition (2면), a connective 6 that goes on and the past keep their form.
// "" for other endings.
std::string PerfectEnding(std::string_view ending, bool utteranceEnd) {
    if (ending.empty()) return {};
    const std::string_view rest = ending.substr(1);
    switch (ending[0]) {
        case '4': return "5" + std::string(rest);
        case '0': return "8" + std::string(rest);
        case '7': return "5습" + std::string(rest);
        case '3': return "5을" + std::string(rest);
        case '5': return std::string(ending);
        case '1':
            if (rest.starts_with("지") || rest.starts_with("고") || rest.starts_with("네") || rest.starts_with("나") ||
                rest.starts_with("니")) {
                return "5" + std::string(rest);
            }
            return {};
        case '2':
        case 'A':
            if (rest.starts_with("면")) return std::string(ending);
            return "5으" + std::string(rest);
        case '6':
            if (rest.empty() && utteranceEnd) return "5어";
            if (rest.starts_with("요")) return "5어" + std::string(rest);
            return std::string(ending);
    }
    return {};
}

// Whether a verb stem ends in the passive れ of a verb (書かれ, 包まれ, され), which takes no 두다.
bool PassiveStem(std::string_view stem) {
    if (!stem.ends_with("れ")) return false;
    stem.remove_suffix(std::string_view("れ").size());
    return !stem.empty() && RuneIn(DecodeLastRune(stem).cp, "かさたなはまやらわがざだばぱ");
}

// Whether a が subject stands before verb item it in its clause: then てある is the state the
// thing is in (窓が開けてある 창이 열려 있다), not an action done beforehand.
bool SubjectGaBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        if (s == "が") return p->prev != nullptr;
        if (p->detail->Yougo() || s.empty() || Has("、。,「」『』！？", s)) break;
    }
    return false;
}

// Whether a Korean verb lemma already reads as a passive or a change of state, which takes no
// 두다: 되다 or 당하다 (정리되다, 이용당하다), or 지다 after the 어 form of a verb, a syllable
// without a final consonant in ㅏ, ㅐ, ㅓ, ㅕ, ㅘ, ㅙ, ㅝ or ㅞ (닫혀지다, 열어지다; not 던지다,
// 만지다 or 가지다).
bool KoreanPassive(std::string_view lemma) {
    if (lemma.ends_with("되다") || lemma.ends_with("당하다")) return true;
    if (!lemma.ends_with("지다") || lemma.ends_with("가지다")) return false;
    const std::string_view stem = lemma.substr(0, lemma.size() - std::string_view("지다").size());
    if (stem.empty()) return false;
    const char32_t c = DecodeLastRune(stem).cp;
    if (c < 0xAC00 || c > 0xD7A3 || (c - 0xAC00) % 28 != 0) return false;
    const int medial = static_cast<int>((c - 0xAC00) / 28 % 21);
    return medial == 0 || medial == 1 || medial == 4 || medial == 6 || medial == 9 || medial == 10 || medial == 14 ||
           medial == 15;
}

}  // namespace

void PreparedState(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!it->detail->Yougo() || it->DirectIndex() < 0 || it->detail->cls != kDetailVerb || it->detail->record != 0 ||
            it->lexical || dict::InClass(HDTRANS_CLASS("verb.writing"), it->group->surface) ||
            GrammarCode(it->GAttr(it->selected), "Dx") ||
            PassiveStem(it->group->surface) || SubjectGaBefore(it) || KoreanPassive(ItemLemma(f, it, it->selected))) {
            continue;
        }
        const Entry* e = it->DirectEntry(it->DirectIndex());
        const std::string_view te = it->DirectSurface();
        Item* n = it->After();
        if (e == nullptr || e->dst != "6" || (!te.ends_with("て") && !te.ends_with("で")) || n == nullptr ||
            n->group->surface != "あ" || n->selected < 0 || n->DirectIndex() < 0 ||
            n->EntryText(n->selected) != "&HN@") {
            continue;
        }
        const Entry* d = n->DirectEntry(n->DirectIndex());
        if (d == nullptr) continue;
        const std::string prepared = PerfectEnding(d->dst, SentenceEnd(f.w, n));
        if (prepared.empty()) continue;
        n->AssignEntrySurface(n->selected, "&C7@");
        n->AssignDirectSlot(n->DirectIndex(), prepared);
    }
}

// The tail of a Korean ending after 않 rewritten for 없 (않는다 없다, 않아요 없어요): the endings that 없 takes
// apart from the past.
std::string NoneTail(std::string_view rest) {
    for (const auto& [from, to] : {std::pair<std::string_view, std::string_view>{"는다", "다"}, {"아", "어"}}) {
        if (rest.starts_with(from)) return std::string(to) + std::string(rest.substr(from.size()));
    }
    return std::string(rest);
}

void NotYet(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        // LEX-5014: the てはいる of a potential verb is ている with は, 할 수는 있다 (書けてはいるが 쓸 수는 있지만, 動かせてはいた
        // 움직일 수는 있었다), and its てはいない is 할 수는 없다 (書けてはいない 쓸 수는 없다), where 쓸 수 있고는 있다 and 쓸 수
        // 있지는 않았다 are no Korean; so for a word the dictionary reads 할 수 있다 itself (できてはいない 할 수는 없다,
        // 行けてはいません 갈 수는 없습니다).
        const std::string_view can = " 수 &HN@";
        const bool lexicalCan = it->selected >= 0 && it->EntryText(it->selected).ends_with(can) && it->EntryText(it->selected).size() > can.size();
        // 出来てはい, the dictionary's own word for できてはいる, is 할 수는 있다 and its negative 할 수는 없다 (出来てはいない);
        // できる of 準備, 用意 or 覚悟 (noun.ready-dekiru) in が, は or も is done, 되어 있다 (準備はできてはいない 준비는 되어
        // 있지는 않다, 準備が出来てはいません 준비가 되어 있지는 않습니다), as the dictionary reads its other forms 되다.
        const auto ready = [&] {
            const Item* p = it->prev;
            return p != nullptr && (p->group->surface == "が" || p->group->surface == "は" || p->group->surface == "も") &&
                   p->prev != nullptr && dict::InClass(HDTRANS_CLASS("noun.ready-dekiru"), p->prev->group->surface);
        };
        // the state is now unless the ending is past (なかった, でした): 않았다 is 않는다, 않았습니다 않습니다
        // (after 있지는 않다 the plain present stays 않다, as with an adjective)
        const auto stateNow = [&](std::string rest, std::string_view surface) {
            const std::string_view had = "았";
            if (!rest.starts_with(had) || surface.find("なかっ") != std::string_view::npos || surface.find("でし") != std::string_view::npos)
                return rest;
            rest = rest.substr(had.size());
            return rest.starts_with("어") ? "아" + rest.substr(std::string_view("어").size()) : rest;
        };
        // LEX-5014: ことができる folds into 수 있다 in the てはいる paradigm too (泳ぐことができてはいない 헤엄칠 수는 없다,
        // 泳ぐことができてはいるが 헤엄칠 수는 있지만): the verb before takes 할 수는, できる the 있다 or 없다 after it.
        if (Item* v = it->prev; v != nullptr && v->detail->Yougo() && v->DirectIndex() >= 0 && it->DirectIndex() >= 0 &&
                                it->selected >= 0 &&
                                (it->group->surface == "でき" || it->group->surface == "出来" || it->group->surface == "出来てはい") &&
                                (v->DirectSurface().ends_with("ことが") || v->DirectSurface().ends_with("事が"))) {
            const Entry* e = it->DirectEntry(it->DirectIndex());
            Item* n = it->After();
            const std::string notSo = "1지 않";
            const std::string notSoWa = "1지는 않";
            const std::string_view had = "았";
            const bool negNext = n != nullptr && n->selected >= 0 && (n->group->surface == "な" || n->group->surface == "いな") &&
                                 (ItemLemma(f, n, n->selected) == "않다" || ItemLemma(f, n, n->selected) == "없다");
            const bool ruNext = n != nullptr && n->group->surface == "い" && n->selected >= 0 && n->EntryText(n->selected) == "&HN@";
            bool done = false;
            if (e != nullptr && it->group->surface == "出来てはい") {
                if (negNext) {
                    it->AssignEntrySurface(it->selected, "    ");
                    it->AssignDirectSlot(it->DirectIndex(), "");
                    n->AssignEntrySurface(n->selected, "$FA@");
                } else if (e->dst.starts_with(notSo)) {
                    const std::string rest = e->dst.substr(notSo.size());
                    it->AssignEntrySurface(it->selected, "&M9@");
                    it->AssignDirectSlot(it->DirectIndex(), rest.starts_with(had) ? "5" + rest.substr(had.size()) : "1" + NoneTail(rest));
                } else {
                    it->AssignEntrySurface(it->selected, "&HN@");
                }
                done = true;
            } else if (e != nullptr && e->dst.starts_with(notSoWa)) {
                std::string rest = e->dst.substr(notSoWa.size());
                const bool past = it->DirectSurface().find("なかっ") != std::string_view::npos;
                it->AssignEntrySurface(it->selected, "&M9@");
                it->AssignDirectSlot(it->DirectIndex(),
                                     rest.starts_with(had) ? (past ? "5" : "1") + rest.substr(had.size()) : "1" + NoneTail(rest));
                done = true;
            } else if (e != nullptr && ((e->dst == "1고는" && ruNext) || (e->dst == "1지는" && negNext))) {
                it->AssignEntrySurface(it->selected, "    ");
                it->AssignDirectSlot(it->DirectIndex(), "");
                if (negNext) {
                    n->AssignEntrySurface(n->selected, "$FA@");
                } else if (const Entry* ne = n->DirectIndex() >= 0 ? n->DirectEntry(n->DirectIndex()) : nullptr;
                           ne != nullptr && ne->dst.starts_with(notSo)) {
                    const std::string rest = ne->dst.substr(notSo.size());
                    n->AssignEntrySurface(n->selected, "&M9@");
                    n->AssignDirectSlot(n->DirectIndex(), rest.starts_with(had) ? "5" + rest.substr(had.size()) : "1" + NoneTail(rest));
                }
                done = true;
            }
            if (done) {
                v->AssignDirectSlot(v->DirectIndex(), "3 수는");
                continue;
            }
        }
        const std::string_view canWa = " 수는 &HN@";
        if (it->selected >= 0 && it->group->surface == "出来てはい" && it->EntryText(it->selected).ends_with(canWa) &&
            it->DirectIndex() >= 0) {
            const bool made = ready();
            const Entry* e = it->DirectEntry(it->DirectIndex());
            const std::string notSo = "1지 않";
            Item* n = it->After();
            const bool notAfter = n != nullptr && n->selected >= 0 && (n->group->surface == "な" || n->group->surface == "いな") &&
                                  ItemLemma(f, n, n->selected) == "않다";
            const std::string head(it->EntryText(it->selected).substr(0, it->EntryText(it->selected).size() - canWa.size()));
            if (made && notAfter) {
                it->AssignEntrySurface(it->selected, "되어 있지는    ");
                it->AssignDirectSlot(it->DirectIndex(), "");
            } else if (made && e != nullptr && e->dst.starts_with(notSo)) {
                it->AssignEntrySurface(it->selected, "되어 &HN@");
                it->AssignDirectSlot(it->DirectIndex(), "1지는 않" + stateNow(e->dst.substr(notSo.size()), it->DirectSurface()));
            } else if (made) {
                it->AssignEntrySurface(it->selected, "되어는 &HN@");
            } else if (notAfter) {
                // 할 수는 + 없다 for the ない after it
                it->AssignEntrySurface(it->selected, head + " 수는    ");
                it->AssignDirectSlot(it->DirectIndex(), "");
                n->AssignEntrySurface(n->selected, "$FA@");
            } else if (e != nullptr && e->dst.starts_with(notSo)) {
                const std::string rest = e->dst.substr(notSo.size());
                const std::string_view had = "았";
                it->AssignEntrySurface(it->selected, head + " 수는 &M9@");
                it->AssignDirectSlot(it->DirectIndex(), rest.starts_with(had) ? "5" + rest.substr(had.size()) : "1" + NoneTail(rest));
            }
            continue;
        }
        const Entry* paradigm = it->DirectIndex() >= 0 ? it->DirectEntry(it->DirectIndex()) : nullptr;
        if ((it->group->surface == "でき" || it->group->surface == "出来") && it->selected >= 0 &&
            it->EntryText(it->selected) == "&C6@" && paradigm != nullptr && ready()) {
            Item* n = it->After();
            const std::string notSo = "1지 않", notSoWa = "1지는 않";
            const Entry* ne = n != nullptr && n->selected >= 0 && n->DirectIndex() >= 0 ? n->DirectEntry(n->DirectIndex()) : nullptr;
            if (paradigm->dst == "1고는" && n != nullptr && n->group->surface == "い" && n->selected >= 0 &&
                n->EntryText(n->selected) == "&HN@") {
                if (ne != nullptr && ne->dst.starts_with(notSo)) {
                    it->AssignEntrySurface(it->selected, "되어    ");
                    n->AssignDirectSlot(n->DirectIndex(), "1지는 않" + stateNow(ne->dst.substr(notSo.size()), n->DirectSurface()));
                } else {
                    it->AssignEntrySurface(it->selected, "되어는    ");
                }
                it->AssignDirectSlot(it->DirectIndex(), "");
            } else if (paradigm->dst == "1지는" && n != nullptr && n->selected >= 0 &&
                       (n->group->surface == "いな" || n->group->surface == "な") && ItemLemma(f, n, n->selected) == "않다") {
                it->AssignEntrySurface(it->selected, "되어 있지는    ");
                it->AssignDirectSlot(it->DirectIndex(), "");
            } else if (paradigm->dst.starts_with(notSoWa)) {
                it->AssignEntrySurface(it->selected, "되어 &HN@");
                it->AssignDirectSlot(it->DirectIndex(), "1지는 않" + stateNow(paradigm->dst.substr(notSoWa.size()), it->DirectSurface()));
            }
            continue;
        }
        if (it->detail->Yougo() && (it->detail->record == 4 || lexicalCan) && it->DirectIndex() >= 0) {
            const Entry* e = it->DirectEntry(it->DirectIndex());
            Item* n = it->After();
            const std::string head = lexicalCan ? std::string(it->EntryText(it->selected).substr(0, it->EntryText(it->selected).size() - can.size())) : std::string();
            // the word up to 수는, before what is written after it: the potential's adnominal, or the dictionary's own words
            const auto canHead = [&](std::string_view after) {
                it->detail->record = 0;
                if (lexicalCan) {
                    // a fixed word keeps four spaces where a conjugation mark would be
                    it->AssignEntrySurface(it->selected, head + " 수는" + (after.empty() ? std::string("    ") : " " + std::string(after)));
                    return std::string(after.empty() ? "" : "1");
                }
                return std::string("3 수는") + (after.empty() ? "" : " ");
            };
            if (e != nullptr && e->dst == "1고는" && n != nullptr && n->group->surface == "い" && n->selected >= 0 &&
                n->EntryText(n->selected) == "&HN@") {
                it->AssignDirectSlot(it->DirectIndex(), canHead(""));
                // てはいません is 할 수는 없습니다, てはいませんでした 할 수는 없었습니다
                const Entry* ne = n->DirectIndex() >= 0 ? n->DirectEntry(n->DirectIndex()) : nullptr;
                const std::string notSo = "1지 않";
                if (ne != nullptr && ne->dst.starts_with(notSo)) {
                    const std::string rest = ne->dst.substr(notSo.size());
                    const std::string_view past = "았";
                    n->AssignEntrySurface(n->selected, "&M9@");
                    n->AssignDirectSlot(n->DirectIndex(), rest.starts_with(past) ? "5" + rest.substr(past.size()) : "1" + NoneTail(rest));
                }
                continue;
            }
            if (e != nullptr && e->dst == "1지는" && n != nullptr && n->selected >= 0 &&
                (n->group->surface == "いな" || n->group->surface == "な") &&
                (ItemLemma(f, n, n->selected) == "않다" || ItemLemma(f, n, n->selected) == "없다")) {
                it->AssignDirectSlot(it->DirectIndex(), canHead(""));
                n->AssignEntrySurface(n->selected, "$FA@");
                continue;
            }
            const std::string notSo = "1지는 않";
            if (e != nullptr && e->dst.starts_with(notSo)) {
                std::string rest = e->dst.substr(notSo.size());
                // ていない is now, ていなかった the past (隠せてはいない 숨길 수는 없다, 隠せてはいなかった 숨길 수는 없었다)
                const bool past = it->DirectSurface().find("なかっ") != std::string_view::npos;
                const std::string_view had = "았";
                if (lexicalCan) {
                    const std::string ending = rest.starts_with(had) ? (past ? "5" : "1") + rest.substr(had.size()) : "1" + NoneTail(rest);
                    canHead("&M9@");
                    it->AssignDirectSlot(it->DirectIndex(), ending);
                } else {
                    rest = rest.starts_with(had) ? (past ? "었" : "") + rest.substr(had.size()) : NoneTail(rest);
                    it->AssignDirectSlot(it->DirectIndex(), canHead("") + " 없" + rest);
                }
                continue;
            }
        }
        // LEX-5014: a verb of noticing, remembering or understanding (verb.notyet, verb.notyet-tewa) takes 못하다 in its
        // てはいない and てはいません (分かってはいない 알지는 못한다, 分かってはいません 알지는 못합니다), and a verb of what is
        // seen or heard (verb.perceived) takes 않다 (見えてはいません 보이지는 않습니다, 聞こえてはいない 들리지는 않는다). The
        // states of understanding, remembering, seeing and hearing are now, past only in なかった; noticing is done
        // (気づいてはいない 눈치채지는 못했다).
        if (it->detail->Yougo() && it->DirectIndex() >= 0) {
            const Entry* e = it->DirectEntry(it->DirectIndex());
            Item* n = it->After();
            const std::string_view surface = it->group->surface;
            const bool perceived = dict::EndsWithMember(HDTRANS_CLASS("verb.perceived"), surface) > 0;
            const bool state = perceived || dict::EndsWithMember(HDTRANS_CLASS("verb.notyet-tewa"), surface) > 0;
            const bool notYet = !perceived && (state || dict::EndsWithMember(HDTRANS_CLASS("verb.notyet"), surface) > 0);
            const std::string notSo = "1지 않";
            if ((notYet || perceived) && e != nullptr && e->dst == "1고는" && n != nullptr && n->group->surface == "い" &&
                n->selected >= 0 && n->EntryText(n->selected) == "&HN@" && n->DirectIndex() >= 0) {
                const Entry* ne = n->DirectEntry(n->DirectIndex());
                if (ne != nullptr && ne->dst.starts_with(notSo)) {
                    const std::string rest = ne->dst.substr(notSo.size());
                    const std::string_view past = "았";
                    it->AssignDirectSlot(it->DirectIndex(), "1지는");
                    n->AssignEntrySurface(n->selected, notYet ? "못&AV@" : "&NF@");
                    const std::string_view formal = "습";  // 습니다 after 않, ㅂ니다 after 하 (7); 아 after 않, 해 after 하 (6)
                    n->AssignDirectSlot(n->DirectIndex(), rest.starts_with(past)     ? "5" + rest.substr(past.size())
                                                          : rest.starts_with(formal) ? "7" + rest.substr(formal.size())
                                                          : rest.starts_with("아")   ? "6" + rest.substr(std::string_view("아").size())
                                                                                     : "1" + rest);
                    continue;
                }
            }
            if (notYet && e != nullptr && e->dst == "1지는" && n != nullptr && n->selected >= 0 &&
                (n->group->surface == "いな" || n->group->surface == "な") && ItemLemma(f, n, n->selected) == "않다") {
                // what one has not noticed is done (못한 사람), what one does not understand is now (못하는 사람)
                n->AssignEntrySurface(n->selected, state ? "못$Kz@" : "못$AB@");
                continue;
            }
            const std::string notSoWa = "1지는 않";
            if ((notYet || perceived) && e != nullptr && e->dst.starts_with(notSoWa)) {
                std::string rest = e->dst.substr(notSoWa.size());
                const std::string_view had = "았";
                // a state is now: 않았다 is 않는다, 않았어 않아, 않았습니다 않습니다
                if (state && rest.starts_with(had) && it->DirectSurface().find("なかっ") == std::string_view::npos &&
                    it->DirectSurface().find("でし") == std::string_view::npos) {
                    rest = rest.substr(had.size());
                    rest = rest.starts_with("다") ? "는" + rest : rest.starts_with("어") ? "아" + rest.substr(std::string_view("어").size()) : rest;
                }
                // noticing is done, also in the rows of ちゃいない (気づいちゃいない 눈치채지는 못했다)
                if (!state && rest.starts_with("는다")) rest = std::string(had) + rest.substr(std::string_view("는").size());
                if (perceived) {
                    it->AssignDirectSlot(it->DirectIndex(), "1지는 않" + rest);
                    continue;
                }
                std::string mot = "하" + rest;
                for (const auto& [from, to] : {std::pair<std::string_view, std::string_view>{"았", "했"}, {"는다", "한다"}, {"아", "해"}, {"습", "합"}, {"으", "하"}}) {
                    if (rest.starts_with(from)) {
                        mot = std::string(to) + rest.substr(from.size());
                        break;
                    }
                }
                it->AssignDirectSlot(it->DirectIndex(), "1지는 못" + mot);
                continue;
            }
        }
        Item* n = it->After();
        if (n == nullptr || !it->detail->Yougo() || it->DirectIndex() < 0) continue;
        const Entry* direct = it->DirectEntry(it->DirectIndex());
        if (direct == nullptr || direct->dst != std::string("1") + std::string(kKoJi) || (n->group->surface != "いな" && n->group->surface != "な") ||
            ItemLemma(f, n, n->selected) != "않다") {
            continue;
        }
        // The ていない of a potential verb says it has not managed (描けていない 그리지 못했다), where
        // 할 수 있지 않다 is no Korean.
        const std::string_view te = it->DirectSurface();
        const bool potential = (te.ends_with("て") || te.ends_with("で")) &&
                               (it->detail->record == 4 || it->EntryText(it->selected) == "할 수 &HN@");
        // A passive of something wished for (verb.unattained) that does not come is not attained, not
        // refused: 愛されなかった 사랑받지 못했다; not a concession or a condition (認められなくても).
        const std::string_view surface = it->group->surface;
        const Entry* after = n->DirectEntry(n->DirectIndex());
        const bool received = after != nullptr && !Has(after->dst, "도") && !Has(after->dst, "면") &&
                              dict::EndsWithMember(HDTRANS_CLASS("verb.unattained"), surface) > 0;
        const bool remember = surface.ends_with("覚え") || surface.ends_with("憶え");
        if (!potential && !received && dict::EndsWithMember(HDTRANS_CLASS("verb.notyet"), surface) == 0) {
            continue;
        }
        Entry* d = n->DirectEntry(n->DirectIndex());
        // A plain ない of 覚える (覚えない) is not learning, which keeps 않다 before an attributive.
        if (remember && n->group->surface == "な" && (d == nullptr || d->dst.starts_with("4"))) continue;
        if (potential) {
            if (it->detail->record == 4) {
                it->detail->record = 0;
            } else {
                it->AssignEntrySurface(it->selected, "&AV@");
            }
        }
        output::Conjugated target = output::Conjugating("못하다", '$', "", f.families);
        if (n->group->At(n->selected) != nullptr) n->AssignEntrySurface(n->selected, target.target);
        if (d == nullptr) continue;
        // 覚えていない says the memory is not there now (기억하지 못한다), but read as learning
        // or feeling it is an action not done, past like other verbs (単語をまだ覚えていない
        // 아직 배우지 못했다).
        if (remember && !ItemLemma(f, it, it->selected).starts_with("기억") && (d->dst == "1는다" || d->dst == "1다")) {
            n->AssignDirectSlot(n->DirectIndex(), "5다");
            continue;
        }
        for (const std::string_view form : {std::string_view("1는다"), std::string_view("1다")}) {
            if (d->dst.starts_with(form)) {
                n->AssignDirectSlot(n->DirectIndex(), "4다" + d->dst.substr(form.size()));
                break;
            }
        }
        // The attributive 4 of a plain ない (않는) is 하는 on 못하다 (気付かない隣 눈치채지 못하는);
        // after ている it stays 한, what has not happened (気付いてないようで 깨닫지 못한 것 같아서).
        const bool perfect = te.ends_with("て") || te.ends_with("で");
        // Pretending not to notice (気付かない振り 깨닫지 않는 척) is done on purpose.
        const Item* noun = n->After();
        const bool pretend = noun != nullptr && (noun->group->surface.starts_with("振り") ||
                                                 noun->group->surface.starts_with("ふり") ||
                                                 noun->group->surface.starts_with("フリ"));
        if (pretend && d->dst.starts_with("4")) {
            n->AssignEntrySurface(n->selected, "$DH@");
            continue;
        }
        if (d->dst.starts_with("4") && !d->dst.starts_with("4다") && !perfect) {
            n->AssignDirectSlot(n->DirectIndex(), "1는" + d->dst.substr(1));
        } else if (perfect && d->dst.starts_with("4데")) {
            // ていないけど is 못했는데, not 못한데.
            n->AssignDirectSlot(n->DirectIndex(), "5는" + d->dst.substr(1));
        }
    }
}

namespace {

// Whether item x holds the mark m of supposition: as its own word or in its ending (らしく,
// ようだった, かねない, 触れそうな距離), at the end of its word only for そう, ほど and よう
// (しまいそうだった), not inside a longer word (楽しそうに, あっという間に, 素晴らしい, あかね),
// not as the て form of a verb (待っていた, 入ってきた; 気を付けろって quotes), and not as a
// likeness that makes a modifier (ような建造物, らしき羊皮紙, 目をそらすように, 人の良さそうな男).
bool SupposedMark(const Item* x, std::string_view m) {
    const std::string_view g = x->group->surface;
    const std::string_view d = x->DirectIndex() >= 0 ? x->DirectSurface() : std::string_view();
    const std::size_t inEnding = d.find(m);
    const Entry* e = x->DirectIndex() >= 0 ? x->DirectEntry(x->DirectIndex()) : nullptr;
    bool quoted = false;
    for (const std::string_view q : dict::ClassMembers(HDTRANS_CLASS("ko-ending.quote"))) {
        quoted = quoted || (e != nullptr && Has(e->dst, q));
    }
    const bool edge = m == "そう" || m == "ほど" || m == "よう";
    const bool found = m == "って" ? g.starts_with(m) || (inEnding != std::string_view::npos && (inEnding > 0 || quoted))
                                   : g.starts_with(m) || (edge && g.ends_with(m)) || inEnding != std::string_view::npos;
    if (!found) return false;
    // ようになる and ようにする are a habit or an aim, not a likeness (見かけると絡んでくるようになった).
    const bool habit = m == "よう" && x->next != nullptr &&
                       (x->next->group->surface.starts_with("な") || x->next->group->surface.starts_with("し") ||
                        x->next->group->surface.starts_with("す"));
    const bool likeness = (m == "よう" && !habit) || m == "らし" || (m == "そう" && g.size() > m.size() && g.ends_with(m));
    const std::string whole = std::string(g) + std::string(d);
    for (const std::string_view tail : {std::string_view("な"), std::string_view("に"), std::string_view("き")}) {
        if (likeness && whole.ends_with(std::string(m) + std::string(tail))) return false;
    }
    return true;
}

// Whether item x quotes or frames the clause before it (particle.quoting-after after a predicate
// or a mark: 捨てられるぞと脅された, 半分になる﹀という掟), or ends a question in か (使えるか
// 分からなかった).
bool QuotingAfter(const Item* x) {
    const Item* p = x->prev;
    const bool afterClause = p != nullptr && (p->detail->Yougo() || p->selected < 0 ||
                                              At(p->Code(p->selected), 0) != '1');
    if (afterClause && dict::InClass(HDTRANS_CLASS("particle.quoting-after"), x->group->surface)) return true;
    return x->detail->Yougo() && x->DirectIndex() >= 0 && x->DirectSurface().ends_with("か");
}

// The text of the predicate that item x ends with a clause link (mark.clause-link: けど, のに, ので,
// から, が), its predicate in pred, or nothing when x ends none. のが is a subject (飛んでいくのが
// 見えた) and てから a step after (見てから), no link.
std::string LinkText(const Item* x, const Item*& pred) {
    const std::string_view g = x->group->surface;
    pred = x;
    std::string text;
    if (x->detail->Yougo()) {
        if (x->DirectIndex() >= 0) text = x->DirectSurface();
    } else if (g.starts_with("だ") || g.starts_with("です")) {
        text = g;
    } else if (dict::InClass(HDTRANS_CLASS("mark.clause-link"), g) && x->prev != nullptr && x->prev->detail->Yougo()) {
        pred = x->prev;
        if (pred->DirectIndex() >= 0) text = pred->DirectSurface();
        text += g;
    } else {
        return {};
    }
    bool link = false;
    for (const std::string_view l : dict::ClassMembers(HDTRANS_CLASS("mark.clause-link"))) link = link || text.ends_with(l);
    if (!link || text.ends_with("のが") || text.ends_with("んが") || text.ends_with("てから") || text.ends_with("でから")) {
        return {};
    }
    return text;
}

// Whether item x ends a clause in a link after a predicate that is not past (お終いだけど,
// 変わってしまうけど, 来ると騒がしすぎるから), so the と or たら before it joins that clause.
bool PresentLink(const Item* x) {
    const Item* pred = nullptr;
    const std::string text = LinkText(x, pred);
    if (text.empty()) return false;
    const bool past = (pred->detail->Yougo() && pred->detail->kind == 6) || Has(text, "た") ||
                      text.starts_with("んだ") || text.starts_with("いだ") || Has(text, "だっ");
    return !past;
}

// Whether predicate item y ends right before a noun in an attributive form (見かける猫, 見ていた
// 景色, 無口な彼; not 通って家に, 崩し小瓶が).
bool BeforeNoun(const Item* y) {
    if (y == nullptr || !y->detail->Yougo() || y->next == nullptr || y->next->detail->Yougo() || y->next->selected < 0 ||
        At(y->next->Code(y->next->selected), 0) != '1') {
        return false;
    }
    const std::string_view d = y->DirectIndex() >= 0 ? y->DirectSurface() : std::string_view();
    if (Has(d, "」") || Has(d, "』") || y->next->InQuote() != y->InQuote()) return false;
    const std::string text = std::string(y->group->surface) + std::string(d);
    return std::u32string_view(U"うくぐすつぬぶむるたいなだ").find(DecodeLastRune(text).cp) != std::u32string_view::npos;
}

// The first predicate after item x, before a comma.
const Item* NextPredicate(const Item* x) {
    for (const Item* y = x->next; y != nullptr && !InSet(kCommaItems, y->group->surface); y = y->next) {
        if (y->detail->Yougo()) return y;
    }
    return nullptr;
}

// Whether the first predicate after item x is a verb that modifies a noun in a form that is not
// past (爆発する爆弾).
bool PresentModifierAfter(const Item* x) {
    const Item* y = NextPredicate(x);
    if (!BeforeNoun(y) || y->detail->cls != kDetailVerb ||
        dict::InClass(HDTRANS_CLASS("particle.quoting-after"), y->group->surface)) {
        return false;
    }
    const std::string_view d = y->DirectIndex() >= 0 ? y->DirectSurface() : std::string_view();
    const Entry* e = y->DirectIndex() >= 0 ? y->DirectEntry(y->DirectIndex()) : nullptr;
    const bool past = Has(d, "た") || Has(d, "だ") || (e != nullptr && (e->dst.starts_with("5") || e->dst.starts_with("8")));
    return !past;
}

// Whether the predicates after item x, taken together, modify a noun (時々見かける猫, 毎日見ていた
// 景色, 普段は無口な彼).
bool ModifierAfter(const Item* x) {
    const Item* y = NextPredicate(x);
    if (y == nullptr) return false;
    while (y->next != nullptr && y->next->detail->Yougo()) y = y->next;
    return BeforeNoun(y);
}

// Whether item x is a bare する, which says or thinks nothing of its own (返事をした).
bool BareSuru(Flusher& f, const Item* x) {
    return x->detail->Yougo() && output::Lemma(x->EntryText(x->selected), f.families) == "하다";
}

// Whether item x is a noun before が, は or の, a subject or a modifier that says nothing
// (説明が終わった, 答えが返ってきた).
bool Subject(const Item* x) {
    if (x->detail->Yougo() || x->next == nullptr) return false;
    const std::string_view p = x->next->group->surface;
    return p == "が" || p == "は" || p == "の";
}

// Whether the と of item x was read as a step of the story (頭を下げると出かけて行った).
bool Step(const Item* x) {
    const Entry* e = x->DirectEntry(x->DirectIndex());
    return e != nullptr && (e->dst == "2니" || e->dst == "1자" || e->dst == "1고는");
}

// Whether the sentence ending at last tells what happened in a nominalised past (ending.told-past:
// 笑うのだった, 連絡が入るのであった), not a state the clause leads to.
bool ToldPast(const Item* last) {
    std::string tail;
    if (last->prev != nullptr) {
        tail = last->prev->group->surface;
        if (last->prev->DirectIndex() >= 0) tail += std::string(last->prev->DirectSurface());
    }
    tail += last->group->surface;
    if (last->DirectIndex() >= 0) tail += std::string(last->DirectSurface());
    for (const std::string_view e : dict::ClassMembers(HDTRANS_CLASS("ending.told-past"))) {
        if (tail.ends_with(e)) return true;
    }
    return false;
}

// The last word of a Korean lemma (돌아보다 of 고개를 돌아보다, 되다 of (이)가 되다).
std::string_view LastLemmaWord(std::string_view lemma) {
    if (const std::size_t space = lemma.rfind(' '); space != std::string_view::npos) lemma.remove_prefix(space + 1);
    return lemma;
}

// Whether the と or たら of item it, with no pause after it, joins an event that followed it in
// the past sentence ending at last (振り返ると彼女がいた, 見に行ったら彼がいた): the verb before
// it is no state of いる or ある (the いる of ている goes on: 考え事をしていると) and no なる
// (秋になると), nor 言う after か or から or quoting (というと, から言うと); no other と but a step,
// no quoting word, no link after a present (来ると騒がしいから, 押すと音が鳴るので) and no mark of supposition stands between it and the end
// (離れすぎると信号が拾えないという欠点), nor a word of saying or thinking before any other verb,
// which takes the clause as its quotation (可能性があると深く理解していた, 行くと涙ながらに訴えた;
// 話すと先輩は顔色を変えて謝ってきた goes on); and a past copula at the end follows only seeing or
// noticing, or tells a nominalised past (笑うのだった).
bool FollowedEvent(Flusher& f, const Item* it, const Item* last) {
    const std::string full = output::Lemma(it->EntryText(it->selected), f.families);
    const std::string_view lemma = LastLemmaWord(full);
    const bool progressive = AfterTeForm(it) || full.ends_with("고 있다") || full.ends_with("어 있다") ||
                             full.ends_with("아 있다");
    if ((lemma.starts_with("있") && !progressive) || lemma.starts_with("없")) return false;
    // A なる with no pause is a time that comes round (秋になると芳香を放った 되면).
    if (lemma == "되다") return false;
    // A past copula ends a state the clause leads to (加えると三千の大所帯だった 더하면); only
    // seeing or noticing finds it (見ると十七時すぎだった 보니).
    std::string end(last->group->surface);
    if (last->DirectIndex() >= 0) end += std::string(last->DirectSurface());
    if ((end.ends_with("だった") || end.ends_with("であった") || end.ends_with("でした")) && !ToldPast(last) &&
        !lemma.ends_with("보다") && lemma != "눈치채다" && lemma != "깨닫다" && lemma != "알아차리다") {
        return false;
    }
    if (it->group->surface.starts_with("と") ||
        (it->prev != nullptr && (it->prev->group->surface == "から" || it->prev->group->surface == "か"))) {
        return false;
    }
    bool verbSeen = false;
    for (const Item* x = it->After(); x != nullptr; x = x->next) {
        if (x->selected < 0) return false;
        if (!verbSeen && !BareSuru(f, x) && !Subject(x) &&
            (QuoteVerbFollows(x) || Has(x->Attr(x->selected), "UTh") || Has(x->Attr(x->selected), "UTs"))) {
            return false;
        }
        if (x->detail->cls == kDetailVerb) verbSeen = true;
        if (x != last && (QuotingAfter(x) || PresentLink(x))) return false;
        if (x != last && x->DirectIndex() >= 0 && x->DirectSurface().ends_with("と") && !Step(x)) return false;
        for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("mark.supposed"))) {
            if (SupposedMark(x, m)) return false;
        }
        if (x == last) break;
    }
    return true;
}

// Whether a word of habit at item x tells how the clause of its predicate goes, not a modifier of a
// noun after it (時々見かける猫, 毎日見ていた景色, 普段は無口な彼).
bool HabitOfClause(const Item* x) {
    const std::string whole = std::string(x->group->surface) + std::string(x->DirectIndex() >= 0 ? x->DirectSurface() : "");
    const bool auxiliary = x->next != nullptr && AfterTeForm(x->next) &&
                           dict::InClass(HDTRANS_CLASS("verb.te-state-aux"), x->next->group->surface);
    if (!dict::InClass(HDTRANS_CLASS("adverb.habit-clause"), x->group->surface) &&
        (auxiliary || !dict::InClass(HDTRANS_CLASS("adverb.habit-clause"), whole))) {
        return false;
    }
    return (x->next == nullptr || x->next->group->surface != "の") && !ModifierAfter(x);
}

// Whether the sentence around item it, up to last, makes its と or たら a condition rather than
// a step: a word of supposition before it in its sentence, up to a clause link (もしあの時、
// 断っていたら死んでいた), a word of habit in its clause or after it (いつも彼と話していると、
// 時間を忘れた, 夕暮れになると子どもたちは必ず通った), a verb that frames what follows (比べると,
// 言い換えると) or a point of view (私からすると, 俺からしたら), a なる after a word of manner
// (こうなったら), a と before it (としたら), a particle after its と (なるとさえ), or a quoting と
// right after it (巻き込まれたら、と思う).
bool ConditionAround(Flusher& f, const Item* it, const Item* last) {
    if (dict::EndsWithMember(HDTRANS_CLASS("verb.framing"), it->group->surface) > 0) return true;
    // とする and となる after a clause suppose (あったとしたら, 欲しいとなったら); ようとする tries
    // (運ぼうとすると) and a と of manner acts (小ざっぱりとすると).
    const std::string lemma = output::Lemma(it->EntryText(it->selected), f.families);
    if ((lemma == "하다" || lemma == "되다") && !QuoteVerbFollows(it) && it->prev != nullptr) {
        const Item* p = it->prev;
        const Entry* pe = p->DirectIndex() >= 0 ? p->DirectEntry(p->DirectIndex()) : nullptr;
        if ((p->group->surface == "と" && p->prev != nullptr && p->prev->detail->Yougo()) ||
            (pe != nullptr && p->DirectSurface().ends_with("と") && pe->dst.ends_with("고") && !pe->dst.starts_with("2려고"))) {
            return true;
        }
    }
    if (it->prev != nullptr && it->prev->group->surface == "から" && lemma == "하다") return true;
    // A degree reached (津田さんくらいになると, これほどになると) is a general condition.
    if (lemma == "되다" || LastLemmaWord(lemma) == "되다") {
        const Item* p = it->prev;
        for (int k = 0; k < 3 && p != nullptr; k++, p = p->prev) {
            const std::string_view ps = p->group->surface;
            if (ps.ends_with("くらいに") || ps.ends_with("ぐらいに") || ps.ends_with("ほどに") || ps == "くらい" ||
                ps == "ぐらい" || ps == "ほど") {
                return true;
            }
        }
    }
    // Good or right after it (力を抜くとちょうどいい, 消すと、いい方向に) judges a condition.
    if (const Item* n = it->After(); n != nullptr) {
        const Item* m = n->group->surface == kJaComma ? n->next : n;
        for (int k = 0; k < 2 && m != nullptr; k++, m = m->next) {
            if (m->detail->Yougo() && m->selected >= 0 && (m->group->surface == "い" || m->group->surface == "良" || m->group->surface == "よ") &&
                m->detail->cls == kDetailKeiyo && !From(m->text, m->start).starts_with("よかっ") &&
                !From(m->text, m->start).starts_with("良かっ")) {
                return true;
            }
            if (m->detail->Yougo()) break;
        }
    }
    // A なる after a word of manner is a turn things may take (こうなったら, いざとなったら).
    if (lemma == "되다") {
        for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("word.turn-manner"))) {
            if (it->group->surface == std::string(m) + "な" || (it->prev != nullptr && it->prev->group->surface == m)) {
                return true;
            }
        }
    }
    // A と followed by a particle quotes (病気になるとさえされていた, 行くとも言った).
    const Item* next = it->After();
    if (it->DirectSurface() == "と" && next != nullptr &&
        dict::InClass(HDTRANS_CLASS("particle.after-quote-to"), next->group->surface)) {
        return true;
    }
    if (next != nullptr && next->group->surface == kJaComma) next = next->next;
    if (next != nullptr && (next->group->surface == "と" || next->group->surface == "って")) return true;
    // Back to the start of the sentence, the last clause link (行かないと決めていたが、) or a quotation
    // that closes before it (なかったら……と想像すると): a word of
    // supposition there counts across commas (もしあの時、開けたら), a word of habit only before the
    // first comma.
    bool clause = true;
    for (const Item* x = it->prev; x != nullptr && x->group->surface != "。" && !InSet(kSentenceEndItems, x->group->surface);
         x = x->prev) {
        if (InSet(kCommaItems, x->group->surface)) {
            clause = false;
            continue;
        }
        const Item* pred = nullptr;
        if (!LinkText(x, pred).empty() || x->group->surface == "と" || QuotingAfter(x)) break;
        if (dict::InClass(HDTRANS_CLASS("adverb.suppose"), x->group->surface) || (clause && HabitOfClause(x))) return true;
        // A time of life tells a habit too (子供の頃は雨が降ると外で遊んだ 비가 오면).
        if (clause && dict::InClass(HDTRANS_CLASS("noun.habit-time"), x->group->surface)) return true;
    }
    // Right after it, a word of habit in a modifier takes it into that modifier (眠ると必ず見る夢).
    if (const Item* x = it->After(); x != nullptr && dict::InClass(HDTRANS_CLASS("adverb.habit-clause"), x->group->surface) &&
                                     x->next != nullptr && x->next->detail->Yougo() && ModifierAfter(x)) {
        return true;
    }
    bool habit = false;
    for (const Item* x = it->After(); x != nullptr && x != last; x = x->next) {
        if (HabitOfClause(x)) habit = true;
        if (x->group->surface == "と" || (x->DirectIndex() >= 0 && x->DirectSurface().ends_with("と"))) habit = false;
    }
    return habit;
}

// Whether the たら of item it leaves its event unsaid rather than tells what followed: a ていたら
// before a negative past or a potential (慣れていたら騙されなかった), or a verb right after it that
// modifies a noun and is not past, which the たら belongs to (押したら爆発する爆弾).
bool UnsaidTara(const Item* it, const Item* end) {
    std::string tail(end->group->surface);
    if (end->DirectIndex() >= 0) tail += std::string(end->DirectSurface());
    if (AfterTeForm(it) && (tail.ends_with("なかった") || end->DetailRecord() == 4)) return true;
    return PresentModifierAfter(it);
}

// Whether a subject in が that is not the speaker stands before item it with no other predicate
// between, or the verb holds its own (雨が降ったら, 彼が窓を開けたら; not 気が付いたら): -었더니
// tells what the speaker did, another's act takes -자.
bool OtherSubject(Flusher& f, const Item* it) {
    const std::string lemma = output::Lemma(it->EntryText(it->selected), f.families);
    if (Has(it->group->surface, "が") && (Has(lemma, "이 ") || Has(lemma, "가 "))) return true;
    for (const Item* x = it->prev; x != nullptr && !x->detail->Yougo() && !InSet(kCommaItems, x->group->surface) &&
                                   x->group->surface != "。" && !InSet(kSentenceEndItems, x->group->surface);
         x = x->prev) {
        const std::string_view s = x->group->surface;
        if (s == "と" || QuotingAfter(x)) return false;
        if (s == "が" && x->prev != nullptr && !x->prev->detail->Yougo() &&
            !dict::InClass(HDTRANS_CLASS("pronoun.first-person"), x->prev->group->surface) &&
            !dict::InClass(HDTRANS_CLASS("pronoun.speaker"), x->prev->group->surface)) {
            return true;
        }
    }
    return false;
}

// The item the clause of a と or たら at item it ends with: last, or for an item in a quotation
// that last is outside of, the last predicate before the quotation closes (「振り返ると、彼女が
// いた」と彼は語った).
const Item* EndFor(const Item* it, const Item* last) {
    if (!it->InQuote() || last->InQuote()) return last;
    const Item* end = nullptr;
    for (const Item* x = it->next; x != nullptr && x->InQuote(); x = x->next) {
        if (x->detail->Yougo()) end = x;
    }
    return end;
}

// Whether the sentence or quotation ending at item end ends in a past, not よかった: in た, or a
// verb whose た is in its conjugation (噴火した: する + た), also with only final particles in its
// ending when its Korean ending is past (立っていたよ, ぼやいてたぞ), or an adjective's past in かった
// with only final particles after it (いなかったわ).
bool PastEnd(const Item* end) {
    std::string_view tail = end->DirectIndex() >= 0 ? end->DirectSurface() : std::string_view();
    // An ending that closes a quotation ends the quoted sentence at the bracket (いた」と).
    if (const std::size_t close = std::min(tail.find("」"), tail.find("』")); close != std::string_view::npos) {
        tail = tail.substr(0, close);
    }
    const std::string text = std::string(end->group->surface) + std::string(tail);
    if (text.ends_with("よかった") || text.ends_with("良かった")) return false;
    if (text.ends_with("た")) return true;
    const auto finalParticles = [](std::string_view rest) {
        for (std::size_t k = 0; k < rest.size();) {
            const text::Rune r = text::DecodeRune(rest.substr(k));
            if (!dict::InClass(HDTRANS_CLASS("particle.final-after-past"), rest.substr(k, r.size))) return false;
            k += r.size;
        }
        return true;
    };
    // An adjective's past with final particles (いなかったわ, 寒かったよ).
    if (end->detail->cls == kDetailKeiyo && tail.starts_with("かった")) {
        return finalParticles(tail.substr(std::string_view("かった").size()));
    }
    // A godan past in だ (微笑んだ, 泳いだ), when its Korean is past.
    if (end->detail->cls == kDetailVerb && (tail == "んだ" || tail == "いだ")) {
        const Entry* e = end->DirectEntry(end->DirectIndex());
        if (e != nullptr && e->dst.starts_with("5")) return true;
    }
    if (end->detail->cls != kDetailVerb || end->detail->kind != 6) return false;
    if (tail.empty()) return true;
    if (!finalParticles(tail)) return false;
    const Entry* e = end->DirectEntry(end->DirectIndex());
    return e != nullptr && e->dst.starts_with("5");
}

// Whether the sentence ending at last, in narration, ends in a plain present verb of an act
// (籠を見る, 歩く), not a state, a change or a potential (眠くなる, 花が咲いている, 書ける), and
// holds no adverb of habit (毎朝起きると顔を洗う).
bool NarratedPresentAct(Flusher& f, const Item* last, std::string_view end) {
    if (!f.w.settings.narrated || last->InQuote() || last->detail->cls != kDetailVerb || last->DirectIndex() < 0 ||
        last->selected < 0 || last->DetailRecord() == 4) {
        return false;
    }
    const Entry* e = last->DirectEntry(last->DirectIndex());
    if (e == nullptr || e->dst != "4다") return false;
    const char32_t c = DecodeLastRune(end).cp;
    if (std::u32string_view(U"うくぐすつぬぶむる").find(c) == std::u32string_view::npos) return false;
    const std::string lemma = output::Lemma(last->EntryText(last->selected), f.families);
    // A change (졸려지다, 되다), a state, a word with its own subject (花が咲く 꽃이 피다), or the bare
    // する of a habit (話をすると嬉しそうな顔をする).
    if (lemma.ends_with("되다") || lemma.ends_with("지다") || lemma.ends_with("있다") || lemma.ends_with("없다") ||
        Has(lemma, "이 ") || Has(lemma, "가 ") || last->group->surface.starts_with("な") || lemma == "하다") {
        return false;
    }
    for (const Item* x = f.w.chain.head; x != nullptr; x = x->next) {
        if (dict::InClass(HDTRANS_CLASS("adverb.habit"), x->group->surface) || dict::InClass(HDTRANS_CLASS("adverb.habitual"), x->group->surface) ||
            x->group->surface == "必ず") {
            return false;
        }
    }
    return true;
}

// Whether the clause of the と at item it acts on an object: a を before it, after the last comma
// or sentence mark (籠を置くと), not a happening (名前を入れると, 気に入られてしまうと) or a する.
bool ActsOnObject(Flusher& f, const Item* it) {
    if (it->group->surface.starts_with("しま") || it->group->surface.starts_with("ちゃ")) return false;
    // An attempt (選ぼうとすると) or the bare する of a noun (咳払いをすると) is no step of its own,
    // and a change in the present is a condition (十五歳になると集められる).
    const std::string lemma = output::Lemma(it->EntryText(it->selected), f.families);
    if (lemma == "하다" || LastLemmaWord(lemma) == "되다") return false;
    for (const Item* x = it->prev; x != nullptr; x = x->prev) {
        const std::string_view s = x->group->surface;
        if (s == "を") return true;
        if (s == "、" || s == "。" || s == "！" || s == "？" || s == "「" || s == "」" || s == "『" || s == "』") return false;
    }
    return false;
}

// Whether no subject or topic (が, は, も) stands between item it and last: the same subject
// goes on (籠を置くと、籠を見る), not a new one (春になると花が咲く).
bool SameSubjectAfter(const Item* it, const Item* last) {
    for (const Item* x = it->After(); x != nullptr; x = x->next) {
        const std::string_view s = x->group->surface;
        if (s == "が" || s == "は" || s == "も") return false;
        if (x == last) break;
    }
    return true;
}

bool QuoteVerbAhead(const Item* x);
bool WriteSayAhead(const Item* x);

// How strictly FoundAfterTo reads what was found: any discovery, only a state or finding (for ㄹ stems,
// whose -니 reads 여니, 드니), or whatever an ongoing act led to that did not break in on it (after
// ている).
enum class Finding { Any, Strict, Grown };

// Whether the Korean lemma of item it has a stem in ㄹ (열다, 들다).
bool RieulLemma(Flusher& f, const Item* it) {
    const std::string full = output::Lemma(it->EntryText(it->selected), f.families);
    std::string_view lemma = LastLemmaWord(full);
    if (lemma.ends_with("다")) lemma.remove_suffix(std::string_view("다").size());
    return !lemma.empty() && text::Final(DecodeLastRune(lemma).cp) == text::kFinalRieul;
}

// Whether a predicate between item it and last ends its clause in a contrast or a reason after a guess
// before a comma (思われるでしょうが、, されそうなので、), or is a present that goes on in し or is quoted.
bool PresentLinkBefore(const Item* it, const Item* last) {
    for (const Item* x = it->After(); x != nullptr && x != last; x = x->next) {
        if (x->DirectIndex() < 0) continue;
        const std::string_view d = x->DirectSurface();
        const std::string text = std::string(x->group->surface) + std::string(d);
        const bool comma = x->After() != nullptr && x->After()->group->surface == kJaComma;
        const bool link = d.ends_with("が") || d.ends_with("けど") || d.ends_with("けれど") || d.ends_with("けれども") ||
                          d.ends_with("ので") || d.ends_with("から");
        if (comma && link && (Has(text, "そう") || Has(text, "だろ") || Has(text, "でしょ"))) return true;
        // A present predicate that goes on in し or is quoted with って holds a general condition
        // (名前をつけると、命は短いし、, 仲良くなれるって言ってた): -면.
        const bool present = x->detail->Yougo() && !Has(d, "た") && !Has(d, "だっ");
        // The quoting って follows a plain form (なれるって, 短いって), not the て form (持って).
        // The quoting って follows a plain form (短いって, なれるって read なれ + って), not a godan て
        // form (持って); an ichidan stem ends in an e or i row kana.
        const std::string_view before = d.size() > std::string_view("って").size() ? d.substr(0, d.size() - std::string_view("って").size())
                                                                                   : std::string_view(x->group->surface);
        const bool quoted = d.ends_with("って") && (before != "い" || x->detail->cls == kDetailKeiyo) &&
                            std::u32string_view(U"るうくすつぬむぶぐいだえけげせぜてでねへべぺめれきぎしじちにひびぴみり")
                                    .find(DecodeLastRune(before).cp) != std::u32string_view::npos;
        // The listing し follows a plain form too (短いし, 行くし), not a 連用形 (取り出し、).
        const std::string_view lead = d.size() > std::string_view("し").size() ? d.substr(0, d.size() - std::string_view("し").size())
                                                                                 : std::string_view();
        const bool listing = comma && d.ends_with("し") && !lead.empty() &&
                             std::u32string_view(U"るうくすつぬむぶぐいだ").find(DecodeLastRune(lead).cp) != std::u32string_view::npos;
        const bool quoting = (quoted || (x->After() != nullptr && x->After()->group->surface == "って")) && x->After() != nullptr &&
                             QuoteVerbAhead(x->After()->group->surface == "って" ? x->After()->next : x->After());
        if (present && (listing || quoting)) return true;
    }
    return false;
}

// Whether a verb's Korean is an adjective, which takes no -자 (すっきりすると 개운하니, お腹が痛むと
// 아프니): an adjective's marker family, or the 하다 of a root of ko-root.hada-adjective (확실&AV@).
bool AdjectiveGloss(std::string_view target) {
    if (AdjectiveTarget(target)) return true;
    if (!target.ends_with("&AV@")) return false;
    const std::string_view root = target.substr(0, target.size() - 4);
    return dict::InClass(HDTRANS_CLASS("ko-root.hada-adjective"), root) ||
           dict::InClass(HDTRANS_CLASS("ko-root.hada-state"), root) ||
           dict::InClass(HDTRANS_CLASS("ko-root.mimetic-adjective"), root);
}

// The last word of the Korean lemma of verb item it, with the verbal noun before a bare する
// (確認すると 확인하다).
std::string VerbalNounLemma(Flusher& f, const Item* it) {
    const std::string word(LastLemmaWord(output::Lemma(it->EntryText(it->selected), f.families)));
    if (word != "하다" || it->prev == nullptr || it->prev->selected < 0 || it->prev->detail->Yougo()) return word;
    return output::Lemma(it->prev->EntryText(it->prev->selected), f.families) + word;
}

// Whether noun item x names a person or an animal: by its sem codes (VHn, VAm, QPN, QNP, QAA..QAH),
// or as a person's name in the name layer (芹沢).
bool PersonNoun(Flusher& f, const Item* x, bool subject = false) {
    if (x->detail->Yougo() || x->selected < 0) return false;
    // Someone, a count of people (二人, 数人), or as a subject an unknown katakana word, which is mostly
    // a name there (ロスウェが起きてきた).
    if (x->group->surface.starts_with("誰") || (x->group->surface.ends_with("人") && x->group->surface.size() <= 9)) return true;
    // お and one kanji as a subject is an old-style name (お朝, お雪), unless it is a dictionary word
    // with sem codes of its own (お金, お茶, お湯).
    if (subject && x->Attr(x->selected).empty() && x->group->surface.starts_with("お") &&
        x->group->surface.size() == std::string_view("お朝").size() &&
        text::IsKanji(text::DecodeRune(x->group->surface.substr(std::string_view("お").size())).cp)) {
        return true;
    }
    if (subject && x->Attr(x->selected).empty()) {
        bool katakana = !x->group->surface.empty();
        for (std::string_view t = x->group->surface; !t.empty();) {
            const text::Rune r = text::DecodeRune(t);
            katakana = katakana && ((r.cp >= 0x30A1 && r.cp <= 0x30FA) || r.cp == 0x30FC);
            t.remove_prefix(std::max<std::size_t>(r.size, 1));
        }
        if (katakana) return true;
    }
    const std::string_view attr = x->Attr(x->selected);
    for (std::size_t i = 0; i + 3 <= attr.size(); i += 3) {
        const std::string_view c = attr.substr(i, 3);
        if (c == "VHn" || c == "VAm" || c == "QPN" || c == "QNP" || (c >= "QAA" && c <= "QAH")) return true;
    }
    // A common word with sem codes of its own (前) or with kana of a word (深さ) is no name; a plural
    // or an honorific after a name is (山本ら).
    if (!x->Attr(x->selected).empty()) return false;
    std::string_view name = x->group->surface;
    for (const std::string_view suffix : {"たち", "ら", "さん", "くん", "ちゃん", "様"}) {
        if (name.size() > suffix.size() && name.ends_with(suffix)) {
            name.remove_suffix(suffix.size());
            break;
        }
    }
    for (std::string_view t = name; !t.empty();) {
        const text::Rune r = text::DecodeRune(t);
        if (r.cp >= 0x3041 && r.cp <= 0x309F) return false;
        t.remove_prefix(std::max<std::size_t>(r.size, 1));
    }
    const std::vector<dict::Record> names = f.w.snapshot.NameRecords(name);
    return std::any_of(names.begin(), names.end(), [](const dict::Record& r) { return r.codes->sem.HasPrefix("QPN"); });
}

// Whether noun item x is a single kanji read by its sound after another one, as an unknown name is
// (千莉 천리), not a dictionary word (技術).
bool SpelledName(const Item* x) {
    const auto spelled = [](const Item* y) {
        if (y == nullptr || y->selected < 0 || y->detail->Yougo()) return false;
        const text::Rune r = text::DecodeRune(y->group->surface);
        if (r.size != y->group->surface.size() || !text::IsKanji(r.cp)) return false;
        const std::optional<char32_t> k = dict::Reading(r.cp);
        return k.has_value() && text::DecodeRune(y->EntryText(y->selected)).cp == *k &&
               text::DecodeRune(y->EntryText(y->selected)).size == y->EntryText(y->selected).size();
    };
    return spelled(x) && spelled(x->prev) && x->prev->tokenIndex == x->tokenIndex;
}

// Whether the clause of a と at item it and the clause after it, up to last, have one person as subject
// and nobody else, so that person goes on to their own next act (spec GRM-40): 1 for a topic in は
// before the と (千莉は小さく笑うと、キッチンへ向かった), 2 for one right after it (そう言うと芹沢は、
// 上着を脱ぎ始めた), 0 otherwise.
int OwnNextAct(Flusher& f, const Item* it, const Item* last) {
    // Coming, leaving, hearing and asking (研究所を出ると, それを聞くと) lead into what follows, -자;
    // so does what happened to the doer (訊ねられると) or an attempt (往こうとすると).
    const std::string lemma = output::Lemma(it->EntryText(it->selected), f.families);
    const std::string_view input = std::string_view(it->text).substr(it->start, it->length);
    if (dict::InClass(HDTRANS_CLASS("ko-verb.lead-in"), LastLemmaWord(lemma)) || Has(input, "れる") || Has(input, "られ") ||
        Has(lemma, "려고") ||
        (it->prev != nullptr && (it->prev->group->surface == "と" ||
                                 (it->prev->DirectIndex() >= 0 && it->prev->DirectSurface().ends_with("と"))))) {
        return 0;
    }
    const auto marked = [&](const Item* x) {
        if (x->group->surface != "は" || x->prev == nullptr) return false;
        // The plural after a name (山本らは).
        const Item* n = x->prev;
        if ((n->group->surface == "ら" || n->group->surface == "たち" || n->group->surface == "達") && n->prev != nullptr) n = n->prev;
        return !n->detail->Yougo() && n->selected >= 0 && (PersonNoun(f, n) || SpelledName(n));
    };
    // A topic in は before the と spans both clauses; a subject in が there is the と clause's own.
    int before = 0;
    for (const Item* x = it->prev; x != nullptr; x = x->prev) {
        const std::string_view s = x->group->surface;
        if (s == "。" || InSet(kSentenceEndItems, s) || s == "「" || s == "」" || s == "『" || s == "』") break;
        if (x->DirectIndex() >= 0 && x->DirectSurface().ends_with("と")) break;
        if (s == "という" || QuotingAfter(x)) break;
        // A clause linked before (辞したが、) has its own topic.
        const Item* pred = nullptr;
        if (x->detail->Yougo() && !LinkText(x, pred).empty()) break;
        if (s == "も" || (!x->detail->Yougo() && s.ends_with("が"))) return 0;
        if (marked(x)) before++;
    }
    // A topic in は right after the と with no comma between (そう言うと芹沢は、) is the doer of both; a
    // subject in が there is someone else's (話すとお爺さんが入ってきた).
    const Item* x = it->After();
    int after = 0;
    if (x != nullptr && x != last && !x->detail->Yougo() && x->next != nullptr && x->next != last && marked(x->next)) {
        after = 1;
        x = x->next->next;
    }
    if (x != nullptr && x->group->surface == kJaComma) x = x->next;
    // At the same time (開くと、同時に叫んだ) both happen at once, -자.
    if (x != nullptr && (x->group->surface.starts_with("同時に") || x->group->surface == "同時")) return 0;
    // Anyone else named in the main clause answers the と (撫でると、彼女は目を細めた; 告げると、
    // みんな集まってきた).
    for (; x != nullptr; x = x->next) {
        const std::string_view s = x->group->surface;
        if (s == "が" || s == "は" || s == "も" || s == "には" || s == "にも") return 0;
        if (x->detail->Yougo() && x->selected >= 0 && Has(s, "が")) {
            // Only a row that holds its own subject (声が上がる 목소리가 나오다), not a stem in が (立ち上がる).
            const std::string own = output::Lemma(x->EntryText(x->selected), f.families);
            if (Has(own, "이 ") || Has(own, "가 ")) return 0;
        }
        if (!x->detail->Yougo() && x->selected >= 0 && PersonNoun(f, x)) return 0;
        if (x == last) break;
    }
    if (before + after != 1) return 0;
    return before == 1 ? 1 : 2;
}

// Whether a person or an animal, as the subject after the と of item it, answers it with an act of
// their own before last (彼女を見ると、彼女は笑った).
bool PersonAnswers(Flusher& f, const Item* it, const Item* last) {
    for (const Item* x = it->After(); x != nullptr && x != last; x = x->next) {
        const std::string_view s = x->group->surface;
        if ((s == "が" || s == "は" || s == "も") && x->prev != nullptr && x->prev->selected >= 0 &&
            PersonNoun(f, x->prev)) {
            return true;
        }
    }
    return false;
}

// Whether the sentence ending at last tells what an ongoing act led to: a change (理解できるように
// なった, 力が抜けてきた), a feeling (気がした, 感じた) or an understanding (わかった).
bool OutcomeEnd(Flusher& f, const Item* last) {
    const Item* v = AfterTeForm(last) && last->prev != nullptr ? last->prev : last;
    if (v->selected < 0) return false;
    if (v->group->surface.starts_with("気が")) return true;
    const std::string lemma = output::Lemma(v->EntryText(v->selected), f.families);
    const std::string_view word = LastLemmaWord(lemma);
    // なる, not a passive in 되다 (ノックされた 노크되다).
    if ((lemma == "되다" && !v->group->surface.starts_with("さ")) || lemma.ends_with(" 되다") || word.ends_with("지다") ||
        word == "들다" || word == "느끼다" || word == "알다" || word == "깨닫다") {
        return true;
    }
    return lemma.ends_with("알게 되다");
}

// Whether the sentence ending at last, after the と of item it, tells what was found rather than
// the next act (spec GRM-40): the と verb is a state that goes on (考え事をしていると) or a thought
// (そう思うと); the end is a state of being or one an act left, an adjective, a copula, or a sight,
// a sound or a finding (ko-verb.found: 誰もいなかった, 書かれていた, 暗かった, 目に入った, わかった);
// or a state in ている follows a new subject or a verb of perceiving (男たちが待っていた, 気づくと
// 朝になっていた), or a verb of perceiving meets a new subject. Anything else is the next act, -자
// (立ち上がると、部屋を出て行った 일어서자).
bool FoundAfterTo(Flusher& f, const Item* it, const Item* last, Finding finding) {
    const std::string full = output::Lemma(it->EntryText(it->selected), f.families);
    // The と of a state that goes on finds what follows (考え事をしていると 하고 있으니), except where
    // the caller asks what it grew into.
    if (finding != Finding::Grown &&
        (full.ends_with("고 있다") || full.ends_with("어 있다") || full.ends_with("아 있다") || LastLemmaWord(full).starts_with("있"))) {
        return true;
    }
    // A verb after a て form (追ってゆくと, 追掛けて入ると) goes on from it into what it finds; しまう
    // closes the act instead (片付けてしまうと、部屋を出た 정리해버리자).
    const std::string_view helper = it->group->surface;
    const std::string_view itInput = it->prev != nullptr ? std::string_view(it->prev->text).substr(it->prev->start, it->prev->length)
                                                         : std::string_view();
    const bool closes = helper.starts_with("しま") || helper.starts_with("ちゃ") || helper.starts_with("じゃ");
    // ... unless what closed was done to one (指摘されてしまうと 지적받아버리니).
    if (finding == Finding::Any && AfterTeForm(it) && (!closes || Has(itInput, "され") || Has(itInput, "られ"))) {
        return true;
    }
    // Coming to (気づくと, 我に返ると) finds where one is, also when the analysis split the end
    // (気づくと目の前につぐみがいた).
    if (dict::StartsWithMember(HDTRANS_CLASS("verb.come-to"), std::string(it->group->surface) + std::string(it->DirectSurface())) > 0) {
        const std::string_view in = std::string_view(last->text).substr(last->start, last->length);
        for (const std::string_view e : {"がいた", "にいた", "はいた", "もいた", "があった", "にあった", "なっていた"}) {
            if (in.ends_with(e)) return true;
        }
    }
    // A thought finds what follows (そう考えると 그렇게 생각하니, 思い出すと 생각해 내니).
    if (finding != Finding::Grown && Has(full, "생각")) return true;
    // A phrase (정신을 차리다) matches the whole lemma's end, a word the end of its last word (돌아보다).
    const bool perceive = std::ranges::any_of(dict::ClassMembers(HDTRANS_CLASS("ko-verb.perceive")), [&](std::string_view v) {
        return v.find(' ') != std::string_view::npos ? full.ends_with(v) : LastLemmaWord(full).ends_with(v);
    });
    bool subject = false;
    bool person = false;
    for (const Item* x = it->After(); x != nullptr; x = x->next) {
        const std::string_view s = x->group->surface;
        if (s == "が" || s == "は" || s == "も" || s == "には" || s == "にも") {
            subject = true;
            // A person or a voice acts or answers (貴族から賛成の声が上がった), no sight that came.
            if (x->prev != nullptr && x->prev->selected >= 0 &&
                // お read apart from one kanji (お + 朝) is a name that no dictionary word joins.
                (PersonNoun(f, x->prev, true) || x->prev->group->surface.ends_with("声") ||
                 (x->prev->prev != nullptr && x->prev->prev->group->surface == "お" &&
                  text::DecodeRune(x->prev->group->surface).size == x->prev->group->surface.size() &&
                  text::IsKanji(text::DecodeRune(x->prev->group->surface).cp)))) {
                person = true;
            }
        }
        // Someone named with no particle (誰か立っていた).
        if (s.starts_with("誰") && !x->detail->Yougo() && x->next != nullptr && x->next->group->surface != "の") {
            subject = true;
            person = true;
        }
        // A verb row that holds its own subject (雨が降る 비가 오다).
        if (x->detail->Yougo() && x->selected >= 0 && Has(s, "が")) {
            const std::string own = output::Lemma(x->EntryText(x->selected), f.families);
            if (Has(own, "이 ") || Has(own, "가 ")) subject = true;
            if (Has(s, "声が")) person = true;
        }
        if (x == last) break;
    }
    // A subject that acts on an object (千里は俺の手を包み込んだ) is an agent, whatever its noun.
    bool acting = false;
    bool seenSubject = false;
    for (const Item* x = it->After(); x != nullptr && x != last; x = x->next) {
        const std::string_view s = x->group->surface;
        if (s == "が" || s == "は") seenSubject = true;
        if (seenSubject && s == "を") acting = true;
    }
    std::string end(last->group->surface);
    if (last->DirectIndex() >= 0) end += std::string(last->DirectSurface());
    const std::string lemma = last->selected >= 0 ? output::Lemma(last->EntryText(last->selected), f.families) : "";
    const std::string_view word = LastLemmaWord(lemma);
    // The いる of ている, not the いく of ていく (加わっていった), also in respect (弾いておられた).
    const std::string_view lastSurface = last->group->surface;
    const bool progressive = AfterTeForm(last) && (lastSurface == "居" || lastSurface.starts_with("おら") ||
                                                   lastSurface.starts_with("居ら") || lastSurface.starts_with("いらっしゃ") ||
                                                   (lastSurface == "い" && !end.starts_with("いっ") &&
                                                    !end.starts_with("いか") && !end.starts_with("いき")));
    const bool being = !progressive && (word.starts_with("있") || word.starts_with("없"));
    // A state an act left (書かれていた 쓰여 있었다, 濡れていた 젖어 있었다), not one going on (降っていた 오고 있었다).
    const Entry* before = progressive && last->prev->DirectIndex() >= 0 ? last->prev->DirectEntry(last->prev->DirectIndex()) : nullptr;
    const bool left = before != nullptr && !before->dst.starts_with("1고");
    // The verb before an auxiliary of its て form (見えてきた, 迎えてくれた, 出てきた) tells what came.
    // The て may sit in the text between them rather than in the verb's ending (ドキドキしてきた).
    const std::string_view lead = last->start > 0 ? std::string_view(last->text).substr(0, last->start) : std::string_view();
    const bool afterTe = AfterTeForm(last) || (last->prev != nullptr && last->prev->tokenIndex == last->tokenIndex &&
                                               (lead.ends_with("て") || lead.ends_with("で")));
    const Item* main = afterTe && !progressive && last->prev != nullptr && last->prev->selected >= 0 ? last->prev : last;
    const std::string mainLemma = main->selected >= 0 ? output::Lemma(main->EntryText(main->selected), f.families) : "";
    const auto in = [&](auto cls, const std::string& l) {
        return std::ranges::any_of(dict::ClassMembers(cls), [&](std::string_view v) { return l == v || l.ends_with(" " + std::string(v)); });
    };
    // What one found, met or felt (見つけた, 出会った, 感じた), and anything a subject that is no person
    // did (黒いものが出てきた, 視界が開けた); a person's act answers the と (お爺さんが入ってきた 이야기하자).
    const Item* verb = progressive && last->prev != nullptr && last->prev->selected >= 0 ? last->prev : main;
    const std::string verbLemma = verb->selected >= 0 ? output::Lemma(verb->EntryText(verb->selected), f.families) : "";
    const std::string_view verbWord = LastLemmaWord(verbLemma);
    const std::string_view verbEnding = verb->DirectIndex() >= 0 ? verb->DirectSurface() : std::string_view();
    const std::string_view verbInput = std::string_view(verb->text).substr(verb->start, verb->length);
    // A change of なる (寂しくなった 쓸쓸해졌다) or a passive or spontaneous ending (満たされた, 感じられた).
    const bool becomes = verb->group->surface.starts_with("な") || verb->group->surface.ends_with("な") ||
                         verb->group->surface.starts_with("成");
    const bool undergone = verbWord.ends_with("되다") || becomes ||
                           (verb->detail->Yougo() && verb->detail->cls != kDetailKeiyo &&
                            (Has(verbEnding, "れ") || Has(verbInput, "され") || Has(verbInput, "られ")));
    // Coming out at a place after going (学園の外れまで来ると池のほとりに出た 오니), meeting a sight (歩いているエナを見かけた), seeing a
    // scene (立っているのを見た).
    const Item* q = main->prev;
    const std::string_view going = LastLemmaWord(full);
    const bool travel = going.ends_with("가다") || going.ends_with("오다") || going == "걷다" || going.ends_with("오르다");
    const bool arrived = travel && (verbWord == "나오다" || verbWord == "나가다") && q != nullptr &&
                         (q->group->surface.ends_with("に") || q->group->surface.ends_with("へ"));
    // A start of surprise or a run into something (ぎょっとした, 扉にぶち当たった: verb.come-upon) or a
    // sight that came into view (視界に入った).
    const std::string_view ms = main->group->surface;
    const bool startled = dict::StartsWithMember(HDTRANS_CLASS("verb.come-upon"), ms) > 0 ||
                          (q != nullptr && dict::StartsWithMember(HDTRANS_CLASS("verb.come-upon"), q->group->surface) > 0) ||
                          Has(ms, "視界に") || Has(ms, "目に入") || Has(ms, "眼に") ||
                          (q != nullptr && (q->group->surface.ends_with("視界に") || q->group->surface.ends_with("目に") ||
                                            q->group->surface.ends_with("眼に") ||
                                            (q->group->surface == "に" && q->prev != nullptr &&
                                             (q->prev->group->surface == "視界" || q->prev->group->surface == "目" ||
                                              q->prev->group->surface == "眼"))));
    const bool sighted = startled || main->group->surface.starts_with("見かけ") || main->group->surface.starts_with("見掛け") ||
                         ((verbWord == "보다" || ms.starts_with("認め")) && q != nullptr &&
                          (q->group->surface == "のを" || (q->DirectIndex() >= 0 && q->DirectSurface().ends_with("のを")) ||
                           (q->group->surface == "を" && q->prev != nullptr &&
                            (q->prev->group->surface == "の" ||
                             (q->prev->DirectIndex() >= 0 && q->prev->DirectSurface().ends_with("の"))))));
    // Going, coming or flinching (お金が帰って来た, お尻がぴくんと跳ねた) is done by someone or by a
    // body that answers the act, whatever the noun.
    const bool answering = in(HDTRANS_CLASS("ko-verb.answer-move"), mainLemma) ||
                           in(HDTRANS_CLASS("ko-verb.answer-move"), std::string(LastLemmaWord(mainLemma)));
    if (answering && subject) person = true;
    const bool found = in(HDTRANS_CLASS("ko-verb.found"), lemma) || in(HDTRANS_CLASS("ko-verb.found"), mainLemma) ||
                       (subject && !person && !(acting && !(progressive || being || left || (afterTe && (lastSurface == "あ" || lastSurface == "い"))))) || (undergone && !(subject && person)) || arrived ||
                       sighted;
    // A sound or a smell (物音がした 소리가 났다), a feeling (気がした), a sight (見えてきた), a gradual change
    // (なってきた) or a state named by an adjective (暗くて困った).
    const Item* p = main->prev;
    const bool sensed = (main->group->surface == "し" || main->group->surface == "する") && p != nullptr && p->group->surface == "が" &&
                        p->prev != nullptr && dict::EndsWithMember(HDTRANS_CLASS("noun.sensed"), p->prev->group->surface) > 0;
    // A change that grew (声が高くなってきた, なってきた read as one word).
    const bool growing = (last->group->surface.starts_with("な") || last->group->surface.ends_with("な") ||
                          last->group->surface.ends_with("なって")) &&
                         (Has(end, "てき") || Has(end, "てく") || Has(end, "って"));
    const bool felt = growing || main->group->surface.starts_with("気が") || main->group->surface.starts_with("見え") ||
                      main->group->surface.starts_with("聞こえ") || (main != last && (last->group->surface == "き" || last->group->surface == "来" || last->group->surface == "く") &&
                       (LastLemmaWord(mainLemma) == "되다" || LastLemmaWord(mainLemma).ends_with("지다"))) ||
                      (last->selected >= 0 && AdjectiveGloss(last->EntryText(last->selected)));
    // A copula split after its noun (殺風景で + あった).
    const std::string tail = (last->prev != nullptr && last->prev->DirectIndex() >= 0 ? std::string(last->prev->DirectSurface()) : "") + end;
    // A nominalised past (出て行ったのだった) tells what happened, no state.
    const bool copula = !ToldPast(last) && (tail.ends_with("だった") || tail.ends_with("であった") || tail.ends_with("でした"));
    const bool state = being || left || found || sensed || felt || last->detail->cls == kDetailKeiyo || copula;
    const bool held = progressive || Has(end, "ていた") || Has(end, "でいた") || end.ends_with("てた") || end.ends_with("でた");
    // What one finds in a strict sense: a state, a finding, a sight, a smell or a start of feeling, not
    // any event that followed (窓を開けると、空気が流れ込んできた stays 열자).
    const bool kept = being || left || copula || last->detail->cls == kDetailKeiyo || sighted || sensed ||
                      in(HDTRANS_CLASS("ko-verb.found"), lemma) || in(HDTRANS_CLASS("ko-verb.found"), mainLemma) ||
                      main->group->surface.starts_with("気が") || main->group->surface.starts_with("見え") ||
                      (last->selected >= 0 && AdjectiveGloss(last->EntryText(last->selected)));
    // Touching or running into something (白崎は…触れてきた) is no finding for a ㄹ stem.
    // Someone saying something (それは若者に言っていた) acts; it is no state found.
    const bool saying = dict::StartsWithMember(HDTRANS_CLASS("verb.quote-start"), verb->group->surface) > 0;
    if (finding == Finding::Strict) return !(saying && held) && ((kept && !startled) || (held && subject));
    // An ongoing act that a feeling or a change grows out of (見ていると、ドキドキしてきた, 思えてきた), not
    // a voice or a happening that breaks in (歩いていると、声が聞こえてきた, ドアがノックされた).
    if (finding == Finding::Grown) {
        // What breaks in on an ongoing act takes -는데: someone who acts (従者が近づいてきた; 誰か立って
        // いた), something done (ドアがノックされた), a voice (声が聞こえてきた) or a happening
        // (ko-verb.break-in: 会見が始まった, ドアが開いた). Anything else grew out of it, -니
        // (見ていると、胸がドキドキしてきた).
        const std::string_view lastInput = std::string_view(last->text).substr(last->start, last->length);
        const bool named = copula || last->detail->cls == kDetailKeiyo ||
                           (being && !Has(lastInput, "てい") && !Has(lastInput, "でい"));
        const bool done = Has(verbInput, "られ") || Has(verbInput, "され");
        const bool breaksIn = (subject && person && !named) || done || main->group->surface.starts_with("聞こえ") ||
                              in(HDTRANS_CLASS("ko-verb.break-in"), mainLemma);
        return !breaksIn;
    }
    // A state going on with no one named, and no topic before the と, is what the act came upon (伺うと、
    // バイオリンを弾いておられた; 彼は窓を開けると、外を見ていた stays the doer's).
    bool topic = false;
    for (const Item* x = it->prev; x != nullptr && x->group->surface != "。" && !InSet(kSentenceEndItems, x->group->surface); x = x->prev) {
        if (x->group->surface == "は") topic = true;
    }
    // Time going by (しばらくたつと, 七日たつと) only leads to the scene, -자.
    const std::string_view ts = it->group->surface;
    const bool elapsing = ts == "た" || ts == "経" || ts == "過ぎ" || ts == "すぎ" || LastLemmaWord(full) == "지나다";
    const bool unnamed = progressive && !subject && !topic && !elapsing;
    return state || unnamed || (held && (perceive || subject)) || (perceive && subject);
}

}  // namespace

// A と of saying after a manner of speaking (率直に言うと, 単刀直入に申し上げると) or of judging from
// something (物音から判断すると) frames what follows, -면 (말하면, 말씀드리면, 판단하면) as the
// dictionary idioms do (正直に言うと 솔직히 말하면), never a step of the story.
void DiscourseTo(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!it->detail->Yougo() || it->DirectIndex() < 0 || it->DirectSurface() != "と" || it->prev == nullptr) continue;
        const Entry* e = it->DirectEntry(it->DirectIndex());
        if (e == nullptr || !e->dst.starts_with("2면")) continue;
        const std::string lemma = output::Lemma(it->EntryText(it->selected), f.families);
        const std::string_view word = LastLemmaWord(lemma);
        const bool saying = word == "말하다" || word == "말씀드리다";
        const bool judging = word == "판단하다";
        const Item* p = it->prev;
        std::string manner(p->group->surface);
        if (p->prev != nullptr && (manner == "に" || manner == "を" || manner == "で")) manner = std::string(p->prev->group->surface) + manner;
        if ((saying && dict::InClass(HDTRANS_CLASS("adverb.speak-manner"), manner)) || (judging && p->group->surface == "から")) {
            it->AssignDirectSlot(it->DirectIndex(), "2면");
        }
    }
}

void PastSequence(Flusher& f) {
    DiscourseTo(f);
    const Item* last = nullptr;
    for (const Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        const std::string_view s = it->group->surface;
        if (it->detail->Yougo() || !Has(" 、 。 ！ ？ ! ? … ‥ 」 』 ） よ ね な ぞ ぜ わ さ ", " " + std::string(s) + " ")) {
            last = it;
        }
    }
    if (last == nullptr) return;
    std::string end(last->group->surface);
    if (last->DirectIndex() >= 0) end += std::string(last->DirectSurface());
    // Narration in the present tells its steps as the past does (籠を置くと、籠を見る 바구니를 두자, 바구니를
    // 본다), a と only, of an act on an object by the subject that goes on.
    const bool past = PastEnd(last);
    const bool present = !end.ends_with("た") && !past && NarratedPresentAct(f, last, end);
    // From the end back, so that a later と already read as a step lets an earlier one join too
    // (気付くと立ち上がり、頭を下げると出かけて行った).
    for (Item* it = last->prev; it != nullptr; it = it->prev) {
        if (!it->detail->Yougo() || it->DirectIndex() < 0) continue;
        Entry* e = it->DirectEntry(it->DirectIndex());
        if (e == nullptr) continue;
        const Item* close = EndFor(it, last);
        if (close == nullptr) continue;
        const bool steps = close == last ? past || present : PastEnd(close);
        if (!steps) continue;
        const bool told = close == last && present;
        if (told && (it->DirectSurface() != "と" || e->dst != "2면(자)" || !SameSubjectAfter(it, last) ||
                     !ActsOnObject(f, it))) {
            continue;
        }
        const std::string_view d = it->DirectSurface();
        const bool to = d == "と";
        const bool tara = d.ends_with("ら") && it->detail->cls == kDetailVerb;
        const bool seeing = e->dst == "2면" && (d.ends_with("ば") || to || tara) &&
                            output::Lemma(it->EntryText(it->selected), f.families).ends_with("보다");
        if ((to || tara) && ConditionAround(f, it, close)) continue;
        // A clause that ends in a link after a present (思われるでしょうが) holds the と, also past a
        // comma (GRM-175): こうやって指摘すると、…と思われるでしょうが 지적하면.
        if (to && PresentLinkBefore(it, close)) continue;
        // A verb of writing or telling ahead takes the clause as its quotation (QuoteTo).
        if (to && it->After() != nullptr && it->After()->group->surface != kJaComma && WriteSayAhead(it->After())) continue;
        if (tara && UnsaidTara(it, close)) continue;
        // てみれば before a past is what one found on trying, also without a comma (出かけてみれば
        // 出会ったのは 나가 보니 만난 것은); てみると and てみたら are, when they join an event.
        const std::string_view stem = it->group->surface;
        const bool tried = seeing && (stem.ends_with("てみ") || stem.ends_with("でみ") ||
                                      (stem == "み" && AfterTeForm(it)));
        // A point of view (長期的に見れば, 目で見れば, 外から見れば) is no step of the story.
        const bool viewpoint = it->prev != nullptr && (it->prev->group->surface.ends_with("的に") ||
                                                      it->prev->group->surface.ends_with("目で") ||
                                                      it->prev->group->surface.ends_with("から"));
        const bool paused = it->After() != nullptr && it->After()->group->surface == kJaComma;
        const bool joined = (to || tara) && (e->dst == "2면(자)" || seeing) && FollowedEvent(f, it, close);
        if (tried && !tara && (d.ends_with("ば") || paused || joined)) {
            it->AssignDirectSlot(it->DirectIndex(), "2니");
        } else if (it->After() == nullptr || (!paused && !joined)) {
            continue;
        } else if (seeing && !viewpoint && !tara) {
            // Looking finds what follows (時計を見ると、早過ぎた 보니) unless a person answers the look
            // (彼女を見ると、彼女は笑った 보자).
            const bool found = !to || tried || FoundAfterTo(f, it, close, Finding::Any);
            const int own = found ? 0 : OwnNextAct(f, it, close);
            it->AssignDirectSlot(it->DirectIndex(), own == 1   ? "1고는"
                                                    : own == 2 ? "1고"
                                                    : !found && PersonAnswers(f, it, close) ? "1자"
                                                                                             : "2니");
        } else if (e->dst != "2면(자)" && !(seeing && tara && !viewpoint)) {
            continue;
        } else if (to && dict::InClass(HDTRANS_CLASS("ko-verb.look"), VerbalNounLemma(f, it))) {
            // Looking finds what follows (時計を見ると、早過ぎた 보니) unless a person answers the look.
            // てみると finds whatever follows (GRM-178: 拾い読みしてみると、彼は気がついた 보니).
            const bool triedLook = stem.ends_with("てみ") || stem.ends_with("でみ") || (stem == "み" && AfterTeForm(it));
            // A person who looks and then acts (彼女は振り返ると、にっこり笑った) goes on, -고는, as GRM-40.
            const bool found = triedLook || FoundAfterTo(f, it, close, Finding::Any);
            const int own = found ? 0 : OwnNextAct(f, it, close);
            it->AssignDirectSlot(it->DirectIndex(), own == 1   ? "1고는"
                                                    : own == 2 ? "1고"
                                                    : !found && PersonAnswers(f, it, close) ? "1자"
                                                                                             : "2니");
        } else if (to && ((AfterTeForm(it) && LastLemmaWord(output::Lemma(it->EntryText(it->selected), f.families)) == "있다") ||
                          output::Lemma(it->EntryText(it->selected), f.families).ends_with("고 있다"))) {
            // The いる of ている is the background of what came, -는데 (考え事をしていると三人が帰ってきた
            // 생각을 하고 있는데), and the cause of what it led to, -니 (聞いていると、わかるようになった).
            it->AssignDirectSlot(it->DirectIndex(),
                                 OutcomeEnd(f, close) || FoundAfterTo(f, it, close, Finding::Grown) ? "2니" : "1는데");
        } else if (to && !AdjectiveGloss(it->EntryText(it->selected)) &&
                   (!FoundAfterTo(f, it, close, RieulLemma(f, it) ? Finding::Strict : Finding::Any) ||
                    LastLemmaWord(output::Lemma(it->EntryText(it->selected), f.families)) == "알다")) {
            // A ㄹ stem takes -니 before a finding too (문을 여니); only 알다 keeps -자 (아니 reads as a no).
            // The same person goes on: -고는 after a topic before the と, plain -고 before a topic right
            // after it, so that 는 does not stack (そう言うと芹沢は、 그렇게 말하고 세리자와는,).
            const int own = FoundAfterTo(f, it, close, RieulLemma(f, it) ? Finding::Strict : Finding::Any) ? 0 : OwnNextAct(f, it, close);
            it->AssignDirectSlot(it->DirectIndex(), own == 1 ? "1고는" : own == 2 ? "1고" : "1자");
        } else if (to) {
            it->AssignDirectSlot(it->DirectIndex(), "2니");
        } else if (tara && OtherSubject(f, it)) {
            it->AssignDirectSlot(it->DirectIndex(), "1자");
        } else if (tara) {
            it->AssignDirectSlot(it->DirectIndex(), "5더니");
        }
    }
}


bool SentenceEnd(const Worker& w, const Item* it) {
    std::string_view after = From(it->text, it->start + it->length);
    if (after.empty() && it->tokenIndex + 1 < w.TokenCount()) after = w.Tok(it->tokenIndex + 1).text;
    return UtteranceEnd(w, it) || RuneIn(text::DecodeRune(after).cp, "！？!?");
}

bool QuoteEnd(const Worker& w, const Item* it) {
    std::string_view rest = From(it->text, it->start + it->length);
    if (rest.empty() && it->tokenIndex + 1 < w.TokenCount()) {
        if (w.Span(it->tokenIndex + 1) != 0) return false;
        rest = w.Tok(it->tokenIndex + 1).text;
    }
    return rest.empty() || RuneIn(text::DecodeRune(rest).cp, "！？!?。．.」』）)≫》】〉＞");
}

bool PeriodRunEnd(const Worker& w, const Item* it) {
    std::string_view rest = From(it->text, it->start + it->length);
    int token = it->tokenIndex + 1;
    int periods = 0;
    // ..., 。。。, ．．． or . . ., one token each or not; the spaces of a spaced run may stand in tokens of their own.
    while (true) {
        while (!rest.empty()) {
            const text::Rune r = text::DecodeRune(rest);
            if (RuneIn(r.cp, "。．.")) {
                periods++;
            } else if (r.cp != U' ') {
                break;
            }
            rest.remove_prefix(r.size);
        }
        if (!rest.empty() || token >= w.TokenCount()) break;
        const int type = w.Tok(token).type;
        if (type == tokenizer::kTypeEnd || type == tokenizer::kTypeNewline) break;
        if (w.Span(token) != 0) return false;
        rest = w.Tok(token++).text;
    }
    // The run ends the line or the quote: nothing but a closing mark follows.
    return periods >= 2 && (rest.empty() || RuneIn(text::DecodeRune(rest).cp, "」』）)"));
}

bool QuoteVerbFollows(const Item* it) {
    if (it == nullptr) return false;
    if (it->group->surface == "聞") return true;
    if (dict::StartsWithMember(HDTRANS_CLASS("verb.quote-start"), it->group->surface) > 0) return true;
    if (dict::StartsWithMember(HDTRANS_CLASS("verb.quote-stem"), it->group->surface) == 0) return false;
    // Another word that starts like one, read with its ending and the two words after it
    // (想像以上, 想像を絶する, 仰天, 決まりきった, 気付かないうちに), quotes nothing, nor the adverb
    // 決まって (決まっている is the verb).
    std::string span;
    const Item* x = it;
    for (int n = 0; n < 3 && x != nullptr; n++, x = x->next) {
        span += x->group->surface;
        if (x->DirectIndex() >= 0) span += std::string(x->DirectSurface());
    }
    if (dict::StartsWithMember(HDTRANS_CLASS("word.quote-stem-other"), span) > 0) return false;
    const std::string whole = std::string(it->group->surface) + std::string(it->DirectIndex() >= 0 ? it->DirectSurface() : "");
    const bool auxiliary = it->next != nullptr && AfterTeForm(it->next) &&
                           dict::InClass(HDTRANS_CLASS("verb.te-state-aux"), it->next->group->surface);
    return auxiliary || !dict::InClass(HDTRANS_CLASS("adverb.habit-clause"), whole);
}

namespace {

// Whether a verb of thinking stands within four items after it, with no predicate and no clause
// boundary in between.
bool ThinkingVerbAhead(const Item* it) {
    const Item* x = it->After();
    for (int n = 0; n < 5 && x != nullptr && x->selected >= 0; n++, x = x->next) {
        if (dict::StartsWithMember(HDTRANS_CLASS("verb.thinking-start"), x->group->surface) > 0) return n > 0;
        const char cls = At(x->Code(x->selected), 0);
        if (cls == '4' || cls == '6' || cls == '7') return false;
    }
    return false;
}

// Whether a verb of saying or thinking stands within six items from x on, with no
// predicate before it (いけないと、散々親父から言われていた).
bool QuoteVerbAhead(const Item* x) {
    for (int n = 0; n < 6 && x != nullptr && x->selected >= 0; n++, x = x->next) {
        if (QuoteVerbFollows(x)) return true;
        const char cls = At(x->Code(x->selected), 0);
        if (cls == '4' || cls == '6' || cls == '7') return false;
    }
    return false;
}

// Whether a verb of saying or thinking or a gesture of answering (verb.answer-gesture: 頷く,
// 首を振る, 付け加える) stands within six items from x on, with only the speaker and adverbs before
// it: nouns, adverbs and the particles は, が, も, の (異論はないと頷いた, 風習だとアワイは最後に付け加えた).
bool AnswerVerbAhead(const Item* x) {
    for (int n = 0; n < 6 && x != nullptr && x->selected >= 0; n++, x = x->next) {
        if (QuoteVerbFollows(x) || dict::StartsWithMember(HDTRANS_CLASS("verb.answer-gesture"), x->group->surface) > 0) {
            return true;
        }
        const char cls = At(x->Code(x->selected), 0);
        const std::string_view s = x->group->surface;
        if (cls != '1' && cls != '3' && !(cls == '2' && (s == "は" || s == "が" || s == "も" || s == "の"))) return false;
    }
    return false;
}

// Whether a verb of writing, telling or promising (verb.write-say: 書き残す, お話しする, 約束する) stands
// within six items from x on, with no predicate before it.
bool WriteSayAhead(const Item* x) {
    for (int n = 0; n < 6 && x != nullptr && x->selected >= 0; n++, x = x->next) {
        if (dict::StartsWithMember(HDTRANS_CLASS("verb.write-say"), x->group->surface) > 0) return true;
        const char cls = At(x->Code(x->selected), 0);
        if (cls == '4' || cls == '6' || cls == '7') return false;
    }
    return false;
}

// Whether the next item is a verb of thinking or wishing (思う, 考える, 願う, 祈る, 望む).
bool WishVerbNext(const Item* x) {
    if (x == nullptr || x->selected < 0) return false;
    for (const std::string_view v : {"思", "おもう", "おもっ", "考え", "願", "祈", "望"}) {
        if (x->group->surface.starts_with(v)) return true;
    }
    return false;
}

// Whether the item is a verb of saying or thinking whose と ends the utterance.
bool SayingConditional(const Item* it) {
    const std::string_view s = it->group->surface;
    return s.ends_with("思") || s.ends_with("言") || (s == "い" && it->prev != nullptr && it->prev->group->surface.ends_with("と"));
}

// Reads 聞く after a quotation as 듣다.
void HearSense(Flusher& f, Item* it) {
    if (it != nullptr && it->group->surface.starts_with("聞")) SelectLemma(f, it, "듣다");
}

}  // namespace

void QuoteTo(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (it->DirectIndex() < 0) {
            if (it->group->surface == "だと" && it->prev != nullptr &&
                (!it->prev->detail->Yougo() || it->prev->DirectSurface().ends_with("の")) &&
                (QuoteEnd(f.w, it) || QuoteVerbFollows(it->After()) || ThinkingVerbAhead(it) || AnswerVerbAhead(it->After()))) {
                SelectLemma(f, it, "(이)라고");
                HearSense(f, it->After());
            }
            continue;
        }
        std::string_view d = it->DirectSurface();
        Entry* e = it->DirectEntry(it->DirectIndex());
        if (e == nullptr) continue;
        // An ending that takes the comma after と (ないと、) quotes when a verb of saying or
        // thinking follows in the clause (時間がないと、彼は言った 시간이 없다고, 그는 말했다).
        const bool paused = d.ends_with(std::string("と") + std::string(kJaComma));
        if (paused) d.remove_suffix(kJaComma.size());
        if (d.ends_with("と")) HearSense(f, it->After());
        if (!d.ends_with("と") || (!e->dst.starts_with("2면") && !e->dst.starts_with("1다면"))) continue;
        const bool end = QuoteEnd(f.w, it);
        const std::string ja = it->group->surface + std::string(d);
        if (paused) {
            if (At(it->Code(it->selected), 0) == '7' && QuoteVerbAhead(it->After())) {
                it->AssignDirectSlot(it->DirectIndex(), "1다고,");
            }
            continue;
        }
        // たらと思う keeps the condition as an unfinished wish (行けたらと思う 갈 수 있으면 하고 생각한다);
        // before a verb of saying it is a suggestion (行ったらと言われた) and stays a quote.
        if ((d == "らと" || d.ends_with("たらと") || d.ends_with("だらと")) && WishVerbNext(it->After())) {
            it->AssignDirectSlot(it->DirectIndex(), std::string(e->dst.starts_with("1다면") ? "1다면" : "2면") + " 하고");
            continue;
        }
        // A predicate other than a verb's plain form (an adjective, ない, a past) quotes before a verb of
        // thinking, and before a verb of saying or a gesture of answering also past the speaker or an
        // adverb (異論はないと頷いた 없다고 끄덕였다); a verb's plain form there may be a step (見ると頷いた) and is left.
        const bool thought = (At(it->Code(it->selected), 0) == '7' || ja.ends_with("ないと") || d.starts_with("た")) &&
                             (ThinkingVerbAhead(it) || AnswerVerbAhead(it->After()) ||
                              (it->After() != nullptr && it->After()->group->surface == kJaComma && QuoteVerbAhead(it->After()->next)));
        // ないと that ends the utterance is a duty or a need (行かないと 가지 않으면, 時間がないと
        // 시간이 없으면), but the adjective ない after the topic は or も there closes a quotation
        // (毒はないと 독은 없다고, 何もないと 아무것도 없다고).
        const bool absent = (it->group->surface == "な" || it->group->surface == "無") && it->prev != nullptr &&
                            it->prev->selected >= 0 &&
                            (it->prev->group->surface.ends_with("は") || it->prev->group->surface.ends_with("も")) &&
                            ItemLemma(f, it, it->selected).ends_with("없다");
        const bool duty = ja.ends_with("ないと") && !absent;
        // A verb of saying or writing a few words on, with no predicate between, quotes too
        // (弟にすると書状に書き残していた 한다고).
        const bool ahead = !end && it->After() != nullptr && it->After()->group->surface != kJaComma && WriteSayAhead(it->After());
        if ((!end && !QuoteVerbFollows(it->After()) && !thought && !ahead) || (end && (duty || SayingConditional(it))) ||
            Has(d, "ます")) {
            continue;
        }
        if (e->dst.starts_with("1다면") || At(it->Code(it->selected), 0) == '7') {
            it->AssignDirectSlot(it->DirectIndex(), "1다고");
        } else if (d.starts_with("た") || d.starts_with("だ")) {
            it->AssignDirectSlot(it->DirectIndex(), "5다고");
        } else {
            it->AssignDirectSlot(it->DirectIndex(), "4다고");
        }
    }
}

namespace {

// Whether an attributive (綺麗な, 赤い, 走る, 走った) and a noun follow it, past punctuation (とても、キレイな裸).
bool ModifierFollows(const Item* it) {
    const Item* m = it->After();
    while (m != nullptr && !m->detail->Yougo() && m->selected >= 0 && At(m->Code(m->selected), 0) == '6') m = m->next;
    if (m == nullptr || m->DirectIndex() < 0) return false;
    const Entry* e = m->DirectEntry(m->DirectIndex());
    if (e == nullptr || (e->dst != "0" && e->dst != "4" && e->dst != "8")) return false;
    const Item* n = m->next;
    return n != nullptr && !n->detail->Yougo() && n->selected >= 0 && At(n->Code(n->selected), 0) == '1';
}

}  // namespace

void TerminalBeforeQuote(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        Item* next = it->After();
        bool pause = false;
        while (next != nullptr && InSet(kCommaItems, next->group->surface)) {
            next = next->next;
            pause = true;
        }
        if (next != nullptr && next->tokenIndex > it->tokenIndex + 1 && !pause) {
            pause = true;
            for (int t = it->tokenIndex + 1; t < next->tokenIndex; t++) {
                const std::string_view left = f.w.Tok(t).text;
                pause = pause && f.w.Span(t) == 0 && !left.empty() && TrimRunes(left, "…‥、").empty();
            }
        }
        // A noun or adverb that starts with と (とても, とうとう) quotes nothing, but the clause
        // before the pause stays a sentence unless the word leads to a modifier and its noun, which
        // the clause modifies too (できあがった、とても綺麗な花 완성된, 무척 예쁜 꽃).
        if (!pause || next == nullptr || (!next->group->surface.starts_with("と") && !next->group->surface.starts_with("なんて")) ||
            next->selected < 0 || next->group->At(next->selected) == nullptr ||
            (std::string_view("PSM").find(next->group->At(next->selected)->cls) == std::string_view::npos &&
             ModifierFollows(next)) ||
            it->DirectIndex() < 0 || OwnedGroup(it->DirectGroup()) || !Has(it->EntryText(it->selected), "@")) {
            continue;
        }
        if (next->group->surface == "と" && next->selected >= 0 && ItemLemma(f, next, next->selected) == "(와)과") {
            TakeTarget(next, At(next->Code(next->selected), 0), "(이)라고");
        }
        const char cls = At(it->Code(it->selected), 0);
        const std::string_view text = it->DirectText(it->DirectIndex());
        const std::string ja = it->group->surface + std::string(it->DirectSurface());
        for (const TerminalForm& form : kTerminalForms) {
            if (form.cls != cls || form.attributive != text) continue;
            bool ends = false;
            for (int i = 0; i < form.lastCount; i++) ends = ends || LastChar(ja) == form.last[i];
            if (!ends) continue;
            for (int slot = 0; slot < it->DirectCount(); slot++) {
                if (it->detail->enabled[slot] && it->DirectText(slot) == form.terminal) {
                    it->SetDirectIndex(slot);
                    break;
                }
            }
        }
    }
}

namespace {

// Whether s ends in a concessive volitional: -(よ)うと or -(よ)うが (言われようと, 何をしようが,
// 誰だろうと). No verb has a volitional in ほう, which is the noun (どっちのほうが).
bool ConcessiveVolitional(std::string_view s) {
    for (const std::string_view p : {std::string_view("と"), std::string_view("が")}) {
        if (!s.ends_with(p)) continue;
        std::string_view v = s.substr(0, s.size() - p.size());
        if (!v.ends_with("う")) continue;
        v.remove_suffix(std::string_view("う").size());
        if (!v.empty() && RuneIn(DecodeLastRune(v).cp, "おこごそぞとどのぼもよろ")) return true;
    }
    return false;
}

// The text of item it.
std::string_view ItemText(const Item* it) {
    return std::string_view(it->text).substr(static_cast<std::size_t>(it->start), static_cast<std::size_t>(it->length));
}

// Whether a question word stands before it in its clause, with no concessive も, ても, でも,
// (よ)うと or (よ)うが and no embedded か question between.
bool WonderBefore(const Item* it) {
    for (const Item* p = it->prev; p != nullptr; p = p->prev) {
        const std::string_view s = p->group->surface;
        const std::string_view d = p->DirectSurface();
        if (s.empty() || AnyRuneIn(s, "。！？!?「」『』") || s.ends_with("も") || s == "か" || d.ends_with("も") ||
            p->EndingAsks() || ConcessiveVolitional(ItemText(p)) ||
            ((s == "と" || s == "が") && p->prev != nullptr &&
             ConcessiveVolitional(std::string(ItemText(p->prev)) + std::string(s)))) {
            return false;
        }
        if (p->IsQuestionWord()) return true;
    }
    return false;
}

// Whether only closing marks, an ellipsis, a comma or a question mark follow the item, or a
// final な left without a translation before them (どこに行ったんだろうな).
bool WonderEnd(const Worker& w, const Item* it) {
    const Item* n = it->After();
    if (n != nullptr && n->tokenIndex == it->tokenIndex && n->start == it->start + it->length &&
        (n->group->surface == "な" || n->group->surface == "なぁ" || n->group->surface == "なあ") && n->selected >= 0 &&
        n->group->At(n->selected) != nullptr && n->EntryText(n->selected).empty()) {
        it = n;
    }
    std::string_view rest = From(it->text, it->start + it->length);
    if (rest.empty() && it->tokenIndex + 1 < w.TokenCount()) {
        if (w.Span(it->tokenIndex + 1) != 0) return false;
        rest = w.Tok(it->tokenIndex + 1).text;
    }
    return rest.empty() || RuneIn(text::DecodeRune(rest).cp, "？?。．.」』）)…‥、～ー");
}

// The question form of a conjecture (3 것이다 -> 3까, 일 것이다 -> 일까), or "" for other targets.
std::string_view WonderForm(std::string_view dst) {
    constexpr std::pair<std::string_view, std::string_view> kForms[] = {
        {"3 것이다", "3까"},       {"1겠지", "3까"},     {"5을 것이다", "5을까"}, {"1겠지요", "3까요"},
        {"5겠지요", "5을까요"},   {"일 것이다", "일까"}, {"이겠지", "일까"},     {"(이)겠지", "일까"},
        {"(이)겠지요", "일까요"}, {"3 거예요", "3까요"},
    };
    for (const auto& [from, to] : kForms) {
        if (dst == from) return to;
    }
    return {};
}

bool WonderSurface(std::string_view s) { return s.ends_with("だろう") || s.ends_with("だろ") || s.ends_with("でしょう"); }

}  // namespace

void WonderingDarou(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        const bool ending = it->DirectIndex() >= 0 && WonderSurface(it->DirectSurface());
        if ((!ending && !WonderSurface(it->group->surface)) || !WonderEnd(f.w, it) || !WonderBefore(it)) continue;
        if (ending) {
            const Entry* e = it->DirectEntry(it->DirectIndex());
            if (e == nullptr) continue;
            const std::string_view to = WonderForm(e->dst);
            if (!to.empty()) it->AssignDirectSlot(it->DirectIndex(), to);
            continue;
        }
        if (it->group->At(it->selected) == nullptr) continue;
        const std::string_view to = WonderForm(it->EntryText(it->selected));
        if (!to.empty()) it->AssignEntrySurface(it->selected, to);
    }
}

namespace {

// Whether it is a ー the word stage read as the mark -.
bool LongMarkItem(Flusher& f, Item* it) {
    return it != nullptr && it->group->surface == "ー" && it->selected >= 0 && ItemLemma(f, it, it->selected) == "-";
}

}  // namespace

void LongVowelAfterKatakana(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!LongMarkItem(f, it)) continue;
        const std::string_view before = std::string_view(it->text).substr(0, static_cast<std::size_t>(it->start));
        if (before.empty()) continue;
        const char32_t r = DecodeLastRune(before).cp;
        // A ー after a ー draws out the word before that one, which must be a word (マリーーー), not a
        // line of marks (ーーーー, 。ーー).
        std::string_view word = before;
        while (!word.empty() && DecodeLastRune(word).cp == U'ー') word.remove_suffix(std::string_view("ー").size());
        if (word.empty()) continue;
        if (const char32_t w = DecodeLastRune(word).cp; !(w >= U'ぁ' && w <= U'ヺ') && !text::IsKanji(w)) continue;
        const bool katakana = (r >= U'ァ' && r <= U'ヺ') || r == U'ー';
        if (!katakana && !(r >= U'ぁ' && r <= U'ゖ') && !text::IsKanji(r)) continue;
        // The run of ー after the word, each its own word.
        constexpr long kMark = static_cast<long>(std::string_view("ー").size());
        Item* last = it;
        std::size_t n = 1;
        while (LongMarkItem(f, last->next) && last->next->text == last->text && last->next->start == last->start + kMark) {
            last = last->next;
            n++;
        }
        const std::string_view after = From(last->text, last->start + kMark);
        const char32_t next = after.empty() ? U'\0' : text::DecodeRune(after).cp;
        // After a cute sound ending of ending.cute-sound (ニャ 냥) the run is one lengthening: 냥~.
        std::size_t count = n;
        for (const std::string_view member : dict::ClassMembers(HDTRANS_CLASS("ending.cute-sound"))) {
            if (word.ends_with(member)) count = 1;
        }
        if (n >= 2) {
            // Two or more after a word draw it out (アキラーー！ 아키라아아!) at the end of a phrase, also
            // before a shout's っ, which closes the last syllable (ママーーっ 엄마아앗); elsewhere they are
            // one lengthening. The restore stage writes the marks (spec SND-23).
            std::string_view rest = after;
            bool clip = false;
            while (!rest.empty() && RuneIn(text::DecodeRune(rest).cp, "っッ")) {
                rest.remove_prefix(text::DecodeRune(rest).size);
                clip = true;
            }
            const char32_t real = rest.empty() ? U'\0' : text::DecodeRune(rest).cp;
            const bool end = rest.empty() || RuneIn(real, "、。！？!?」』）)…‥ 　~～");
            std::string marks;
            for (std::size_t k = 0; k < (end ? std::min<std::size_t>(count, 5) : 1); k++) text::AppendRune(marks, output::kLengthenMark);
            if (end && clip && count >= 2) text::AppendRune(marks, output::kClipMark);
            // The marks go on the word before, so that no space parts them from it (べよぉーーー).
            Item* owner = it->prev;
            // past the words read as nothing (よぉ: the small vowel)
            for (int k = 0; k < 3 && owner != nullptr && owner->selected >= 0 && owner->group->At(owner->selected) != nullptr &&
                            owner->DirectIndex() < 0 && owner->EntryText(owner->selected).empty();
                 k++) {
                owner = owner->prev;
            }
            const bool onWord = owner != nullptr && !owner->Fixed() && owner->selected >= 0 &&
                                owner->group->At(owner->selected) != nullptr && owner->DirectIndex() < 0 &&
                                !owner->EntryText(owner->selected).empty();
            // A word with an ending takes the marks after the ending (すんなぁーーーー).
            const bool onEnding = !onWord && owner != nullptr && !owner->Fixed() && owner->DirectIndex() >= 0;
            if (onEnding) {
                const int at = owner->DirectIndex();
                std::string ending(owner->DirectText(at));
                ending += marks;
                owner->AssignDirectSlot(at, ending);
                for (Item* m = it; m != last->next; m = m->next) {
                    if (m->group->At(m->selected) != nullptr) m->AssignEntrySurface(m->selected, "");
                }
                it = last;
                continue;
            }
            // With no such word before (kana a later stage writes out: おぉぉぉーーー) the run stays.
            if (!onWord) {
                it = last;
                continue;
            }
            std::string target(owner->EntryText(owner->selected));
            target += marks;
            owner->AssignEntrySurface(owner->selected, target);
            for (Item* m = it; m != last->next; m = m->next) {
                if (m->group->At(m->selected) != nullptr) m->AssignEntrySurface(m->selected, "");
            }
            it = last;
            continue;
        }
        // At the end of its token the ー ends the phrase unless a word follows (アキラー！; not
        // アドベンチャー-BEYOND-).
        const std::string_view following = last->next != nullptr ? std::string_view(last->next->group->surface) : std::string_view();
        const char32_t nextWord = following.empty() ? U'\0' : text::DecodeRune(following).cp;
        const bool tokenEnd = after.empty() && (nextWord == U'\0' || RuneIn(nextWord, "、。！？!?」』）)…"));
        if (katakana && (tokenEnd || (next >= U'ぁ' && next <= U'ヺ') || text::IsKanji(next) || RuneIn(next, "、。！？!?」』）)…"))) {
            if (it->group->At(it->selected) != nullptr) it->AssignEntrySurface(it->selected, "");
        }
    }
}

namespace {

// Whether s speaks politely; a polite word reported with って (一番ですって) does not.
bool PoliteSurface(std::string_view s) {
    if (Has(s, "ですって") || Has(s, "ますって") || Has(s, "でしたって") || Has(s, "でしょうかって")) return false;
    if (s.ends_with("いませ")) return true;
    for (const std::string_view m : dict::ClassMembers(HDTRANS_CLASS("speech.polite-grammar"))) {
        if (Has(s, m)) return true;
    }
    return false;
}

// Whether s ends in です or ます or a finite form of them, with only よ, ね, わ, か after it (ですよね, ましたか; not
// ですけど, まして).
bool PoliteFinite(std::string_view s) {
    const auto cut = [&](std::initializer_list<std::string_view> tails) {
        for (bool again = true; again;) {
            again = false;
            for (const std::string_view t : tails)
                if (s.size() > t.size() && s.ends_with(t)) {
                    s.remove_suffix(t.size());
                    again = true;
                }
        }
    };
    cut({"ー", "～", "〜", "っ", "ぁ", "ぇ", "よ", "ね", "わ"});
    cut({"か"});
    return s.ends_with("です") || s.ends_with("ます") || s.ends_with("でした") || s.ends_with("ました") || s.ends_with("ません");
}

bool PoliteFiniteItem(const Item* q) {
    const std::string_view d = q->DirectSurface();
    return PoliteFinite(d.empty() ? std::string_view(q->group->surface) : d);
}

// Whether the item is a mark that pauses after a clause: 、 or an ellipsis.
bool PauseItem(const Item* q) {
    const std::string_view s = q->group->surface;
    return s == "、" || s.starts_with("…") || s.starts_with("‥");
}

// Whether the item is a mark, no word: punctuation, an ellipsis, a bracket, a stretch.
bool MarkItem(const Item* q) {
    const char32_t c = text::DecodeRune(q->group->surface).cp;
    return RuneIn(c, "、,。.…‥！!？?」』）)♪♡♥☆★～〜~ーｰ―");
}

// Whether the item is the し that lists reasons after a polite end (嬉しかったですし), read as する: it is no predicate.
bool ListingShi(const Item* q) {
    return From(q->text, q->start).starts_with("し") && q->group->surface == "する" && q->prev != nullptr && PoliteFiniteItem(q->prev);
}

// Whether a run of …, ‥ stands between the words p and q, in tokens no word took.
bool EllipsisBetween(const Flusher& f, const Item* p, const Item* q) {
    for (int t = p->tokenIndex + 1; t < q->tokenIndex; t++) {
        const std::string_view s = f.w.Tok(t).text;
        if (s.starts_with("…") || s.starts_with("‥")) return true;
    }
    return false;
}

// The word that ends the clause before q: the last one before the pauses and the final よ, ね there.
const Item* EndBefore(const Item* q) {
    const Item* p = q->prev;
    while (p != nullptr && (PauseItem(p) || p->group->surface == "ね" || p->group->surface == "よ" || p->group->surface == "よね")) p = p->prev;
    return p;
}

// Whether the last predicate after it in its sentence is polite, looking past the quotes that
// open after it and stopping at the end of the quote it stands in (私が許してくださいと頼む
// ことはない is not) and at a pause after a finite polite end (わたしも嬉しいです……と、そうだ). Where nothing
// but particles and marks follows it, also after a noun it owns (私の声が), the polite end right before it counts
// (変ですね、私 / 楽しかったです、わたしも; not 違います、私は学生だ, a plain sentence of its own; spec REG-64).
bool PoliteAfter(const Flusher& f, const Item* it) {
    int depth = 0;
    const Item* last = nullptr;
    bool alone = true;  // nothing but particles and marks after it and the nouns it owns
    bool owns = false;  // the word before q is の after it, or a noun after that の
    for (const Item* q = it->After(); q != nullptr; q = q->next) {
        const std::string_view s = q->group->surface;
        // The text of q up to the next word, which holds the brackets no word took.
        const size_t from = std::min(static_cast<size_t>(q->start), q->text.size());
        const size_t to = q->next != nullptr && q->next->tokenIndex == q->tokenIndex
                              ? std::max(from, std::min(static_cast<size_t>(q->next->start), q->text.size()))
                              : q->text.size();
        const std::string_view span = q->text.substr(from, to - from);
        for (size_t i = 0; i < span.size();) {
            const text::Rune r = text::DecodeRune(span.substr(i));
            if (r.cp == U'「' || r.cp == U'『') depth++;
            if (r.cp == U'」' || r.cp == U'』') depth--;
            i += r.size == 0 ? 1 : r.size;
        }
        if (depth < 0) break;
        // a particle, not the copula of a clause of its own (私なのに, 私の負けだ)
        const char32_t code = q->selected < 0 ? 0 : At(q->Code(q->selected), 0);
        if (code == '1' && owns) {
        } else if (!MarkItem(q) && (code != '2' || dict::InClass(HDTRANS_CLASS("copula.plain-clause"), s))) {
            alone = false;
        } else {
            owns = s == "の";
        }
        if (depth == 0 && last != nullptr && (PauseItem(q) || EllipsisBetween(f, q->prev, q)) && EndBefore(q) == last && PoliteFiniteItem(last))
            return true;
        if (depth == 0 && !ListingShi(q) && (q->detail->Yougo() || PoliteSurface(s) || !q->DirectSurface().empty())) last = q;
    }
    if (last == nullptr) {
        if (!alone || it->prev == nullptr || (!PauseItem(it->prev) && !EllipsisBetween(f, it->prev, it))) return false;
        const Item* p = EndBefore(it);
        return p != nullptr && PoliteFiniteItem(p);
    }
    return last != nullptr && (PoliteSurface(last->group->surface) || PoliteSurface(last->DirectSurface()));
}

}  // namespace

namespace {

bool OnReading(const Item* it) {
    return it != nullptr && it->selected >= 0 && Has(it->GAttr(it->selected), "On");
}

// A counter that follows a number across spaces only (2026 年 2026 년, ３　歳): the number
// it counts stands before it, so it does not start a word.
bool CounterAfterSpacedNumber(const Flusher& f, const Item* it) {
    const Item* p = it->prev;
    if (p == nullptr || it->start != 0 || !Has(it->GAttr(it->selected), "Ct") || p->tokenIndex >= it->tokenIndex) {
        return false;
    }
    const std::string_view ps = p->group->surface;
    if (ps.empty() || !text::IsDigit(DecodeLastRune(ps).cp)) return false;
    if (p->start + p->length != static_cast<int>(p->text.size())) return false;
    for (int t = p->tokenIndex + 1; t < it->tokenIndex; t++) {
        const int type = f.w.Tok(t).type;
        if (type != tokenizer::kTypeAsciiSpace && type != tokenizer::kTypeWideSpace) return false;
    }
    return p->tokenIndex + 1 < it->tokenIndex;
}

// s with the initial sound rule on its first syllable: ㄹ before ㅑ ㅕ ㅖ ㅛ ㅠ ㅣ and ㄴ before
// those vowels become ㅇ, another ㄹ becomes ㄴ (륭 융, 녀 여, 로 노).
std::string InitialSound(std::string_view s) {
    const text::Rune r = text::DecodeRune(s);
    if (r.cp < 0xAC00 || r.cp > 0xD7A3) return std::string(s);
    const char32_t index = r.cp - 0xAC00;
    char32_t lead = index / (21 * 28);
    const char32_t vowel = index / 28 % 21, tail = index % 28;
    const bool palatal = vowel == 2 || vowel == 6 || vowel == 7 || vowel == 12 || vowel == 17 || vowel == 20;
    if (lead == 5) lead = palatal ? 11 : 2;
    else if (lead == 2 && palatal) lead = 11;
    else return std::string(s);
    std::string out;
    text::AppendRune(out, 0xAC00 + (lead * 21 + vowel) * 28 + tail);
    out.append(s.substr(r.size));
    return out;
}

// For a one-kanji item whose reading is 렬 or 률 (列, 烈, 裂, 劣, 率, 律) and that is read as
// that syllable in either spelling, the pair {열, 렬} or {율, 률}; none for another item.
std::optional<std::pair<std::string_view, std::string_view>> LiquidReading(const Item* it) {
    if (it->selected < 0) return std::nullopt;
    const std::string_view s = it->group->surface;
    const text::Rune r = text::DecodeRune(s);
    if (r.size != s.size()) return std::nullopt;
    const auto reading = dict::Written(r.cp);
    if (!reading) return std::nullopt;
    std::pair<std::string_view, std::string_view> pair;
    if (*reading == U'렬') pair = {"열", "렬"};
    else if (*reading == U'률') pair = {"율", "률"};
    else return std::nullopt;
    const std::string_view target = it->EntryText(it->selected);
    if (target != pair.first && target != pair.second) return std::nullopt;
    return pair;
}

// Whether the surface s ends in a kanji other than a numeral or in katakana: a word a Sino-Korean
// reading joins as the next part of a compound (進行率, ドロップ率; not 二列, 律 after kana).
bool SinoOrLoanEnd(std::string_view s) {
    if (s.empty() || NumberSurface(s)) return false;
    const char32_t r = DecodeLastRune(s).cp;
    if (r == U'ー' || (r >= U'ァ' && r <= U'ヺ') || (r >= 0xFF66 && r <= 0xFF9F)) return true;
    return text::IsKanji(r) && std::u32string_view(U"一二三四五六七八九十百千万億〇両").find(r) == std::u32string_view::npos;
}

// The Hangul syllable that ends the Korean of the word p, 0 when it ends in something else.
char32_t LastSyllable(Flusher& f, const Item* p) {
    if (p->selected < 0) return 0;
    const std::string lemma = ItemLemma(f, p, p->selected);
    if (lemma.empty()) return 0;
    const char32_t last = DecodeLastRune(lemma).cp;
    return text::Final(last) >= 0 ? last : 0;
}

}  // namespace

// The Sino-Korean reading that starts a word follows the initial sound rule (隆書 륭서 →
// 융서, 林道 림도 → 임도); one that follows another Sino-Korean reading, a letter, a digit or a
// mask stays (興隆 흥륭, ○年 ○년). A reading 렬 or 률 joined to the end of a word is written 열,
// 율 after a vowel or ㄴ and 렬, 률 after another final (陳列 진열, 進行率 진행률, ドロップ率 드롭률).
void InitialSoundRule(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (const auto liquid = LiquidReading(it)) {
            const Item* p = it->prev;
            // A count (二列 이 열) is not a word the reading joins.
            const bool joined = p != nullptr && p->selected >= 0 && At(p->Code(p->selected), 0) == '1' &&
                                SinoOrLoanEnd(p->group->surface) &&
                                ((p->tokenIndex == it->tokenIndex && p->start + p->length == it->start) ||
                                 (p->tokenIndex + 1 == it->tokenIndex && it->start == 0 &&
                                  p->start + p->length == static_cast<int>(p->text.size())));
            if (joined) {
                if (const char32_t last = LastSyllable(f, p); last != 0) {
                    const int final = text::Final(last);
                    const std::string_view target =
                        final == text::kFinalNone || final == text::kFinalNieun ? liquid->first : liquid->second;
                    if (target != it->EntryText(it->selected)) {
                        it->AssignEntrySurface(it->selected, target, {Provenance::Rewrite});
                        it->choice = {Provenance::Rewrite};
                    }
                }
                continue;
            }
        }
        if (!OnReading(it)) continue;
        // A word starts after punctuation, a particle or the start of its token, but not
        // after the ・ of a word spelled out (謹・賀・新・年).
        if (it->start > 0 && std::string_view(it->text).substr(0, static_cast<size_t>(it->start)).ends_with("・")) continue;
        const Item* p = it->prev;
        if (p != nullptr && p->tokenIndex == it->tokenIndex && p->start + p->length == it->start) {
            const std::string_view ps = p->group->surface;
            const char32_t last = ps.empty() ? 0 : DecodeLastRune(ps).cp;
            const bool particle = p->selected >= 0 && At(p->Code(p->selected), 0) == '2';
            // A mask stands for a letter or a digit (○年 ○년).
            const bool mask = std::u32string_view(U"○●◯◎×✕＊*■□△▲◇◆").find(last) != std::u32string_view::npos;
            // 〇 is a numeral too, though no letter or decimal digit (二〇二〇年 2020년).
            if (!particle && (text::IsLetter(last) || text::IsDigit(last) || mask || last == U'〇')) continue;
        }
        if (CounterAfterSpacedNumber(f, it)) continue;
        const std::string target(it->EntryText(it->selected));
        if (const std::string ruled = InitialSound(target); ruled != target) {
            TakeTarget(it, At(it->Code(it->selected), 0), ruled);
        }
    }
}

namespace {

// Whether the sentence part before the number names an angle or a temperature.
bool AngleBefore(std::string_view before) {
    for (const std::string_view end : {"。", "！", "？", "!", "?", "\n"}) {
        if (const std::size_t at = before.rfind(end); at != std::string_view::npos) before.remove_prefix(at + end.size());
    }
    return std::ranges::any_of(dict::ClassMembers(HDTRANS_CLASS("noun.do-angle")),
                               [&](std::string_view w) { return before.find(w) != std::string_view::npos; });
}

bool AngleAfter(std::string_view after) {
    after.remove_prefix(dict::StartsWithMember(HDTRANS_CLASS("particle.do-angle"), after));
    return dict::StartsWithMember(HDTRANS_CLASS("word.do-angle"), after) > 0;
}

// The text after 度 past the words of particle.do-about.
std::string_view PastAbout(std::string_view t) {
    for (std::size_t n = 0; (n = dict::StartsWithMember(HDTRANS_CLASS("particle.do-about"), t)) > 0;) t.remove_prefix(n);
    return t;
}

// Whether the text after 度 names a step or a level of it (２度高い, ９度止まり), not the stops a verb counts (３度止まりました).
bool StepAfter(std::string_view after) {
    return dict::StartsWithMember(HDTRANS_CLASS("word.do-step"), after) > 0 && dict::StartsWithMember(HDTRANS_CLASS("word.do-stop"), after) == 0;
}

// Whether the text after 度 lets it state a level beside another one (北は７度、南は, ２度下がり８度、; not ３８度の熱).
bool StatesLevel(std::string_view after) {
    after = PastAbout(after);
    return after.empty() || StepAfter(after) ||
           (!after.starts_with("の") && dict::StartsWithMember(HDTRANS_CLASS("word.do-value"), after) > 0);
}

// Whether a place and the next number follow 度 as before the number itself (山形で６度札幌で４度, 北の町６度南の町４度).
bool NextPlace(std::string_view before, std::string_view after) {
    std::size_t to = 0;
    bool noun = false;
    while (to < after.size()) {
        const text::Rune r = text::DecodeRune(after.substr(to));
        if (text::IsDigit(r.cp)) break;
        const bool hiragana = r.cp >= U'ぁ' && r.cp <= U'ゖ';
        if (!text::IsLetter(r.cp) || (hiragana && (to == 0 || !RuneIn(r.cp, "ではのがも")))) return false;
        noun = noun || !hiragana;
        to += r.size;
    }
    return noun && to < after.size() && !before.empty() && after.substr(0, to).ends_with(before.substr(before.size() - DecodeLastRune(before).size));
}

// A count of times is as likely as a degree after 0 to 9 (7度の優勝, 7度の予想), so one reads as the degree only
// beside what times never have: zero, a sign, a range, a step or a level, a word of temperature in the sentence.
bool SingleDegree(std::string_view number, std::string_view before, std::string_view after) {
    if (dict::StartsWithMember(HDTRANS_CLASS("word.do-ordinal"), after) > 0 ||
        dict::EndsWithMember(HDTRANS_CLASS("word.do-count"), before) > 0) {
        return false;
    }
    if (number == "0" || dict::EndsWithMember(HDTRANS_CLASS("word.do-sign"), before) > 0) return true;
    if (StepAfter(PastAbout(after))) return true;
    // 5度から10度, 2度〜6度: from here on or up to here, the range a value (週に2度から3度 and 2度から3度は会った are times)
    const auto value = [&](std::string_view t) {
        t = PastAbout(t);
        return t.empty() || StepAfter(t) || dict::StartsWithMember(HDTRANS_CLASS("word.do-value"), t) > 0;
    };
    const auto digit = [](std::string_view t) { return !t.empty() && text::IsDigit(text::DecodeRune(t).cp); };
    if (const std::size_t n = dict::StartsWithMember(HDTRANS_CLASS("particle.do-range"), after); n > 0 && digit(after.substr(n))) {
        std::string_view to = after.substr(n);
        while (digit(to)) to.remove_prefix(text::DecodeRune(to).size);
        if (to.starts_with("度")) return value(to.substr(std::string_view("度").size()));
    }
    if (const std::size_t n = dict::EndsWithMember(HDTRANS_CLASS("particle.do-range"), before);
        n > 0 && before.substr(0, before.size() - n).ends_with("度")) {
        std::string_view from = before.substr(0, before.size() - n - std::string_view("度").size());
        const std::size_t length = from.size();
        while (!from.empty() && text::IsDigit(DecodeLastRune(from).cp)) from.remove_suffix(DecodeLastRune(from).size);
        if (from.size() < length) return value(after) && dict::EndsWithMember(HDTRANS_CLASS("word.do-count"), from) == 0;
    }
    for (const std::string_view end : {"。", "！", "？", "!", "?", "\n"}) {
        if (const std::size_t at = before.rfind(end); at != std::string_view::npos) before.remove_prefix(at + end.size());
    }
    const bool warm = std::ranges::any_of(dict::ClassMembers(HDTRANS_CLASS("noun.do-warmth")),
                                          [&](std::string_view w) { return before.find(w) != std::string_view::npos; });
    return warm && (after.empty() || dict::StartsWithMember(HDTRANS_CLASS("word.do-value"), after) > 0);
}

}  // namespace

void DegreeAfterNumber(Flusher& f) {
    Item* first = f.w.chain.head;
    while (first != nullptr && first->group->surface != "度") first = first->next;
    if (first == nullptr) return;
    // The 度 of the line that state a level, by sentence: where one is a degree the others are too.
    struct Level {
        Item* item;
        std::size_t sentence;
        bool degree;
        bool opens;    // the first of its clause
        bool comma;    // the next number right after a 、
        bool reached;  // a temperature reached or passed (４０度を記録した)
        int value;
    };
    std::vector<Level> levels;
    std::size_t sentence = 0;
    for (Item* it = first; it != nullptr; it = it->next) {
        const std::string_view surface = it->group->surface;
        if (surface != "度") {
            if (surface.find_first_of("!?\n") != std::string_view::npos || surface.find("。") != std::string_view::npos ||
                surface.find("！") != std::string_view::npos || surface.find("？") != std::string_view::npos) {
                sentence++;
            }
            continue;
        }
        const Item* p = it->prev;
        if (it->selected < 0 || p == nullptr || p->selected < 0 || ItemLemma(f, it, it->selected) != "번" || p->tokenIndex != it->tokenIndex) {
            continue;
        }
        const std::string_view number = p->EntryText(p->selected);
        const bool digits = !number.empty() && std::all_of(number.begin(), number.end(), [](char c) {
            return (c >= '0' && c <= '9') || c == '.' || c == ',';
        });
        if (!digits || !IsDigit(number[0])) continue;
        const std::string_view after = From(it->text, it->start + it->length);
        // Arabic digits (180度, ４５度) read as the degree; a kanji numeral only before a word
        // of angle or temperature or after a noun of one in the sentence, and the bare 十 never
        // (十度 열 번).
        const std::string_view source = p->group->surface;
        const bool arabic = text::IsDigit(text::DecodeRune(source).cp);
        const bool single = number.find('.') == std::string_view::npos && (number.size() < 2 || number[0] == '0');
        if (single && number.size() != 1) continue;
        // ASCII digits start a token of their own: the words before and after are read over it, 240 bytes each way.
        constexpr std::size_t kNear = 240;
        std::string before;
        for (const Item* b = p->prev; b != nullptr && before.size() < kNear; b = b->prev) before.insert(0, b->group->surface);
        std::string rest(after.substr(0, kNear));
        if (rest.size() < kNear) rest += it->detail->nextText.substr(0, kNear);
        bool degree = false;
        if (single) {
            degree = SingleDegree(number, before, rest);
        } else {
            degree = dict::StartsWithMember(HDTRANS_CLASS("word.do-times"), after) == 0 &&
                     (arabic || (source != "十" && (AngleAfter(after) || AngleBefore(p->text.substr(0, static_cast<std::size_t>(std::max(p->start, 0)))))));
        }
        if (degree) SelectLemma(f, it, "도");
        if (!arabic || (!StatesLevel(rest) && !NextPlace(before, rest)) || dict::StartsWithMember(HDTRANS_CLASS("word.do-ordinal"), rest) > 0) continue;
        // What opens its clause counts the times of what follows (２度、３８度の熱を出した), but not after another 度, nor before the
        // next number up (８度、９度、１０度); so does one with a comma before a temperature reached (過去に３度、４０度を記録した).
        const std::string_view ahead = before;
        const bool follows = ahead.ends_with("度、") || ahead.ends_with("度・") || (!ahead.empty() && text::IsLetter(DecodeLastRune(ahead).cp));
        if (!degree && dict::EndsWithMember(HDTRANS_CLASS("word.do-count"), ahead) > 0) continue;
        const bool comma = rest.starts_with("、") && text::IsDigit(text::DecodeRune(std::string_view(rest).substr(std::string_view("、").size())).cp);
        int value = 0;  // stays 0 past the range of int
        std::from_chars(number.data(), number.data() + number.size(), value);
        levels.push_back({it, sentence, degree, !degree && !follows, comma,
                          dict::StartsWithMember(HDTRANS_CLASS("word.do-reached"), PastAbout(rest)) > 0, value});
    }
    std::vector<bool> known(sentence + 1);
    for (const Level& level : levels) {
        if (level.degree) known[level.sentence] = true;
    }
    for (std::size_t i = levels.size(); i-- > 0;) {
        Level& level = levels[i];
        if (level.degree) continue;
        const Level* next = i + 1 < levels.size() && levels[i + 1].degree && levels[i + 1].sentence == level.sentence ? &levels[i + 1] : nullptr;
        const int step = next != nullptr ? next->value - level.value : 0;
        const bool counts = level.opens || (level.comma && next != nullptr && next->reached && step != 1 && step != -1);
        if (counts ? step != 1 : !known[level.sentence]) continue;
        level.degree = true;
        SelectLemma(f, level.item, "도");
    }
}

void PluralPronoun(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        Item* n = it->After();
        if (n == nullptr || it->selected < 0 || n->selected < 0 || it->detail->Yougo() ||
            !dict::InClass(HDTRANS_CLASS("suffix.plural-pronoun"), n->group->surface) || n->tokenIndex != it->tokenIndex ||
            it->start + it->length != n->start) {
            continue;
        }
        const char cls = At(it->Code(it->selected), 0);
        const std::string suffix = ItemLemma(f, n, n->selected);
        const std::string lemma = ItemLemma(f, it, it->selected);
        // 네놈 (貴様, きさま) has the plural 네놈들 whatever the suffix was read as: the ら of a cry
        // spelled in katakana may be read as a sound (キサマラッ 네놈들, spec LEX-5654).
        if (cls != '1' || ((suffix != "들" && suffix != "등") && lemma != "네놈")) continue;
        std::string_view target;
        // A word already plural, in a plural suffix of its own and 들, takes nothing for the suffix (あいつら共 저
        // 녀석들, 彼ら達 그들; 息子さんたち 아들들 is no such word).
        const std::string_view surface = it->group->surface;
        const std::size_t own = dict::EndsWithMember(HDTRANS_CLASS("suffix.plural-pronoun"), surface);
        if (lemma == "네놈") target = "네놈들";
        else if (suffix == "들" && lemma.ends_with("들") && own > 0 && own < surface.size()) target = lemma;
        else if (lemma == "나") target = "우리";
        else if (lemma == "저") target = "저희";
        else if (lemma == "너") target = "너희";
        else if (lemma == "우리" || lemma == "저희" || lemma == "너희") target = lemma;
        else continue;
        // The pronoun carries the space the suffix had before a word (우리 전원); the
        // empty suffix adds none.
        // Items written as nothing between them (ボクたちの仲間 우리 동료) are passed over.
        std::string written(target);
        const Item* last = n;
        const Item* m = n->next;
        bool adjacent = false;
        while (m != nullptr && m->selected >= 0) {
            const int end = last->start + last->length;
            adjacent = (m->tokenIndex == last->tokenIndex && m->start == end) ||
                       (m->tokenIndex == last->tokenIndex + 1 && end == static_cast<int>(last->text.size()) && m->start == 0);
            if (!adjacent || !TrimSpace(m->EntryText(m->selected)).empty()) break;
            last = m;
            m = m->next;
        }
        // Not before a word that starts with a particle (じゃない (이)가 아니다: 너희가).
        if (adjacent && m != nullptr && m->selected >= 0 && At(m->Code(m->selected), 0) != '2' &&
            At(m->Code(m->selected), 0) != '6' && !TrimSpace(m->EntryText(m->selected)).starts_with("(")) {
            const char32_t r = text::DecodeRune(m->group->surface).cp;
            if (text::IsLetter(r) || text::IsDigit(r)) written += ' ';
        }
        TakeTarget(it, cls, written);
        TakeTarget(n, At(n->Code(n->selected), 0), "");
    }
}

namespace {

// Whether a casual first person keeps 나 in a polite sentence (spec REG-64): the sentence ends in the wish ますように
// (ボクだけど元気になれますように), or an earlier plain statement of the same quote says it (ボクは怖れない。それがボクの
// 正義です).
bool CasualPersonStays(const Flusher& f, const Item* it) {
    if (!dict::InClass(HDTRANS_CLASS("pronoun.casual-first-person"), it->group->surface)) return false;
    const Item* last = it;
    for (const Item* q = it->After(); q != nullptr; q = q->next)
        if (!MarkItem(q)) last = q;
    if (last->DirectSurface().ends_with("ますように")) return true;
    if (f.w.QuoteDepth(it->tokenIndex) == 0) return false;
    bool statement = false, start = false;
    for (int t = it->tokenIndex - 1; t >= 0 && !start; t--) {
        std::string_view s = f.w.Typed(t);
        for (const std::string_view mark : {"「", "『", "」", "』"}) {
            const std::size_t at = s.rfind(mark);
            if (at == std::string_view::npos) continue;
            s.remove_prefix(at + mark.size());
            start = true;
        }
        if (Has(s, "。")) statement = true;
        if (!statement) continue;
        if (PoliteSurface(s)) return false;
        if (Has(s, it->group->surface)) return true;
    }
    return false;
}

}  // namespace

// The first person of a polite sentence in its humble form: 나 저, 내 제, 우리 저희
// (私はそう思います 저는 그렇게 생각합니다).
void HumbleFirstPerson(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (it->selected < 0 || it->detail->Yougo() ||
            !dict::InClass(HDTRANS_CLASS("pronoun.humble-first-person"), it->group->surface)) {
            continue;
        }
        const std::string lemma = ItemLemma(f, it, it->selected);
        std::string target;
        if (lemma == "나") target = "저";
        else if (lemma == "내") target = "제";
        else if (lemma == "내 ") target = "제 ";
        else if (lemma == "우리") target = "저희";
        else if (lemma == "우리들") target = "저희들";
        else if (lemma == "내가") target = "제가";
        else if (lemma == "나 자신") target = "저 자신";
        else if (lemma.starts_with("나의 ")) target = "제 " + lemma.substr(std::string_view("나의 ").size());
        else continue;
        // a word whose 우리 is a group or a home (うちの学園 우리 학원) is humbled only where it reads the speaker
        if (target.starts_with("저희") && dict::InClass(HDTRANS_CLASS("pronoun.humble-singular"), it->group->surface)) continue;
        if (!PoliteAfter(f, it) || CasualPersonStays(f, it)) continue;
        if (target == "저" && it->After() != nullptr && it->After()->selected >= 0 &&
            ItemLemma(f, it->After(), it->After()->selected).starts_with("(이)가")) {
            target = "제";
        }
        // before another particle than が and の it is 저 (わたしに 저에게, わたしと 저와)
        if (const Item* n = it->After(); target == "제" && n != nullptr && n->selected >= 0 && At(n->Code(n->selected), 0) == '2' &&
                                         n->tokenIndex == it->tokenIndex) {
            const std::string particle = ItemLemma(f, n, n->selected);
            if (particle.starts_with("에게") || particle.starts_with("한테") || particle.starts_with("(와)과") ||
                particle.starts_with("(을)를") || particle.starts_with("(은)는") || particle == "도") {
                target = "저";
            }
        }
        TakeTarget(it, At(it->Code(it->selected), 0), target);
    }
}

namespace {

// The Korean of a のか word: its ending, or the word itself when it has none (なのか).
std::string_view NokaText(const Item* it) {
    if (const Entry* d = it->DirectEntry(it->DirectIndex())) return d->dst;
    if (const Entry* e = it->group->At(it->selected); e != nullptr && !it->detail->Yougo()) return e->dst;
    return {};
}

bool Noka(const Item* it) {
    const std::string_view s = it->DirectGroup() != nullptr ? it->DirectSurface() : std::string_view(it->group->surface);
    return s.ends_with("のか") && !NokaText(it).empty();
}

bool PunctuationItem(const Item* it) {
    const std::string_view s = it->group->surface;
    return s == "、" || s == "," || s == "。" || s == "." || s == "…" || s == "‥" || s == "？" || s == "?" ||
           s == "！" || s == "!" || s == "」" || s == "』";
}

// The question in 지 of t (것일까 것인지, 건가 건지, 인가 인지, 는가 는지); "" when t has
// none of them at its end. t in 지 is itself.
std::string NokaInJi(std::string_view t) {
    if (t.ends_with("지")) return std::string(t);
    constexpr std::pair<std::string_view, std::string_view> kForms[] = {
        {"것일까", "것인지"}, {"건가", "건지"}, {"인가", "인지"}, {"는가", "는지"}};
    for (const auto& [from, to] : kForms) {
        if (t.ends_with(from)) return std::string(t.substr(0, t.size() - from.size())) + std::string(to);
    }
    return {};
}

void WriteNoka(Item* it, std::string_view s) {
    if (it->DirectEntry(it->DirectIndex()) != nullptr) {
        it->AssignDirectSlot(it->DirectIndex(), s);
    } else {
        it->AssignEntrySurface(it->selected, s);
    }
}

}  // namespace

void ParallelNoka(Flusher& f) {
    std::vector<Item*> run;
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (!Noka(it) || (it->After() != nullptr && !PunctuationItem(it->After()))) continue;
        run.push_back(it);
    }
    if (run.size() < 2) return;
    // Every clause but the last is followed by a comma.
    for (std::size_t k = 0; k + 1 < run.size(); k++) {
        const Item* n = run[k]->After();
        if (n == nullptr || (n->group->surface != "、" && n->group->surface != ",")) return;
    }
    std::vector<std::string> forms;
    for (const Item* it : run) {
        forms.push_back(NokaInJi(NokaText(it)));
        if (forms.back().empty()) return;
    }
    for (std::size_t k = 0; k < run.size(); k++) {
        if (forms[k] != NokaText(run[k])) WriteNoka(run[k], forms[k]);
    }
}

namespace {

// The token range [open, close] of the quote around token j: open is the token with 「 or 『
// before it and close the token with 」 or 』 after it; -1 for a side the chunk lacks.
// False when j is not inside a quote.
bool QuoteAround(const Worker& w, int j, int& open, int& close) {
    open = close = -1;
    for (int k = j; k >= 0; k--) {
        const std::string_view t = w.Tok(k).text;
        if (k != j && (Has(t, "」") || Has(t, "』"))) break;
        if (Has(t, "「") || Has(t, "『")) {
            open = k;
            break;
        }
    }
    for (int k = j; k < w.TokenCount(); k++) {
        const std::string_view t = w.Tok(k).text;
        if (k != j && (Has(t, "「") || Has(t, "『"))) break;
        if (Has(t, "」") || Has(t, "』")) {
            close = k;
            break;
        }
    }
    return open >= 0 || close >= 0;
}

// Whether the quote text has a mark of old or haughty speech (ておる, のじゃ, せよ, であろう,
// 余が, 儂, わしが, くれてやる, a final じゃ or ぬ).
bool OldSpeech(std::string_view q) {
    for (const std::string_view m : {"ておる", "ており", "ておっ", "でおる", "のじゃ", "であろう", "である", "儂",
                                     "わしが", "わしは", "わしの", "わしに", "わしを", "わしも", "くれてやる",
                                     "くれてやろう", "余が", "余は", "余の", "余に", "余を", "余も"}) {
        if (Has(q, m)) return true;
    }
    // 突撃せよ, not 出せよ.
    for (std::size_t at = q.find("せよ"); at != std::string_view::npos; at = q.find("せよ", at + 1)) {
        const std::string_view head = q.substr(0, at);
        const text::Rune last = DecodeLastRune(head);
        if (last.size > 0 && text::IsKanji(last.cp) && text::IsKanji(DecodeLastRune(head.substr(0, head.size() - last.size)).cp)) {
            return true;
        }
    }
    for (const std::string_view m : {"じゃ", "ぬ"}) {
        for (std::size_t at = q.find(m); at != std::string_view::npos; at = q.find(m, at + m.size())) {
            const std::string_view rest = q.substr(at + m.size());
            const std::string_view head = q.substr(0, at);
            if (m == "じゃ" && (head.ends_with("それ") || head.ends_with("これ") || rest.starts_with("あ") ||
                                rest.starts_with("な") || rest.starts_with("ん") || rest.starts_with("ね"))) {
                continue;
            }
            if (rest.empty() || RuneIn(text::DecodeRune(rest).cp, "。！？!?、…‥」』ぞよ")) return true;
        }
    }
    return false;
}

// Whether the sentence before it names a doer other than the speaker, a kin term or a person noun
// (noun.role or noun.other-giver, not pronoun.speaker) in が, は or も (彼が, 母は), or a habit
// (adverb.habit: 毎日): its giving then tells what someone does, no promise. A time word or a name
// before the particle does not (今日も, 長鯨が: a speaker often names herself).
bool OtherGiver(const Item* it) {
    for (const Item* x = it->prev; x != nullptr; x = x->prev) {
        const std::string_view s = x->group->surface;
        if (s == "。" || s == "！" || s == "？" || s == "!" || s == "?" || s == "「" || s == "『") break;
        if (dict::InClass(HDTRANS_CLASS("adverb.habit"), s)) return true;
        if ((s == "が" || s == "は" || s == "も") && x->prev != nullptr) {
            const std::string_view doer = x->prev->group->surface;
            if (!dict::InClass(HDTRANS_CLASS("pronoun.speaker"), doer) &&
                (dict::InClass(HDTRANS_CLASS("noun.role"), doer) || dict::InClass(HDTRANS_CLASS("noun.other-giver"), doer))) {
                return true;
            }
        }
    }
    return false;
}

// Whether the sentence before it names a doer other than the speaker in が, は or も (彼が, 田中は):
// the plain verb あげる then tells what that doer gives.
bool NamedDoer(const Item* it) {
    for (const Item* x = it->prev; x != nullptr; x = x->prev) {
        const std::string_view s = x->group->surface;
        if (s == "。" || s == "！" || s == "？" || s == "!" || s == "?" || s == "「" || s == "『") break;
        if ((s == "が" || s == "は" || s == "も") && x->prev != nullptr && !dict::InClass(HDTRANS_CLASS("pronoun.speaker"), x->prev->group->surface)) {
            return true;
        }
    }
    return false;
}

}  // namespace

void OfferPromise(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        Entry* e = it->group->At(it->selected);
        const Entry* d = it->DirectEntry(it->DirectIndex());
        const std::string_view surface = it->group->surface;
        const bool humble = surface.ends_with("さしあげ") || surface.ends_with("差し上げ");
        std::string_view after = From(it->text, it->start + it->length);
        if (after.empty() && it->tokenIndex + 1 < f.w.TokenCount()) after = f.w.Tok(it->tokenIndex + 1).text;
        // The sentence ends after the word. After あげる it may also end in an ellipsis or a clipping
        // っ (見せてあげる……, 見せてあげるっ！), and so may やろう; a shouted やる there stays a
        // declaration.
        const bool gives = surface.ends_with("あげ") || surface.ends_with("上げ");
        std::string_view rest = after;
        for (int next = it->tokenIndex + 1; gives;) {
            while (!rest.empty() && RuneIn(text::DecodeRune(rest).cp, "っッ♪")) rest.remove_prefix(text::DecodeRune(rest).size);
            if (!rest.empty() || next >= f.w.TokenCount()) break;
            rest = f.w.Tok(next++).text;
        }
        const bool ends = gives || it->DirectSurface() == "ろう"
                              ? rest.empty() || RuneIn(text::DecodeRune(rest).cp, "！？!?。．.」』）)…‥")
                              : QuoteEnd(f.w, it);
        const bool asks = after.starts_with("？") || after.starts_with("?") || rest.starts_with("？") || rest.starts_with("?");
        // やる said with its や dropped after a て form before a soft particle (やったるわ, 殴ったるさ) puts
        // 주다 into the ending: speech, so the speaker's promise.
        const std::string_view own = it->DirectSurface();
        if (d != nullptr && ends && !asks && own.size() == 3 && Has("わさよね", own) && it->detail != nullptr &&
            it->detail->patternKind == 8 && it->detail->kind == 0 && std::string_view(d->dst).starts_with("6 ")) {
            it->AssignDirectSlot(it->DirectIndex(), "6 줄게");
            continue;
        }
        if (e == nullptr || d == nullptr || !(e->dst.ends_with("&CJ@") || (humble && e->dst.ends_with("드&AA@"))) ||
            (!surface.ends_with("や") && !gives) || !ends) {
            continue;
        }
        const std::string_view ending = it->DirectSurface();
        // Only a present or volitional ending turns: not 教えてやったよ, 教えてさしあげられます.
        if (it->DetailRecord() != 0 || d->dst.empty() || !AnyOf("46017", d->dst[0])) continue;
        if (asks) continue;
        // The volitional of やる after a て form (褒めてやろう) is the speaker's haughty grant: 주마,
        // in narration as in speech.
        if (surface.ends_with("や") && ending == "ろう") {
            it->AssignDirectSlot(it->DirectIndex(), "1마");
            continue;
        }
        const bool polite = ending == "ます" || ending == "ますよ" || ending == "ますね" || ending == "ますわ" ||
                            (humble && ending == "ましょう");
        const bool plain = ending == "る" || ending == "よ" || ending == "ね" || ending == "わ" || ending == "さ" ||
                           ending == "ぜ" || ending == "ぞ" || ending == "ろう" || ending == "よう" || ending == "のじゃ";
        // The verb itself ends in る, ろう, よう or ます: not the request あげてね, やってよ.
        const std::string_view tail = it->text.substr(
            std::min(it->text.size(), static_cast<std::size_t>(it->start) + it->group->surface.size()));
        if (!tail.starts_with("る") && !tail.starts_with("ろう") && !tail.starts_with("よう") && !tail.starts_with("ま") &&
            !tail.starts_with("のじゃ")) {
            continue;
        }
        // A final particle marks speech outside brackets too (a line of dialogue), and so does an
        // exclamation mark after the あげる of a て form with no other doer or habit before it
        // (見せてあげる！; not 母が作ってあげる！ nor the shouted 見せてやる！), or after the plain
        // verb あげる in る or ます with no doer named at all (チョコ、あげます！; not 彼が花をあげます！; a
        // volitional is cx:grant-will's).
        // The て form may be the item before or the start of the item itself (してあげ).
        const std::string_view lead = gives ? surface.substr(0, surface.size() - std::string_view("あげ").size()) : "";
        const bool afterTe = lead.ends_with("て") || lead.ends_with("で") ||
                             (it->prev != nullptr && it->prev->selected >= 0 &&
                              (it->prev->DirectSurface().ends_with("て") || it->prev->DirectSurface().ends_with("で")));
        const bool spoken = ending == "よ" || ending == "ね" || ending == "わ" || ending == "さ" || ending == "ぜ" ||
                            ending == "ぞ" ||
                            (gives && (afterTe || ((ending == "る" || ending == "ます") && !NamedDoer(it))) && !OtherGiver(it) &&
                             dict::StartsWithMember(HDTRANS_CLASS("mark.spoken-exclamation"), rest) > 0);
        int open = 0, close = 0;
        if (!polite && !plain) continue;
        if (!QuoteAround(f.w, it->tokenIndex, open, close) && !spoken) continue;
        if (polite && humble) {
            it->AssignDirectSlot(it->DirectIndex(), "1겠습니다");
            continue;
        }
        if (humble) continue;
        if (polite) {
            if (surface.ends_with("あげ") || surface.ends_with("上げ")) {
                std::string dst = e->dst;
                dst.replace(dst.size() - std::string_view("&CJ@").size(), std::string_view::npos, "드&AA@");
                it->AssignEntrySurface(it->selected, dst);
            }
            it->AssignDirectSlot(it->DirectIndex(), "3게요");
            continue;
        }
        std::string quote;
        const int from = open >= 0 ? open : 0;
        const int to = close >= 0 ? close : f.w.TokenCount() - 1;
        for (int k = from; k <= to; k++) quote += f.w.Tok(k).text;
        it->AssignDirectSlot(it->DirectIndex(), OldSpeech(quote) || surface.ends_with("くれてや") ? "1마" : "3게");
    }
}

namespace {

// Punctuation before which an exclaimed adjective may open the utterance.
constexpr std::string_view kExclaimOpeners[] = {"「", "『", "（", "(", "…", "……", "、"};

// Whether the stem's negative lemma is a state (verbNegative).
bool StativeNegative(std::string_view lemma) {
    const std::string_view stem = lemma.substr(0, lemma.size() - std::string_view("지 않다").size());
    return stem.ends_with("있") || stem.ends_with("그렇") || stem.ends_with("얼마 되");
}

// Whether the stem's negative lemma is that of a Korean verb glossing a Japanese adjective (verbNegative).
bool VerbGlossNegative(std::string_view lemma) {
    const std::string_view stem = lemma.substr(0, lemma.size() - std::string_view("지 않다").size());
    return dict::EndsWithMember(HDTRANS_CLASS("ko-verb.negated-stem-end"), stem) > 0;
}

// Whether the negative is the bare 하지 않다 after a stative Sino する noun (gram Hw), whose Korean 하다 is an
// adjective: 不足していない 부족하지 않다, 充実してない 충실하지 않다 (spec LEX-5652).
bool StativeNounNegative(const Item* it, std::string_view lemma) {
    if (lemma != "하지 않다") return false;
    const Item* p = it->prev;
    return p != nullptr && p->selected >= 0 && Has(p->GAttr(p->selected), "Hw");
}

bool AdjectiveNegative(std::string_view lemma) {
    const std::string_view stem = lemma.substr(0, lemma.size() - std::string_view("지 않다").size());
    return dict::EndsWithMember(HDTRANS_CLASS("ko-adjective.stem-end"), stem) > 0;
}

}  // namespace

void ExclaimedAdjective(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (it->DirectIndex() < 0 || OwnedGroup(it->DirectGroup()) || At(it->Code(it->selected), 0) != '7' ||
            it->DirectText(it->DirectIndex()) != "4" || !IsOneOf(it->After(), kCommaItems)) {
            continue;
        }
        if (const Item* p = it->prev; p != nullptr && !IsOneOf(p, kExclaimOpeners)) continue;
        if (const Item* n = it->After()->next; n != nullptr && n->selected >= 0 && At(n->Code(n->selected), 0) == '7' &&
                                            !IsWord(n, it->group->surface)) {
            continue;
        }
        if (const Item* n = it->After()->next; n != nullptr && n->selected >= 0 &&
                                            (At(n->Code(n->selected), 0) == '1' || n->group->surface.starts_with("で") ||
                                             n->group->surface.starts_with("だ"))) {
            continue;
        }
        for (int slot = 0; slot < it->DirectCount(); slot++) {
            if (it->detail->enabled[slot] && it->DirectText(slot) == "1" + std::string(kKoDa)) {
                it->SetDirectIndex(slot);
                break;
            }
        }
    }
}

void VerbNegative(Flusher& f) {
    for (Item* it = f.w.chain.head; it != nullptr; it = it->next) {
        if (it->DirectIndex() < 0 || At(it->Code(it->selected), 0) != '7') continue;
        const std::string lemma = ItemLemma(f, it, it->selected);
        if (!lemma.ends_with("지 않다") || StativeNegative(lemma) || StativeNounNegative(it, lemma)) continue;
        const std::string_view surface = it->group->surface;
        if (!surface.ends_with("な")) continue;
        const std::string_view stem = surface.substr(0, surface.size() - std::string_view("な").size());
        if (stem.empty() || stem.ends_with("じゃ") || stem.ends_with("では")) continue;
        Entry* e = it->DirectEntry(it->DirectIndex());
        if (e == nullptr) continue;
        // The く of a Japanese adjective (美しくない) takes the adjective attributive 않은 unless the Korean stem is a verb
        // that glosses it (似つかわしくない 어울리지 않는, spec GRM-3963).
        if ((stem.ends_with("く") && !VerbGlossNegative(lemma)) || AdjectiveNegative(lemma)) {
            if (e->dst == "4") it->AssignDirectSlot(it->DirectIndex(), "1은");
        } else if (e->dst.starts_with("1다") && !e->dst.starts_with("1다가") && !e->dst.starts_with("1다간")) {
            // every ending that starts with the plain 다 (1다, 1다고, 1다면, 1다는), not the 다가 or 다간 of a switch:
            // 어울리지 않는다고 (spec LEX-5052)
            it->AssignDirectSlot(it->DirectIndex(), "1는다" + e->dst.substr(std::string_view("1다").size()));
        } else if (e->dst == "4") {
            it->AssignDirectSlot(it->DirectIndex(), "1는");
        }
    }
}

}  // namespace hdTrans::word
