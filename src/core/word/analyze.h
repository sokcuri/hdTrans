#pragma once
// The analyze stage: the per-token word stage that turns the tokens of a chunk into
// the item chain of each sentence, up to the end-of-sentence passes.
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "core/dict/snapshot.h"
#include "core/tokenizer/token.h"
#include "core/word/attach.h"
#include "core/word/item.h"
#include "core/word/select.h"

namespace hdTrans::word {

class Worker;
struct MisreadModel;
struct SessionSenses;

// Each switch and its default; reference mode disables every switch.
#define HDTRANS_IMPROVEMENTS(X) \
    X(extraBuiltin, true)             /* Additional builtin dictionary rows. */ \
    X(literalCleanup, true)           /* Literal output replacements. */ \
    X(kanjiNumbers, true)             /* Kanji numbers with 百, 千 and of two or more characters as digits. */ \
    X(imperativeEu, true)             /* Imperative form of Korean stems ending in 으. */ \
    X(causativePassive, true)         /* Short causative-passive verb endings. */ \
    X(exclamationNa, true)            /* Exclamatory な after predicates. */ \
    X(dialectForms, true)             /* Colloquial negative and contracted verb forms. */ \
    X(predicateVariants, true)        /* Kanji spellings of grammatical words after a predicate (様 よう). */ \
    X(documentSenses, false)          /* Reuse trusted lexical senses within a session. */ \
    X(desireWindow, false)            /* Eight-character lookahead for desire endings. */ \
    X(expandedGroups, true)           /* Allow more than 100 entries in a group. */ \
    X(semanticAlternatives, true)     /* Check every alternative of a semantic attribute. */ \
    X(preserveNeighbourSlots, false)  /* Preserve direct slots during neighbour traversal. */ \
    X(perLevelRetries, false)         /* Give each candidate search level its own retry count. */ \
    X(nonterminalBoundary, true)      /* End an unterminated ending at the query boundary. */ \
    X(shorterEndings, true)           /* Read a verb with a shorter ending when its longest leaves text unread. */ \
    X(tailLengthCheck, false)         /* Measure the matched tail rather than the whole record. */ \
    X(preparedNextToken, false)       /* Canonicalize lookahead token text before lookup. */ \
    X(forwardTerminal, false)         /* Visit terminal-form candidates from left to right. */ \
    X(misreadFilter, false)           /* Replace a chosen candidate the misread model scores as a misreading. */ \
    X(cgRules, true)                  /* Run the hand CG-lite rules over the misread decisions. */ \
    X(cgLearned, false)               /* Run the learned CG-lite rules over the misread decisions. */

struct Improvements {
#define HDTRANS_IMPROVEMENT_FIELD(name, defaultValue) bool name = defaultValue;
    HDTRANS_IMPROVEMENTS(HDTRANS_IMPROVEMENT_FIELD)
#undef HDTRANS_IMPROVEMENT_FIELD

    static Improvements Reference() {
        Improvements improvements;
#define HDTRANS_REFERENCE_IMPROVEMENT(name, defaultValue) improvements.name = false;
        HDTRANS_IMPROVEMENTS(HDTRANS_REFERENCE_IMPROVEMENT)
#undef HDTRANS_REFERENCE_IMPROVEMENT
        return improvements;
    }
};

// Whether a line holds one of cues (LineHolds), read when a rule first asks: the scan for a long list costs
// nothing in the lines that no rule asks about, and a line that asks many times is read once.
class LineCue {
public:
    // line and cues outlive the object.
    LineCue(std::string_view line, std::span<const std::string_view> cues) : line_(line), cues_(cues) {}
    bool Held() const;

private:
    std::string_view line_;
    std::span<const std::string_view> cues_;
    mutable std::optional<bool> held_;
};

// The switches the word stage reads.
struct Settings {
    Improvements improvements;
    SessionSenses* sessionSenses = nullptr;

    static Settings Reference() {
        Settings settings;
        settings.improvements = Improvements::Reference();
        return settings;
    }

    // Text input: the word choices and lookup filters of the text path apply.
    bool text = false;
    // The preferTerminal pass of the sentence passes is on.
    bool terminal = false;
    // The line of verse goes on in the next line of its document: a て form that ends it is
    // the connective 고 rather than a request.
    bool verse = false;
    // Lines may break in the middle of a sentence: the end of the text ends no sentence.
    bool wrapped = false;
    // The words beside each break of joined wrapped lines (tokenizer::ControlMarker::lineBreak).
    std::span<const tokenizer::LineBreak> lineBreaks;
    // Text path: the last character of the line's text before the chunk, white space
    // aside; empty for the first chunk.
    std::string_view before;
    // Text path: the source text of the line before the chunk, from the start of its column (a call
    // answered in the chunk before: え？　なんですか).
    std::string_view lineBefore;
    // Text path: the depth of 「」 and 『』 open at the start of the chunk.
    int quoteDepth = 0;
    // Text path: the quotes of the line opened outside any quote before the chunk, and the styles
    // of the line's quotes (pipeline::QuoteStyles with output::kCasualSpeech: element 0 the text
    // outside quotes, element k the k-th quote), read by the construction feature casual-level.
    int quoteCount = 0;
    std::span<const std::uint8_t> quoteStyles;
    // Text path: the speech level the speech-level stage decides for the line from the source
    // (spec/register.md); none where the stage does not write the line.
    enum class LineLevel : std::uint8_t { none, plain, casual, polite, formal, other };
    LineLevel lineLevel = LineLevel::none;
    // With lineLevel: the line speaks in an authoritative voice (spec REG-14); the document is prose
    // fiction (spec REG-20); the levels of the quotes of a line of several quotes, in order (REG-15).
    bool authoritative = false;
    bool prose = false;
    // With lineLevel: the level comes from a plain end the source says (cue key casual), not from a line
    // with no cue at all (bare), and the line answers with no polite はい or いいえ.
    bool casualCue = false;
    std::span<const LineLevel> quoteLevels;
    // Text path: a space parts the chunk from more of its line, read by the construction feature before-blank.
    bool blankAhead = false;
    // Text path, with blankAhead: a call to a person and a question mark follow the space (pipeline::internal::AskedPerson).
    // Read by the construction feature person-asked-past-space.
    bool personAsked = false;
    // Text path: the line uses the tic ぽい (PoiTicLine).
    bool poiTic = false;
    // Text path: the line speaks humbly to a superior, or threatens or commands an inferior
    // (LineHolds with speech.humble-cue and speech.threat-cue), read by the construction features
    // humble-line and threat-line.
    bool humbleLine = false;
    bool threatLine = false;
    // Text path: the line holds a set phrase that the phrase layer writes in 합쇼체 (speech.set-cue: ようこそ
    // 어서 오십시오), read by the construction feature set-line.
    bool setLine = false;
    // Text path: the line speaks in the formal ます style or a set phrase of formality (speech.formal-cue), read by the
    // construction feature formal-line.
    bool formalLine = false;
    // Text path: the line holds a mark of old speech that makes a 妾 the speaker (speech.old-self-cue: わらわ,
    // じゃ, ておる, おぬし, そなた), read by the construction feature old-self-line.
    bool oldSelfLine = false;
    // Text path: whether the line speaks of food or drink (word.taste-cue: 料理, 食べ, 飲), read by the
    // construction feature taste-line; null for no.
    const LineCue* tasteLine = nullptr;
    // Text path: the line is written in kana with its phrases spaced apart (KanaTextLine; spec LEX-8370): the word
    // search reads each phrase by the segmentation lattice, with the kana spellings of the layer kana-text.
    bool kanaText = false;
    // Text path: the document writes its speech in 「」, so its text outside them is narration.
    bool narrated = false;
    // Text path: the name rows of the document's name list, applied with the snapshot's packs; null
    // for none.
    const dict::PackTable* documentPacks = nullptr;
    // Empty by default; the list and its names outlive the analysis.
    std::span<const Scorer> scorers;
    std::span<const Scorer> shadowScorers;  // recorded only when selectShadow is set
    bool selectShadow = false;
    bool splitWhy = false;  // the word search writes a split note per token (Analysis::splits)
    bool selectRules = false;  // scorers may override context or rule choices, never sense rows
    const MisreadModel* misreadModel = nullptr;  // the misread filter's model; null for the built-in one
    rules::Tally* ruleTally = nullptr;  // counts the runs of the selection rules when set
    // The speech level (an output register, 0 for automatic) of sentence-final plain
    // and polite predicates; it selects the plain-dictionary end rows with a register.
    uint8_t registers[2] = {0, 0};
    int hanjaToHangul = 1;    // synthetic targets: kanji as their Hangul reading
    int deleteJapan = 1;      // synthetic targets: kana dropped
    int tokenizerOption = 1;  // a J2 ending matches at the end of the token text
    // The marks the loaded pre-filter writes (filter::Filters::Marks), sorted: such a character
    // standing alone is no word of its own, so it stays joined to its neighbours for the post-filter.
    std::span<const char32_t> filterMarks;
    // The characters the loaded pre-filter writes before kana (filter::Filters::Written), sorted:
    // kana right after one is text the pre-filter wrote, not an unknown stem to read by sound.
    std::span<const char32_t> filterWritten;
    // Attachment annotations for the packs layer (attach.h); null: the layer reads its own context.
    const AttachProvider* attach = nullptr;
};

// Called after every dictionary lookup with the token being processed (-1 before the
// first), the query, the mode and the candidates after the filters.
struct LookupObserver {
    void (*fn)(void* context, int token, std::string_view query, int mode, const Record* records) = nullptr;
    void* context = nullptr;
};

// One sentence of a chunk.
struct Sentence {
    int first = 0;  // its tokens
    int last = 0;
    Chain chain;
    // Its control markers: tokens.markers[markerBegin, markerEnd).
    int markerBegin = 0;
    int markerEnd = 0;
    // The lookup context at its end, which the lookups of the sentence passes keep:
    // the token being processed and the last Japanese token text segmented.
    int current = -1;
    std::string_view transformSurface;
};

// The sentences of a chunk.
struct Analysis {
    std::vector<Sentence> sentences;
    // Per token: a full-width space after a word with a "Wa" grammar code, which
    // reads as " " from then on, is never visited, and does not end the sentence.
    std::vector<uint8_t> spaced;
    // A katakana transliteration fault ended the chunk in the sentence after the
    // last one; the output of the chunk is that of the sentences before.
    bool fault = false;
    // With Settings::splitWhy, per Japanese token: its text, who decided the split (search or lattice),
    // the cost and edges of the split taken, and the best other split, tab-separated.
    std::vector<std::string> splits;
    // With Settings::splitWhy, per dirty segment of the reading: where it starts, armed or weak, and its pieces
    // (spec LEX-8921), tab-separated.
    std::vector<std::string> defects;
    // The state the items refer to (tokens, settings, lookups), which the sentence
    // passes continue with.
    std::unique_ptr<Worker> worker;

    Analysis();
    ~Analysis();
    Analysis(const Analysis&) = delete;
    Analysis& operator=(const Analysis&) = delete;
    Analysis& operator=(Analysis&&) noexcept;
};

// Runs the token loop over tokens (prepared by the tokenizer) and returns the item
// chain of every sentence before its sentence passes. Lookups take the plain
// entries, strategy, prior dictionary and name keys of lookup (its skip is replaced
// by the word stage's own filter). The items live in arena, which is reset first.
void Analyze(const tokenizer::Tokens& tokens, const dict::Snapshot& snapshot, const dict::LookupContext& lookup,
             const Settings& settings, Arena& arena, Analysis& out, LookupObserver observer = {});

// Whether line uses the tic ぽい: ぽい (ぽーい, ぽいぽい) stands alone between marks, or two
// sentences end in っぽい or ぽい (提督さん、情報見るっぽい？了解っぽい。) (constructions.cpp).
bool PoiTicLine(std::string_view line);

// Whether line holds a member of cues outside the members of skip (the 様 of 貴様 is no address in 様).
bool LineHolds(std::string_view line, std::span<const std::string_view> cues, std::span<const std::string_view> skip);
// Whether line is written in kana with its phrases spaced apart (きょうは いい てんきですね): it has no kanji and one
// space, half or full width, stands between two hiragana or katakana.
bool KanaTextLine(std::string_view line);

}  // namespace hdTrans::word
