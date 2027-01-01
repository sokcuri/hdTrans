#pragma once
// The dictionaries loaded from an ordered list of dictionary folders, and the
// lookups over them. A Snapshot is immutable once loaded and may be used from any
// number of threads; everything a lookup depends on besides the dictionaries comes
// in its LookupContext.
//
// Loading (Load) reads the builtin folder (builtin.h) and the top-level *.tsv files
// of the folders, those of each folder in name order. A file may start with a
// header line "#! layer=NAME" (after a byte order mark) that gives its layer; a
// file without one is a base file, and another "#!" first line fails the load.
//   - Column files (their first line that is neither blank nor a "#" comment is a
//     header starting with the key column) of the layer base make the base
//     dictionary. The senses of a file shadow the senses of earlier files with the
//     same key and class digit.
//   - Column files of the layer words are lexicon layers: their senses are added to
//     the senses of earlier files; only a sense with the flag replace shadows the
//     earlier senses of its key and class.
//   - The base senses of a key are ordered by prio, higher first, then by file and
//     line order.
//   - Column files of the layer user make the user dictionary: its records match
//     ahead of the base records and never shadow them.
//   - Column files of the layer names make the name layer (see names.cpp): they
//     shadow earlier name files like base files, but never base senses. Senses with
//     a key that holds 、 or 。 or is an inflected word, or with a long Korean, are
//     dropped (Warnings counts them). A sense with the flag replace respells its key:
//     the base senses of the key that name the same place take its Korean, and so do
//     its senses in the layer; the senses of a respelled key in later name files are
//     dropped unless they respell it too or name a person.
//   - The other files are kept with their text, in order (PlainFiles). Files of the
//     layer readings are names readings tables, of the layer kana kana spellings of
//     base words (userdict::KanaSpellings), of the layers prefilter and postfilter
//     filter rows (filter.h), and the base files plain dictionaries (userdict::Parse),
//     numbered in order from 0; a plain line that does not compile fails the load. The
//     layers kana, kana-text, kana-fallback, readings, prefilter, postfilter and seg-costs are for plain files only, the
//     others but base for column files only.
//   - The user dictionary file, when given and present, loads after the folders.
//     Its dictionary header, if any, is "#! layer=user": as a column file it joins
//     the user dictionary, as a plain file it is the last plain dictionary. Filesystem
//     prefilter/postfilter headers instead retain native filter text. A column user
//     dictionary file is read without the cache.
//   - The builtin endings.tsv is a plain dictionary numbered -1, loaded before the
//     others (their entries of an equal key and part code replace its entries); so
//     are the builtin phrases.tsv (but its interjections in kana, which are
//     utterances of the sound lexicon) and patterns.tsv, for the text path only.
//     senses.tsv is compiled into the sense table (userdict::ParseSenses).
//   - Plain files of the layers pack and pack-classes make the pack table (pack.h), compiled
//     after the sense table, so a folder without them numbers the marker families as before.
//   - The plain file of the layer seg-costs holds the edge costs of the segmentation
//     lattice (seg_costs.h); without it the lattice is off.
//   - Plain files of the layer kana-text hold kana spellings like those of the layer kana that
//     are read only in a line written in kana (Snapshot::KanaText).
//   - Plain files of the layer kana-fallback hold kana spellings that are read only where the
//     other rows leave a defect (Snapshot::KanaFallback).
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/dict/codes.h"
#include "core/dict/seg_costs.h"
#include "core/dict/dict.h"
#include "core/dict/tsv.h"
#include "core/dict/load_info.h"
#include "core/dict/pack.h"
#include "core/dict/row_readings.h"
#include "core/dict/user_text.h"
#include "core/output/families.h"
#include "core/text/lifetime.h"
#include "core/userdict/conjugating.h"
#include "core/userdict/sense.h"
#include "core/userdict/userdict.h"

namespace hdTrans::pipeline {
struct DocumentData;
}

namespace hdTrans::dict {

namespace internal {
class SnapshotFile;
}

enum class FileLayer : uint8_t { Base, Words, Names, User, Kana, Readings, PreFilter, PostFilter, Pack, PackClasses, SegCosts, KanaText, KanaFallback };

// A *.tsv file of a dictionary folder.
struct File {
    int folder = 0;     // index of the folder in load order
    std::string name;   // the folder joined with the file name
    std::string text;
    FileLayer layer = FileLayer::Base;  // set by the load from the header
    bool user = false;                  // the user dictionary file of the load
    // text holds only the head of a column file, through the line that makes it one;
    // the load reads the rest when it parses the file.
    bool head = false;
    bool memory = false;
    bool strict = true;  // the policy of an accepted user source
    bool strictOverride = false;  // a per-call policy, rather than an inherited one
};

namespace internal {

// The layer of the header of text; Base without a "#!" first line, false for a "#!"
// first line that is not a header.
bool ReadLayer(std::string_view text, FileLayer& layer);
// text with the content of its "#!" first line removed, so that line numbers stay.
std::string_view WithoutHeader(std::string_view text HDTRANS_LIFETIMEBOUND);

}  // namespace internal

enum class LoadErrorKind : uint8_t {
    Folder,      // the folder cannot be listed
    Read,        // the file cannot be read
    Tsv,         // a malformed line or header of a column file (tsv says which)
    UnknownPos,  // a line skipped for a pos that is neither a part code nor a known tag
    MarkerClass, // a line loaded whose marker family cannot be expanded: it does not end the target, fit its
                 // part code (MarkerClassError) or stand in the marker tables
    Plain,       // a line of a plain dictionary or sense table that does not compile
    Header,      // a "#!" first line that is not a header or a layer the file cannot have
    MissingRuleBodies,  // rows name local rules and no row carries a body (an older dictionary)
    NegationEnding,     // a line loaded whose 지 않 negation fits no class of its key (NegationEndingError)
    VerbNoun,    // a line loaded whose noun target is a 하다 verb made a noun (VerbNounError)
    UserRow,     // a bad user dictionary row skipped in non-strict mode
    OptionalSource,  // a missing explicit source, or an unreadable unclassified header probe
    JapaneseTarget,  // a line loaded whose target holds kana or kanji (JapaneseTargetError)
};

// Whether an error of kind fails the load of its file; the other kinds list lines of a
// load that takes place.
constexpr bool FailsLoad(LoadErrorKind kind) {
    return kind != LoadErrorKind::UnknownPos && kind != LoadErrorKind::MarkerClass &&
           kind != LoadErrorKind::MissingRuleBodies && kind != LoadErrorKind::NegationEnding &&
           kind != LoadErrorKind::VerbNoun && kind != LoadErrorKind::UserRow &&
           kind != LoadErrorKind::OptionalSource && kind != LoadErrorKind::JapaneseTarget;
}

struct LoadError {
    std::string file;
    LoadErrorKind kind = LoadErrorKind::Read;
    int line = 0;  // 1-based; 0 for the whole file
    TsvErrorKind tsv = TsvErrorKind::Read;
    std::string message;  // why a Plain or Header line fails
};

using KeySet = std::unordered_set<std::string, StringHash, std::equal_to<>>;

// Decides per entry whether a lookup leaves out a plain or name-layer entry.
struct SkipFunc {
    bool (*fn)(const void* context, const UserEntry& e) = nullptr;
    const void* context = nullptr;
    bool operator()(const UserEntry& e) const { return fn && fn(context, e); }
};

struct LookupMemo;

// What a lookup depends on besides the snapshot.
struct LookupContext {
    const UserText* plain = nullptr;  // plain-dictionary entries; null for none
    // More user-dictionary records, matched after the snapshot's own; null for none.
    const Dict* user = nullptr;
    Strategy strategy = Strategy::LongestMatch;
    // Base and user records with this dict code are preferred; empty for none.
    std::string_view priorDict;
    // Name-layer keys confirmed for the text: their name senses take part.
    const KeySet* confirmed = nullptr;
    // The surfaces the document shows to be names (pipeline::LineContext::named): a person name
    // among them keeps its name against the packs' sense rows. Null without a document.
    const KeySet* named = nullptr;
    // Respelled place keys that the text shows to be persons: their senses of the
    // person spelling's sound take it.
    const KeySet* persons = nullptr;
    // Name-layer keys a cue in the line or its document shows to be persons' names
    // (names::NameCues): the constraint rules read them as the name, and the person senses
    // of a hiragana key take part where no dictionary word has the key.
    const KeySet* cued = nullptr;
    // The text that follows the looked-up text in the line, where a token ends it (the marks
    // after a title); empty for none.
    std::string_view after;
    // The text of the looked-up text's token before it, where the lookup starts inside a token; empty for none.
    std::string_view before;
    // The readings ruby gives in the line: where rows of a base have that reading, those known to have another are
    // not taken; a row without a reading always is.
    const RubyReadings* read = nullptr;
    // The rubies that read a verb or an adjective in い, or null.
    const StemReadings* stems = nullptr;
    // The bases of one kanji that ruby reads as words of their own (鎧《よろい》), or null.
    const std::set<std::string, std::less<>>* rubyWords = nullptr;
    SkipFunc skip;
    // Remembers the base and user records of lookups; null for none. The lookups that share it run on one thread,
    // over one snapshot, with the same user, priorDict, persons and read.
    LookupMemo* memo = nullptr;
};

// One result of a lookup. The views point into the looked-up text, the snapshot or
// the plain entries.
struct Candidate {
    std::string_view source;  // the matched key; empty for the D/I/V sentinel queries
    std::string_view target;
    const Codes* codes = nullptr;
    RuleNumber rule = 0;
    int32_t id = 0;  // the record's id; 0 for user-dictionary records and entries
    // The plain or name-layer entry the candidate was built from; null for base and
    // user-dictionary records.
    const UserEntry* user = nullptr;
};

// The base and user records of the texts looked up last, by the bytes of the text: the stages of a line and the word
// search look the same rest of a token up again and again.
struct LookupMemo {
    static constexpr std::size_t kLongest = 96;  // bytes of the longest text kept
    struct Slot {
        bool set = false;
        LookupMode mode = LookupMode::General;
        int count = 0;
        std::string text;
        std::vector<Candidate> list;  // of each source only whether it is null and its size hold
    };
    std::array<Slot, 64> slots;
    Slot& At(std::string_view text, LookupMode mode) {
        return slots[(std::hash<std::string_view>{}(text) + static_cast<std::size_t>(mode)) % slots.size()];
    }
};

struct Candidates {
    Candidates() = default;
    Candidates(Candidates&&) = default;
    Candidates& operator=(Candidates&&) = default;
    Candidates(const Candidates&) = delete;
    Candidates& operator=(const Candidates&) = delete;

    std::vector<Candidate> list;
    // The candidate count: user-dictionary matches plus accepted records, plus the
    // plain and name entries taken, minus the candidates they dropped.
    int count = 0;
    // The name-layer entries of the lookup, which list points to.
    std::vector<UserEntry> names;
};

class Snapshot;

struct LoadResult {
    // Null when a file could not be read or a strict parse failed.
    std::shared_ptr<const Snapshot> snapshot;
    // File errors and row diagnostics; FailsLoad distinguishes them.
    std::vector<LoadError> errors;
    std::vector<LoadFileInfo> info{};
};

// Lists the *.tsv files of the folders in order, those of each folder in name order,
// and reads them, then the user dictionary file userFile (none when empty or missing).
// A first entry ending in .hdsnap loads a compiled snapshot without a cache. With no
// other entries, its embedded plain files are used. Otherwise, the entries supply the
// current plain files instead of the embedded ones. A column userFile fails such a load.
LoadResult LoadFolders(const std::vector<std::string>& folders, std::string_view cacheDir = {}, bool verify = false,
                       bool cacheWrite = true, std::string_view userFile = {}, bool strictUser = true, const File* memory = nullptr);
// Loads explicit user files in order.
LoadResult LoadFolders(const std::vector<std::string>& folders, std::string_view cacheDir, bool verify,
                       bool cacheWrite, const std::vector<std::string>& userFiles, bool strictUser = true, const File* memory = nullptr);
// Loads the editable files without reading or writing a cache.
LoadResult LoadFoldersTsv(const std::vector<std::string>& folders, std::string_view userFile = {}, bool strictUser = true, const File* memory = nullptr);
LoadResult LoadFoldersTsv(const std::vector<std::string>& folders, const std::vector<std::string>& userFiles,
                          bool strictUser = true, const File* memory = nullptr);
// Finishes a new column-only snapshot with the folders' current noncolumn files and a
// plain userFile.
LoadResult LoadPlainFolders(std::shared_ptr<Snapshot> snapshot, const std::vector<std::string>& folders,
                           std::vector<LoadError> errors, const std::vector<std::string>& userFiles,
                           bool strictUser = true, const File* memory = nullptr);
// Finishes a new column-only snapshot with ordered plain files and external user files.
LoadResult LoadPlainFiles(std::shared_ptr<Snapshot> snapshot, std::vector<File> files, std::size_t folders,
                         std::vector<LoadError> errors, const std::vector<std::string>& userFiles,
                         bool strictUser = true, const File* memory = nullptr);
// Compiles all dictionary files to a standalone resource; publishes only a fully
// validated file, which holds no MarkerClass line. Any build of the same engine data reads it (LoadFolders).
bool CompileSnapshot(const std::vector<std::string>& folders, std::string_view outPath);
// Loads files in load order.
LoadResult Load(std::vector<File> files, bool strictUser = true);

class Snapshot {
public:
    Snapshot(const Snapshot&) = delete;
    Snapshot& operator=(const Snapshot&) = delete;

    // Whether a column file was loaded.
    bool HasDictionary() const { return hasDictionary_; }
    const Dict& Base() const { return base_; }
    const Dict* User() const { return user_.Len() > 0 ? &user_ : nullptr; }
    const std::vector<userdict::SourceEntry>& MemoryUserEntries() const { return memoryUserEntries_; }
    const Dict* Names() const { return names_.Len() > 0 ? &names_ : nullptr; }
    // The files that are not column files, in load order.
    const std::vector<File>& PlainFiles() const { return plain_; }
    // The body of each local rule a dictionary row carries, by rule number; an entry is
    // empty for a number no row names. The engine assembles the rules program from these
    // and the global rules of the rule files.
    const std::vector<std::string>& RuleBodies() const { return ruleBodies_; }
    // The plain entries of the word pipeline: the builtin endings, then the entries
    // of the plain dictionaries.
    const UserText& Plain(bool extra = false) const { return *(extra ? rawExtraPlain_ : rawPlain_); }
    // The plain entries of the text path: the kana spellings, the builtin endings,
    // phrases and patterns, then the entries of the plain dictionaries.
    const UserText& TextPlain(bool extra = false) const { return *(extra ? textExtraPlain_ : textPlain_); }
    // The kana spellings read only in a line written in kana, or null for none. No other lookup returns them.
    const UserText* KanaText() const { return kanaText_.get(); }
    // The kana spellings read only over a defect of the reading without them (word::Analyze), or null for none.
    const UserText* KanaFallback() const { return kanaFallback_.get(); }
    // The shared dictionary data used to build document contexts.
    const pipeline::DocumentData& DocumentData() const;
    // The builtin sense table.
    const userdict::SenseTable& Senses() const { return senses_; }
    // The pack rows of the folders' pack files (pack.h), empty without any.
    const PackTable& Packs() const { return packs_; }
    // The edge costs of the segmentation lattice (seg_costs.h); not loaded without a seg-costs file.
    const SegCosts& SegCostTable() const { return segCosts_; }
    // The marker families that the conjugating plain entries and senses use beyond
    // the static ones.
    const userdict::Families& GeneratedFamilies() const { return families_; }
    // The marker families of the output lookups and the conjugating targets of the text
    // path. Appended to under the families' own lock, so a const snapshot hands them out.
    output::Families& OutputFamilies() const { return outputFamilies_; }
    // The name keys Load dropped, per file.
    const std::vector<std::string>& Warnings() const { return warnings_; }

    // Every candidate whose key is a prefix of text and the candidate count, from the
    // base and user dictionaries and the plain and name entries of ctx.
    //
    // Mode General returns all candidates with tags other than S/T/U/V in one list:
    // user-dictionary matches, then the prior-dictionary buckets in tag order, merged
    // with the ordinary buckets by ascending tag and, within a tag, longer source
    // first. The other modes return only the U, T, S or V bucket; when it is empty,
    // the prior-dictionary bucket of that tag, else the user-dictionary matches. With
    // empty text modes 1..3 query "D", "I", "V".
    //
    // Plain entries whose key prefixes text are placed among those candidates by
    // ctx.strategy, and base candidates with the key and class digit of such an entry
    // are dropped. Name-layer senses that take part are placed like plain entries.
    // Place senses of a key the name layer respells take its Korean, or the person
    // spelling for the keys of ctx.persons.
    Candidates GetWordInfo(std::string_view text HDTRANS_LIFETIMEBOUND, LookupMode mode, const LookupContext& ctx) const;

    // The records of the base dictionary stored under exactly key, in order, with key
    // as their source. With an empty key, modes 1..3 query "D", "I", "V".
    std::vector<Candidate> RetrieveRecords(std::string_view key HDTRANS_LIFETIMEBOUND, LookupMode mode) const;

    // How the rows of base and of its keys that go on in the kana after it are read by the ruby r, with after the
    // text after the base.
    enum class RubyRows {
        None,     // no row, or none the ruby decides between
        Same,     // rows with that reading, and none known to have another
        Picked,   // rows with that reading, and rows known to have another
        Piece,    // that reading alone inside a compound
        Several,  // rows of several senses, none with a reading
        Other     // rows known to have another reading alone
    };
    RubyRows ReadRows(const RubyReading& r, std::string_view after, bool& rare) const;
    // Whether a row of base other than a verb or an adjective in い has that reading.
    bool NounReadAs(std::string_view base, std::string_view reading) const { return FilterOf(base, reading, 0, false).Selects(); }
    // Whether ko is the Korean of the base of r only under another reading.
    bool ReadOtherwise(const RubyReading& r, std::string_view ko) const;

    // Whether the ruby over the stem of source, which starts text, chooses between verbs or adjectives in い of it: rows
    // has the rows of source it leaves. Without rows only the answer is given.
    bool StemRows(std::string_view reading, std::string_view text, std::string_view source, std::vector<Record>* rows) const;
    // The reading stems gives source where text starts with it; empty for none.
    static std::string StemReadingOver(const StemReadings& stems, std::string_view text, std::string_view source);

    // The name-layer records of key, whether or not the key takes part in lookups.
    std::vector<Record> NameRecords(std::string_view key) const;
    // Whether the name layer has a person record (sem QPN) under key.
    bool NamePerson(std::string_view key) const;
    // Whether a key of the name layer that is a prefix of text, of least bytes or more, has a person record: one
    // walk of the keys in place of a look-up for every length.
    bool NamePersonPrefix(std::string_view text, std::size_t least) const;
    // No key of the name layer has more characters than this.
    std::size_t LongestNameKey() const { return names_.LongestKey(); }
    // The surname and the given name of the first person row of the name layer for key in two Hangul words (折口信夫
    // 오리구치, 시노부), empty for none.
    std::pair<std::string_view, std::string_view> FullName(std::string_view key) const;
    // FullName, but of the row that reads the two parts so where key has more than one (中村仁 나카무라 진, 나카무라 히토시).
    std::pair<std::string_view, std::string_view> FullNameOfParts(std::string_view key, std::string_view surname, std::string_view given) const;
    // The same with the parts read by their own first rows of persons, else of proper nouns, and by their sound in kana.
    std::pair<std::string_view, std::string_view> FullNameOfParts(std::string_view key) const;
    // Whether the two words of FullName(key) read another cut of key than the one before byte at, by the rows of the parts
    // (堀末治 호리 스에지: 堀|末治, not 堀末|治).
    bool CutElsewhere(std::string_view key, std::size_t at) const;
    // The Korean row of the full name key, each of its two words in kanji spelled as the row of that part alone that
    // writes the same kana (text::SameKana; 大谷光瑞 오타니 고즈이: 오오타니 코즈이); row itself where it is not two words.
    std::string SpelledByParts(std::string_view key, std::string_view row) const;
    // The Korean that the dictionaries give the full name key: of the first row of the base dictionary that a lookup gives,
    // else of FullName; empty for none and where that row is a surname or a given name (森一郎 신이치로).
    std::string FullNameRow(std::string_view key) const;
    // Whether key is a word of the base or the user's dictionary by a sense that a lookup gives (codes.h: SourceOnly).
    bool UsedWord(std::string_view key) const;
    // The byte length of the honorific or title that text starts with, as it follows a name: the longest of the members of
    // name.title-after (さん, 選手) and name.rank-after (警部) and the nouns of a job or a rank of the base dictionary of two
    // kanji or more (社長, 大臣, 助教授); 0 for none.
    std::size_t NameTitle(std::string_view text) const;
    // The byte length of the honorific, title, particle or other follower of a name after the full name s[:n] standing whole in
    // s, where no kanji ends before (the text before s in its token), and 0 where a mark, nothing or another word follows; none
    // for another key and where s[:n] may be no name or a part of a longer one.
    std::optional<std::size_t> FullNameClose(std::string_view s, std::size_t n, std::string_view before) const;
    // In order of first occurrence, the respelled place keys in text that have a
    // person spelling of the same sound (霧島: 기리시마 as a place, 키리시마 as a person).
    std::vector<std::string> PersonPlaceKeys(std::string_view text) const;
    // Whether the person spelling of such a key has another initial than the place's: another reading (카마타 and
    // 가마타), not another spelling of one (고죠 and 고조).
    bool PersonReadsOtherwise(std::string_view key) const;
    // The fan reading of the katakana key when the name layer has key as a person
    // written with that sound; empty otherwise.
    std::string NameReading(std::string_view key) const;
    // NameReading, when the base dictionary reads key no other way; empty otherwise.
    std::string PersonName(std::string_view key) const;
    // Whether a cue in the text may confirm key as a person's name and the name layer
    // has a person sense of it.
    bool PersonCueKey(std::string_view key) const;
    // The byte lengths of the name-layer keys that start text and have a person sense, shortest
    // first: one that sounds like the kana of a kana key, or one spelled as a Japanese reading
    // (text::JapaneseSpelling: one name, no space) of another key.
    std::vector<std::size_t> PersonKeysAt(std::string_view text) const;
    // The byte length of the longest base or user dictionary key that starts text, 0 for none.
    std::size_t WordAt(std::string_view text) const;
    // Whether GetWordInfo of text may give a candidate whose source is longer than past bytes: a
    // key of the base, user or name dictionaries or of the plain entries of ctx that starts text is.
    bool KeyPast(std::string_view text, std::size_t past, const LookupContext& ctx) const;
    // No source of a candidate of GetWordInfo with ctx and no key of NameRecords has more characters than this.
    std::size_t LongestKey(const LookupContext& ctx) const;
    // Whether key is a key of the base or user dictionary.
    bool DictionaryWord(std::string_view key) const { return BaseWord(key); }
    // The byte length of the longest name-layer work title (QWK) that starts text and takes part
    // in lookups without a cue, 0 for none.
    std::size_t TitleAt(std::string_view text) const;

    // Bytes held by the snapshot, the texts of the plain files included.
    std::size_t MemoryBytes() const;
    bool Mapped() const;
    bool Healthy() const;
    // The editable-file generation used when a mapped resource fails validation.
    std::shared_ptr<const Snapshot> Fallback() const;

private:
    friend LoadResult Load(std::vector<File> files, bool strictUser);
    friend struct SnapshotLoader;
    friend struct SnapshotStorage;

    // The Korean a name-layer sense with the flag replace gives its key, and which
    // base senses of the key take it: with sameSound, its place-name senses (QCT or
    // QNN) of the same sound; with allPlaces every place-name sense; with allNouns
    // every noun sense. person is the spelling of a person sense of the key that
    // differs from ko in spelling only, empty for none.
    struct Respelling {
        enum class Mode : uint8_t { SameSound, AllPlaces, AllNouns };
        std::string ko;
        std::string person;
        Mode mode = Mode::AllNouns;
    };

    Snapshot() = default;

    // The base and user records that prefix text, in order, and how many were found.
    void BaseCandidates(std::string_view text, LookupMode mode, const LookupContext& ctx, std::vector<Candidate>& list,
                        int& found) const;
    // each(k, source, take) gives take the rows of key k (lookup_impl.h).
    template <class Each>
    void BaseCandidatesOf(std::string_view text, LookupMode mode, const LookupContext& ctx, std::vector<Candidate>& list,
                          int& found, const Each& each) const;
    // BaseCandidates for a line with ctx.read.
    void BaseCandidatesRead(std::string_view text, LookupMode mode, const LookupContext& ctx, std::vector<Candidate>& list,
                            int& found) const;
    Candidates GetWordInfoImpl(std::string_view text HDTRANS_LIFETIMEBOUND, LookupMode mode, const LookupContext& ctx) const;
    std::vector<Candidate> RetrieveRecordsImpl(std::string_view key HDTRANS_LIFETIMEBOUND, LookupMode mode) const;
    const Respelling* Place(std::string_view key) const;
    std::string_view Respelled(const Respelling* sp, const KeySet* persons, std::string_view key, const Record& r) const;
    void NameEntries(std::string_view text, LookupMode mode, const LookupContext& ctx,
                     const std::vector<const UserEntry*>& owned, std::vector<UserEntry>& out) const;
    bool StrongName(std::string_view s, std::size_t n, std::optional<std::size_t> close = std::nullopt) const;
    bool SaysWords(std::string_view key, std::string_view first, std::string_view second) const;
    // The surname and the given name that the Korean row of key writes, empty for a row that writes none.
    std::pair<std::string_view, std::string_view> NameWords(std::string_view key, std::string_view row) const;
    bool TitleBorderUnsure(std::string_view s, std::size_t n, std::size_t close) const;
    bool GivenGoesOn(std::string_view s, std::size_t n, std::size_t close, bool whole) const;
    bool KanaWord(std::string_view s, std::size_t n, std::size_t close) const;
    // Whether the base dictionary or the name layer has a row of word with the grammar code gram: Wa a surname, Wb a given
    // name.
    bool NamePart(std::string_view word, std::string_view gram) const;
    // The rows of one key that ruby chooses among: those with a reading but the verbs and
    // adjectives in い of the base itself.
    struct ReadingFilter {
        std::vector<int32_t> same, other;  // ids of the rows with the ruby's reading and with another
        std::vector<Record> rubyOnly;      // rows with the flag ruby and its reading
        bool words = false;                // other holds more than rows for a kanji inside a compound
        std::vector<int32_t> pieces;       // ids of the rows for a kanji inside a compound with the reading
        bool Selects() const { return !same.empty() || !rubyOnly.empty(); }
    };
    ReadingFilter FilterOf(std::string_view key, std::string_view reading, char32_t next, bool longer) const;
    // The ruby whose base starts source with kana alone after it; null for none.
    static const RubyReading* RubyOver(const RubyReadings& rubies, std::string_view source);
    // The rows of key k, source, that the ruby in the line leaves where text starts with it; false where it
    // chooses none.
    bool ReadBy(const RubyReadings& rubies, std::string_view text, std::string_view source, int k,
                std::vector<Record>& rows) const;

    bool KanaWords(std::string_view key) const;
    bool KanaTitle(std::string_view s, std::size_t n, std::string_view after, int k) const;
    int MarkedKey(std::string_view key, std::string_view after) const;
    bool TitleKey(std::string_view key) const;
    bool AddressedName(std::string_view s, std::size_t n) const;
    enum class LoneKind { None, Noun, Person };
    LoneKind LoneKanjiName(std::string_view s, std::size_t n, std::string_view before) const;
    bool OldForm(std::string_view key) const;
    bool CuedKey(std::string_view key) const;
    bool PhraseKey(std::string_view key) const;
    bool BaseWord(std::string_view key) const;
    bool CountedKey(std::string_view key) const;

    std::shared_ptr<internal::SnapshotFile> backing_;
    bool hasDictionary_ = false;
    std::shared_ptr<const CodeTable> columnCodes_;
    CodeTable codes_;
    Dict base_;
    Dict user_;
    Dict names_;
    std::unordered_map<std::string, Respelling, StringHash, std::equal_to<>> places_;
    std::vector<std::string> warnings_;
    std::vector<File> plain_;
    std::vector<LoadFileInfo> sourceInfo_;
    std::vector<userdict::SourceEntry> memoryUserEntries_;
    std::vector<std::string> ruleBodies_;
    userdict::Families families_;
    mutable output::Families outputFamilies_;
    std::unique_ptr<const UserText> rawPlain_, textPlain_, rawExtraPlain_, textExtraPlain_, kanaText_, kanaFallback_;
    userdict::SenseTable senses_;
    PackTable packs_;
    SegCosts segCosts_;
    mutable std::once_flag documentOnce_;
    mutable std::shared_ptr<const pipeline::DocumentData> documentData_;
};

}  // namespace hdTrans::dict
