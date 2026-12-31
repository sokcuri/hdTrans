#pragma once
// The state of the word stage over one chunk: the tokens, the lookup context the
// lookups carry from token to token, and the chain of the current sentence.
#include <memory>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/output/compose.h"
#include "core/word/analyze.h"
#include "core/word/item.h"
#include "core/word/journal.h"
#include "core/word/util.h"

namespace hdTrans::word {

// Lookup modes.
enum LookupModeNumber : int {
    kModeGeneral = 0,
    kModeAdjectivalNounEnding = 1,
    kModeAdjectiveEnding = 2,
    kModeVerbEnding = 3,
    kModePrefixVerb = 4,
};

struct Lookup {
    Record* records = nullptr;
    int count = 0;  // the candidate count of the lookup, which the checks test
};

// The marks open around a place: thought marks (mark.thought-open, closed by
// mark.thought-close) and the marks of a word spelled out (output::kEmphasisOpen, closed by
// output::kEmphasisClose).
struct OpenMarks {
    int thought = 0;
    int spelled = 0;
};

// The marks open after s when open were open before it.
OpenMarks OpenMarksAfter(std::string_view s, OpenMarks open);

// The longest katakana run the katakana reorders read whole or cover (candidate.cpp) and the
// segmentation lattice counts as one (segcost.cpp).
inline constexpr std::size_t kKatakanaRunMax = 24;

// The segmentation lattice (segcost.cpp).
struct SegEdge;
struct SegPiece;
struct SegRunMemo;
struct SegTokenPaths;
struct SegWindow;
struct KanaTextPhrase;

// The codes of a given name of the name layer (一郎), or null when no name layer is loaded.
const dict::Codes* GivenNameCodes(const dict::Snapshot& snapshot);

class Worker {
public:
    Worker(const tokenizer::Tokens& tokens, const dict::Snapshot& snapshot, const dict::LookupContext& lookup,
           const Settings& settings, Arena& arena, LookupObserver observer);

    const tokenizer::Tokens& tokens;
    const dict::Snapshot& snapshot;
    dict::LookupContext lookupContext;
    Settings settings;
    // With settings.splitWhy, one note per Japanese token: how it was split and the best other split.
    std::vector<std::string> splitNotes;
    Arena& arena;
    LookupObserver observer;

    std::vector<uint8_t> spaced;  // Analysis::spaced
    Chain chain;
    Selection ruleChoice;  // active rule, including assignments to neighbouring items
    Journal journal;       // the writes of the rule running now
    const void* ruleItem = nullptr;  // the item whose rule is running
    int current = -1;  // the token being processed
    // The memo of MarksEnd while Flush runs (the texts of the chain's words stay put then): for a
    // few texts and mark sets, where the run of marks from each offset ends, so that each word of a
    // long run of marks (ー, ～, 、 by the thousand) costs no scan of the rest. A text is known by
    // where it ends, so the rest of a line after each of its words shares one entry.
    struct MarkRuns {
        const char* end = nullptr;
        std::size_t size = 0;
        const char* set = nullptr;
        std::vector<uint32_t> stops;  // by distance from the end: the distance where the run stops
    };
    struct MarkRunMemo {
        bool on = false;
        std::size_t next = 0;
        MarkRuns runs[4];
    };
    mutable MarkRunMemo markRuns;
    // The runs of copies that CopyEnd walked last while CoverSurface reads one text, which stays put
    // then: where each copy of a run starts in the text and where its last ends, so that a word at
    // each later copy costs no walk of the rest of the run (a unit said thousands of times, read
    // from the start of each copy and from inside it: あー and ーあ).
    struct CopyChain {
        std::string unit;
        std::vector<std::size_t> starts;
        std::size_t end = 0;
    };
    struct CopyChains {
        const char* text = nullptr;  // the text CoverSurface reads; null outside it
        std::size_t size = 0;
        std::size_t next = 0;
        // One run per start inside a unit: a periodic run of a unit of up to ten characters is read from
        // up to ten places in a copy (漢字研究 from 漢 and from 研), each with its own shortest unit.
        CopyChain runs[10];
    };
    CopyChains copyChains;
    int insertedLength = 0;
    int candidateRetryCount = 0;
    // While set, a verb or adjective takes only an ending shorter than this one, which left text that no
    // word reads; a validity rule does not reject the shorter ending for the text that the
    // longer one would have taken (と before これ after とこ).
    std::string_view longerEnding;
    // A search that left text unread runs again with the shorter endings of verbs, and keeps
    // the verbs that a shorter ending let it read.
    bool shorterEndings = false;
    std::vector<const Item*> shortenedVerbs;
    // The word search of a token recurses once per word. At kMaxWordDepth levels it stops
    // with the words found so far, and BuildSurfaceTransform goes on at resumeCursor
    // (-1 for none) with resumeParent as the word before and resumeRetries retries used.
    static constexpr int kMaxWordDepth = 300;
    int wordDepth = 0;
    int resumeCursor = -1;
    Item* resumeParent = nullptr;
    int resumeRetries = 0;
    std::string_view transformSurface;
    // Whether query ends transformSurface. A query is most often a view of the surface's own end, which needs no
    // compare of the rest of a long token at each lookup.
    bool EndsSurface(std::string_view query) const {
        return (query.size() <= transformSurface.size() && query.data() + query.size() == transformSurface.data() + transformSurface.size()) ||
               transformSurface.ends_with(query);
    }
    // The word read before the text at kanaAfterAt while the word search looks that text up (KanaAfterWord).
    const Item* kanaAfter = nullptr;
    const char* kanaAfterAt = nullptr;
    // Whether KanaAfterWord held during the lookup DoLookup makes (the word before changed what it read).
    mutable bool kanaAfterHeld_ = false;
    // The rows of the layer kana-fallback that this reading may use, each where the reading without them left a defect:
    // the token and the text from the key to its end (FallbackKeys; spec LEX-8371).
    struct KanaLicense {
        int token = 0;
        std::string rest;
        const dict::UserEntry* row = nullptr;
    };
    std::vector<KanaLicense> kanaLicenses;
    // Whether a word of the token before runs into token, with no space between them (デレデレ|すな, 11|がつの).
    bool JoinsBefore(int token) const;
    // The candidates of the last general lookup that the word before did not change, by its query, token and surface:
    // LatticeKana reads the rows at the search's own cursor from them instead of looking the same text up again.
    struct GeneralLookup {
        const char* data = nullptr;
        std::size_t size = 0;
        int current = -1;
        std::string_view surface;
        std::vector<dict::Candidate> list;
    } lastGeneral_;
    bool fault = false;

    // Token j as the token loop sees it while processing current.
    tokenizer::TokenView Tok(int j) const;
    // Text read by ending lookahead, optionally canonical before the token is visited.
    std::string_view NextText(int j) const;
    int TokenCount() const { return static_cast<int>(tokens.size()); }
    int Span(int j) const { return tokens[static_cast<std::size_t>(j)].span; }
    // Token j as typed once visited (j before current): "" for a token emptied or
    // never visited.
    std::string_view Typed(int j) const;
    // The depth of 「」 and 『』 quotes open at the start of token j, from settings.quoteDepth
    // and the raw text of the tokens before it; computed once for all tokens.
    int QuoteDepth(int j);
    // The depth of quotes open before byte start of text, the text a word of token j was found
    // in: QuoteDepth(j) and the 「」『』 of text before start. When text is the raw text of token j
    // or the start of it, its marks are found with QuoteDepth, once for all tokens.
    int QuoteDepthAt(int j, std::string_view text, int start);
    // The quotes before byte start of text as QuoteDepthAt reads them, with the number of quotes
    // opened from depth 0 (settings.quoteCount before the first token): output::QuotesAfter of the
    // raw text of the tokens before j and of text before start.
    output::QuoteState QuotesAt(int j, std::string_view text, int start);
    // Where token j stands in brace ruby markup: 1 between {rb} and {/rb} (the base), 2
    // between {rt} and {/rt} (the reading), 0 elsewhere; computed once for all tokens.
    int RubyPart(int j);
    // The marks open at the start of token j, from the raw text of the tokens before it;
    // computed once for all tokens.
    OpenMarks OpenMarksAt(int j);

    // Per-token step for token i (control markers are merged by the tokenizer). Sets
    // last to the last token it consumed and returns whether token i ends a sentence.
    bool Dispatch(int i, int& last);
    bool LatinOrDigits(int j) const;
    bool FilterMark(std::string_view s) const;

    // Dictionary lookup with the plain-entry filters of the word stage.
    Lookup DoLookup(std::string_view query, int mode);
    // The dictionary candidates of query as DoLookup finds them, before its constraints, given
    // names and drops; no observer call.
    dict::Candidates WordInfo(std::string_view query, int mode) const;
    // The bytes of the copy written apart from the one next to it (tokenizer::CopySpace) that starts
    // text, a view into the current token; 0 for none.
    std::size_t CopyUnit(std::string_view text) const;
    bool SuVerb(std::string_view stem);
    // Whether after, the text after the stem in い of a わ-row verb written in kanji
    // (彷徨い), is the て or past た that only a く verb in い takes there (彷徨いて is 彷徨く
    // in て). The desire forms (たい, 言いてえ) and a て the sound stage put before an ellipsis
    // (戦い…) do not count.
    bool TeAfterWaStem(std::string_view stem, std::string_view after) const;
    // Whether the godan e-row form that record matched before 、 is also an ichidan stem of its
    // last kanji (砕け、, 入れ、), so a longer godan record does not take it.
    bool IchidanBeforeComma(const Detail& d, std::string_view text, int offset, const Record* record) const;

    // Allocation; every field is set.
    Record* NewRecord();
    Entry* NewEntry(const Record& r);
    Entry* NewEntry();
    Group* NewGroup(Record* records, char mode);
    Detail* NewDetail(int cls, int token);
    Item* NewItem(Detail* d, Group* g, std::string_view text, int start, int token);

    Item* InsertLateCandidate(std::string_view text, int offset, int token, Record* records);
    Item* QueryPrefixTable(std::string_view text, int offset, int token);
    bool MatchDictionary(std::string_view following, std::string_view source, char first, char second);
    // MatchDictionary; with kLines, rows no longer than lineWord bytes reject nothing (LineWordAt).
    template <bool kLines>
    bool MatchRules(std::string_view following, std::string_view source, char first, char second, std::size_t lineWord);
    bool GodanImperative(std::string_view form) const;
    bool VerbFormSpelling(std::string_view form) const;
    // Whether ending starts with the す of a clipped っす that stem, in kana, takes as a verb of the dictionary
    // (いや + すね is いやす + ね, not いや + っすね; spec LEX-7870).
    bool StemTakesSu(std::string_view stem, std::string_view ending) const;
    bool ProvenName(std::string_view key) const;
    bool GodanCausative(std::string_view stem) const;
    bool IchidanPartner(std::string_view stem, std::string_view kana) const;
    bool GodanBase(std::string_view stem) const;
    bool CausativeOfShorter(std::string_view stem) const;
    bool UnwrittenComma(std::string_view rest) const;
    bool SentenceFinal(std::string_view rest, int token, bool comma) const;
    bool EndingApplies(const Entry& e, std::string_view rest, int token) const;
    // Whether the text of the current token from byte start to byte end, read as one word, crosses a break of
    // joined lines and starts or ends inside a word that a line beside the break has on its own
    // (settings.lineBreaks): 時は / まるで holds no はまる. A row of a particle and a verb (gram Pj) may end inside
    // a word (問題に / ならない, 身支度に / 合わせて) and start inside a compound particle (などに / より), and the
    // start of an ending is not read; its stem ends at stemEnd.
    enum class LineCut : uint8_t { Word, Verb, ParticleVerb, Ending };
    bool CutsLineWord(std::size_t start, std::size_t end, LineCut cut, std::size_t stemEnd = 0) const;
    // Whether the stem of a verb, from byte start to stemEnd, is the と of a quotation that ends a line before a break
    // of joined lines (違いますよと / こういう話: no 溶こう), not one before a form of する (と / して) or before a っ
    // (対策をと / っています: 取って).
    bool QuotationStem(std::size_t start, std::size_t stemEnd) const;
    // The bytes of the word that the line after a break of joined lines starts with, read alone, where text starts
    // at that break; 0 elsewhere, and with content for a word that is no BreakWord::content. A validity rule rejects
    // no ending before the break for a text no longer than that word (燃えていると / この: と before こ; 面白くて /
    // はまりました).
    std::size_t LineWordAt(std::string_view text, bool content = false) const;
    bool CutsWord(std::string_view before, std::string_view ending, std::string_view after, int start, bool shortStem = false) const;
    bool WordAfterAdnominal(std::string_view after) const;
    uint8_t Register(const dict::UserEntry& u) const;
    Record* CreateSyntheticRecord(int token, std::string_view source, bool emptyTarget);
    bool Transliterate(std::string_view s, std::string& out);

private:
    std::vector<int> quoteDepths_;  // QuoteDepth by token, empty until first asked
    std::vector<int> quoteCounts_;  // the quotes opened before each token, filled with quoteDepths_
    // The quote marks of the raw text of all tokens in order (byte end in the token, depth and
    // quotes opened after it), and by token the first of them (one more for the end); filled with
    // quoteDepths_.
    struct QuoteMark {
        int end;
        int depth;
        int count;
    };
    std::vector<QuoteMark> quoteMarks_;
    std::vector<uint32_t> quoteMarkFirst_;
    std::vector<uint8_t> rubyParts_;  // RubyPart by token, empty until first asked
    std::vector<OpenMarks> openMarks_;  // OpenMarksAt by token and after the last, empty until first asked
    // The last lookup of the whole ending table (query "", kModeVerbEnding), which a verb
    // continuation makes at every verb; DoLookup gives it again when a new one equals it.
    Lookup endings_;
    // The candidates endings_ was made from: the same candidates make the same records again (an empty query drops
    // none by the text around), so DoLookup gives endings_ without making them.
    std::vector<dict::Candidate> endingsFound_;
    std::vector<uint32_t> constraintKinds_;  // ApplyConstraints, by candidate
    int endingsFoundCount_ = -1;

    void Insert(Item* it);
    void BuildTokenTransformText(int i);
    void BuildSyntheticTransform(std::string_view surface, int token, int offset, bool emptyTarget);
    std::string FilterKana(std::string_view text) const;
    // The record of a numeral, ASCII digits or punctuation at source; digits: a kanji number
    // that is not looked up in the dictionary.
    Record* LookupFallbackRecord(int token, std::string_view source, int left, int right, bool digits = false);
    // afterMyriad: the text before source ends with 万 or 億.
    Record* ProbeNumericPrefix(int token, std::string_view source, bool afterMyriad = false);
    void BuildSurfaceTransform(int token, std::string_view surface);
    // BuildSurfaceTransform without the lattice: the word search, and once more with the shorter endings of verbs
    // (whether that reading was kept).
    bool SearchSurface(int token, std::string_view surface);
    // The words the lattice read where the search left a piece of a word over (ReadLeftOvers): the span in the token's
    // text, the kinds of word it may be, each the second character of a part code (none for an honorific prefix), and
    // the length of its row, 0 for any. While planned_ holds words the search of plannedText_ takes each at its place.
    struct PlannedWord {
        int start = 0, end = 0;
        std::string kinds;
        int key = 0;
    };
    std::vector<PlannedWord> planned_;
    std::string_view plannedText_;
    const PlannedWord* PlannedAt(std::string_view full, int cursor) const;
    Item* PlannedItem(std::string_view full, int cursor, int token, Record* records, const PlannedWord& word);
    void ReadLeftOvers(int token, std::string_view surface, Item* mark, bool shortened);
    int ReadPieces(int token, std::string_view surface, const Item* mark, std::vector<SegPiece>& out) const;
    void PlanWords(int token, std::string_view s, const std::vector<SegPiece>& pieces, std::size_t first, std::size_t last);
    // The items of the current token, which follow mark in the chain, taken out of it and put back.
    struct TokenItems {
        Item* head = nullptr;
        Item* tail = nullptr;
    };
    TokenItems TakeItems(Item* mark);
    void PutItems(Item* mark, const TokenItems& items);
    // The segmentation lattice (segcost.cpp). SegReport reads token again as one best path: with
    // settings.splitWhy it adds the token's split note.
    void SegReport(int token, std::string_view surface, const Item* mark);
    void SegEdgesAt(std::string_view s, int p, int token, bool detail, std::vector<SegEdge>& out, bool endings = false);
    bool WordHolds(std::string_view s, int p, int token, int start, int end);
    Record* RowRecord(const dict::Candidate& c);
    void ShorterEnds(std::string_view s, int p, int token, Record* record, const Item& longest, std::vector<int>& out);
    bool SegTokenLattice(int token, std::string_view surface, const Item* mark, SegTokenPaths& out);
    // The end and the kana counts of the katakana run SegEdgesAt reads last.
    std::shared_ptr<SegRunMemo> segRun_;
    // The lattice of the katakana run LatticeKatakana reads (one at a time).
    const SegWindow& SegWindowFor(std::string_view s, int start, int end, int token);
    std::shared_ptr<SegWindow> segWindow_;
    // The phrase LatticeKanaText read last.
    std::shared_ptr<KanaTextPhrase> kanaPhrase_;
    // At the start of a katakana run: the run read whole by its sound first, where the lattice says so.
    Record* LatticeKatakana(Record* records, std::string_view full, int cursor, int token);
    // Inside a kanji run: the first word of the lattice's path first, where the lattice says so.
    Record* LatticeKanji(Record* records, std::string_view full, int cursor, int token);
    Record* SurnameBeforeTitle(Record* records, std::string_view run);
    // Inside a hiragana stretch: the first word of the lattice's path first, where the search breaks a kana word.
    Record* LatticeKana(Record* records, std::string_view full, int cursor, int token, const Item* parent);
    // The rows of the layer kana-text whose key text starts with; none where a name of the document that is as long
    // starts there too (spec LEX-8372).
    std::vector<const dict::UserEntry*> KanaTextAt(std::string_view text) const;
    // In a line written in kana (Settings::kanaText): the first word of the cheapest path to the end of the phrase first.
    Record* LatticeKanaText(Record* records, std::string_view full, int cursor, int token, const Item* parent);
    // The spans of the current token whose record LatticeKatakana or LatticeKanji put first; SegReport says
    // "lattice" where the search's path keeps one of them as a word.
    std::vector<std::pair<int, int>> segDecided_;
    // The arena's fill before a probe that makes records and items only to read where a word ends (SegEdgesAt,
    // LatticeKana); RewindProbe gives back what the probe made.
    struct ProbeMark {
        std::size_t items, groups, entries, details, records, texts;
        const Record* endings;
    };
    ProbeMark MarkProbe() const;
    // texts false keeps the texts the probe kept (a cache keyed by a text's address then never meets another text there).
    void RewindProbe(const ProbeMark& m, bool texts = true);
    // Gives back the items, groups, entries and details a probe made, keeping its records and texts.
    void RewindProbeItems(const ProbeMark& m);
    // Runs check, which reads with InsertLateCandidate where words would go and returns a record or records (or null)
    // but no item it made: those go back, and so do its records when it returns none.
    template <class F>
    auto Probing(F&& check) {
        const ProbeMark mark = MarkProbe();
        const auto found = check();
        if (found == nullptr) RewindProbe(mark, false);
        else RewindProbeItems(mark);
        return found;
    }
    // The place whose verbs SegEdgesAt probes one by one (text, byte offset, token; text null outside it), and whether
    // the prefix table read nothing there.
    struct PrefixProbe {
        const char* text = nullptr;
        std::size_t size = 0;
        int offset = -1;
        int token = -1;
        bool none = false;
    } prefixProbe_;
    // The item LatticeKana read at cursor of text from records, where it gave those records back as they were: the
    // search takes it in place of reading the same records at the same place again (records null for none).
    struct LatticePick {
        const char* text = nullptr;
        std::size_t size = 0;
        int cursor = -1;
        int token = -1;
        const Record* records = nullptr;
        Item* item = nullptr;
    } latticePick_;
    // The words of full from cursor to its end; parent is the word before cursor.
    void CoverSurface(int token, std::string_view full, int cursor, Item* parent);
    std::size_t CopyEnd(std::string_view text, std::string_view before);
    bool TranslateCandidateAt(std::string_view full, int cursor, int token, Item* parent);
    // TranslateCandidateAt after a candidate or at a place of CoverSurface. Where the words fail, the items and records
    // that search made go back (RewindProbe, keeping texts) when nothing outside it holds one: it inserted no item, left
    // no resume point, shortened no verb and left nothing for the search to pick. A long text read word by word then
    // keeps only the readings it can still use.
    bool TranslateAfter(std::string_view full, int cursor, int token, Item* parent);
    // Items inserted into the chain, counted (TranslateAfter).
    std::size_t inserted_ = 0;
    bool SpellsNumber(Record* records, const Record& number, std::string_view text);
    bool VerbalNounAtCounter(Record* records, const Record& number, std::string_view text);
    bool CountBeforeFollower(Record* records, const Record& number, std::string_view text, int token);
    bool ProcessCandidateRecord(std::string_view full, int cursor, int token, Record* records, Item* parent);
    const Record* ReadingLead(std::string_view full, int cursor, int token, Record* records);
    Record* KanaWordFirst(std::string_view full, int cursor, int token, Record* records, const Item* parent);
    Record* KanaNounOverOneKanaStem(std::string_view full, int cursor, int token, Record* records);
    // Whether a dictionary word starts at full[cursor:].
    bool WordAt(std::string_view full, int cursor, int token);
    // The shorter readings to take at full[cursor:] instead of c when c leaves one stray hiragana
    // that a shorter reading lets the next word take; null when c stands.
    Record* OverStrayKana(std::string_view full, int cursor, int token, const Item& c);
    Record* OverFusedParticle(std::string_view full, int cursor, int token, const Item& c);
    // The shorter reading to take instead of c when c leaves the stem い of いる behind it and a word after the shorter
    // reading takes it (GRM-8100); null when c stands.
    Record* OverLoneIru(std::string_view full, int cursor, int token, const Item& c);
    Record* OverParticleKanaWord(std::string_view full, int cursor, int token, const Item& c, const Item* parent);
    // The reading at full[p:] that runs farthest: its end (p for none) and its item, and the farthest key end there.
    struct Reach {
        int end = 0;
        int key = 0;  // the farthest end of a dictionary key there, endings left out
        const Item* item = nullptr;
    };
    Reach ReadingReach(std::string_view full, int p, int token);
    // LEX-8021 and LEX-8020: the record order at full[cursor:] for a noun or adverb row that spells a verb before its
    // て form, and for an ichidan stem with a noun row before a case particle.
    Record* VerbOverNounBeforeTe(Record* records, std::string_view full, int cursor, int token);
    Record* NounOverStemBeforeParticle(Record* records, std::string_view full, int cursor, int token, const Item* parent);
    // The longer reading left at cursor that takes the place of c when the retry budget is spent; null for none.
    Item* LongerAtExhaustion(std::string_view full, int cursor, int token, const Item& c);
    // A phrase reading X の Y whose Y starts a noun running past it (次の日 of 次の日曜日): the shorter reading that ends
    // where that noun starts; null when c stands.
    Record* OverCutWord(std::string_view full, int cursor, int token, const Item& c);
    // A noun whose last part starts a verb that runs past it before hiragana no noun takes (雨降り + ますね,
    // 私行 + きます): the shorter reading that ends where that verb starts; null when c stands.
    Record* OverSwallowedVerb(std::string_view full, int cursor, int token, const Item& c);
    // Whether the verb shorter, read from records at full[cursor:] with a shorter ending, reads the
    // same where the text ends after it.
    bool StandsAlone(std::string_view full, int cursor, int token, Record* records, const Item& shorter);
    // Text path: a country or province (noun.realm-name) with 国 before a compound of that 国
    // (noun.realm-compound, and noun.realm-province-compound after a province) gives it its 国 (美濃国境
    // 美濃 + 国境, 日本国内 日本 + 国内, 出羽国人 出羽 + 国人): the reading of
    // the name that the name with 国 starts with moves to the front, when no longer word starts
    // after the name with 国 (越前国旗頭 stays 越前国 + 旗頭).
    Record* NounBeforeCompound(Record* records, std::string_view text);
    bool AnchorAround(int i) const;
    Item* ProtectedItem(int token);
    Item* HonorificItem(std::string_view full, int cursor, int token, Item* parent);
    Record* SanBeforeWord(std::string_view full, int cursor, int token, const Item* before);
    // The word that ends where the word at cursor starts: parent, or the last word of the chain
    // when it ends there in the token or is a protected token right before it; else null.
    Item* WordBefore(int cursor, int token, Item* parent) const;
    Record* DropStraySuffixes(Record* records, std::string_view full, int cursor, int token, Item* parent);

    // Lookup filters.
    bool Skip(const dict::UserEntry& u, std::string_view query) const;
    bool EndRowFits(const dict::UserEntry& u, std::string_view query) const;
    bool TrailsOff(std::string_view rest) const;
    bool Asks(std::string_view rest) const;
    bool PatternFits(const dict::UserEntry& u, std::string_view query) const;
    bool KanaBounded(std::string_view key, std::string_view query) const;
    bool StandsApart(std::string_view key, std::string_view query) const;
    bool KanaWord(const dict::UserEntry& u, std::string_view query) const;
    bool KanaAfterWord(const dict::UserEntry& u, std::string_view query) const;
    bool KanaAfterWordIn(const dict::UserEntry& u, std::string_view query) const;
    bool DoubledSoundBefore(std::string_view query) const;
    bool KanaModifierBefore(std::string_view query) const;
    bool KanaBeforeParticle(const dict::UserEntry& u, std::string_view rest) const;
    bool KanaBeforeDe(const dict::UserEntry& u, std::string_view rest) const;
    bool KanaBeforeCopula(const dict::UserEntry& u, std::string_view query) const;
    bool KanaBeforeSuru(const dict::UserEntry& u, std::string_view rest) const;
    void ApplyConstraints(dict::Candidates& found, std::string_view query);
    void ReadGivenNames(dict::Candidates& found, std::string_view query);
    // Whether the text head that a word follows in its token ends in something other than a noun
    // (ConstraintContext::NotAfterNoun).
    bool NotAfterNoun(std::string_view head);
    // Whether lead ends in a noun: the ん of a nominalizer, or a word with a kanji or katakana that ends
    // there and has a noun sense or is not in the dictionary (ConstraintContext::AfterNounBeforeListed).
    bool AfterNoun(std::string_view lead);
    // Whether the hiragana noun source at the start of query, after head, is a particle and the start
    // of a longer word (ConstraintContext::ParticleSplit).
    bool ParticleSplit(std::string_view head, std::string_view source, std::string_view query,
                       const std::vector<dict::Candidate>& list);
    // Whether the kanji word source at the start of query starts with a counter and cuts a longer word that starts
    // after it (ConstraintContext::CounterCutsWord).
    bool CounterCutsWord(std::string_view source, std::string_view query, const std::vector<dict::Candidate>& list);
    // Whether rest, the text after a て form's って, starts the ている aspect (ConstraintContext::BeforeTopicTte).
    bool TeAspectAt(std::string_view rest);
    void DropBoundUtterances(Lookup& l, std::string_view query);
    void DropNegatedAdverbs(Lookup& l, std::string_view query);
    void DropFinalAdnominals(Lookup& l, std::string_view query);
    void DropOpenUtterances(Lookup& l, std::string_view query);
    void DropKanaBoundProper(Lookup& l, std::string_view query);
    void DropModalSplits(Lookup& l, std::string_view query);
    bool SplitsModal(const Record& r, std::string_view query, bool afterKa) const;
    bool SplitsKashira(const Record& r, std::string_view query) const;
    bool SplitsDeshou(const Record& r, std::string_view query) const;
    bool SplitsVerb(const Record& r, std::string_view query) const;
    bool SplitsPrefixWord(const Record& r, std::string_view query) const;
    bool PersonSuffixAt(std::string_view s) const;
    // Whether text starts with an honorific that HonorificItem reads after a name.
    static bool StartsWithHonorific(std::string_view text);
    bool VerbUtterance(const Record& r) const;
    void TransliterateGlosses(Record* records);
};

// Matches the conjugation of a verb record at text[offset:]: walks the records of the
// same length from records on, sets d.patternKind and d.kind (the branch), and returns
// whether one matched; stop is the record it stopped at.
bool MatchConjugation(Detail& d, std::string_view text, int offset, Record* records, Record*& stop);
bool MatchKind(Detail& d, std::string_view tail, std::string_view recordText, const Record& record,
               bool potential = false);

// The conjugation analysis of a verb with key and kind (part code byte 3) on tail, the
// text after the key: the branch (endings attaching to it have part code byte 2
// '0'+branch) and the length of the conjugation pattern; false when no branch matches.
bool AnalyseVerbTail(std::string_view key, char kind, std::string_view tail, int& branch, int& length);

// Whether text starts with a particle or punctuation after a noun, or is empty.
bool NounEndAt(std::string_view text);

// The length of the kana name of the name layer, two kana or more, that starts s and that an
// honorific of honorific.name follows (そうすけ君, こうのすけくん) and no dictionary word that starts inside
// the name runs through (みなさん of がんばるみなさん), or 0: such a name is whole, and no
// word before it ends inside it (走ってきたそうすけ君: not 来たい and そう, nor the volitional of 来たす;
// spec LEX-7866).
std::size_t NameBeforeHonorific(const dict::Snapshot& snapshot, std::string_view s);

// Whether the adjective stem with its nominal ending is a word of the dictionary already: stem is
// also the key of a verb, whose continuative it then spells (楽し of 楽しむ: 楽しみ), or stem and
// nominal are the key of a noun (高み, 甘み).
bool VerbOrNounKey(const dict::Snapshot& snapshot, std::string_view stem, std::string_view nominal);

// The enabled endings of g, read on a form of an auxiliary, rewritten for the verb before it: head
// is the Korean of the auxiliary ending in its marker family (6 버&AA@), and the ending's class
// digit picks the form of that family (5지만 → 6 버렸지만). An ending whose class has no such form
// is disabled; false when none is left. With every, the disabled endings are rewritten too, for a
// later stage that enables one again (the auxiliary of the と form and of はる).
bool ProgressiveEndings(Group& g, Detail& d, std::string_view head, bool every = false);

// Whether a verb record of conjugation class sub may join a group whose first record
// has class first, for conjugation branch mode.
bool VerbClassJoins(char mode, char first, char sub);

// Whether text ends in a noun: a kanji, katakana, a letter, a digit, a closing
// bracket or a pronoun written in hiragana.
bool NounBefore(std::string_view text);

// A plain-dictionary ending group.
bool OwnedGroup(const Group* g);

// Whether the number at the start of text, of size bytes, is the denominator of a fraction:
// fraction.of and a number or a question word for one follow it (十分の一 10분의 1, 三分の二
// 3분의 2, 十二分の一 12분의 1), so that a word spelled with the number (十分 충분히) gives way.
bool FractionAt(std::string_view text, std::size_t size);

}  // namespace hdTrans::word
