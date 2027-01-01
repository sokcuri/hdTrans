// UTF-8 CLI. The whole input is one session unless --each, --raw or --documents is given.
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "core/config/config.h"
#include "core/config/cache.h"
#include "core/engine.h"
#include "core/dict/folders.h"
#include "core/dict/pack.h"
#include "core/dict/runes.h"
#include "core/dict/snapshot_file.h"
#include "core/engine/driver.h"
#include "core/register/retrofit.h"
#include "core/engine/rules.h"
#include "core/engine/user_watch.h"
#include "core/engine/load_info.h"
#include "frontend/load_info.h"
#include "core/output/families.h"
#include "core/word/analyze.h"
#include "core/word/constructions.h"
#include "core/word/select.h"
#include "stage_records.h"
#include "trace_json.h"
#include "version_text.h"
#include "frontend/dictionary_version.h"
#include "frontend/eztrans_registry.h"

namespace {

namespace stagerecords = hdTrans::cli::stagerecords;

std::vector<std::string> SplitComma(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t comma = s.find(',', start);
        out.push_back(s.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (comma == std::string::npos) return out;
        start = comma + 1;
    }
}

// The folder of the running executable in UTF-8; empty when unknown.
std::string ExecutableDir() {
    std::filesystem::path exe;
#ifdef _WIN32
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n == 0) return {};
        if (n < path.size()) {
            path.resize(n);
            break;
        }
        path.resize(path.size() * 2);
    }
    exe = path;
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string path(size, '\0');
    if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
    exe = path.c_str();
#else
    std::error_code readError;
    exe = std::filesystem::read_symlink("/proc/self/exe", readError);
    if (readError) return {};
#endif
    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::canonical(exe, ec);
    const std::u8string dir = (ec ? exe : canonical).parent_path().u8string();
    return std::string(reinterpret_cast<const char*>(dir.data()), dir.size());
}

void Usage(std::FILE* file) {
    std::fprintf(file, "hdTrans v%s\n", hdTrans::cli::VersionText());
    std::fputs("Author: Sokcuri (https://sokcuri.neko.kr/)\n\n"
               "usage: hdtrans [options] [text]\n"
               "  --in FILE, --file FILE  read UTF-8 input (default: stdin)\n"
               "  --out FILE             write UTF-8 output (default: stdout)\n"
               "  --json                 return text, choices and logs as JSON\n"
               "  --why                  write selection and filter logs to stderr\n"
               "  --trace FILE           write every candidate of every word to FILE\n"
               "  --version              load dictionaries and show engine, runtime and dictionary versions\n"
               "  --verbose              write loaded dictionary information to stderr (except with --version)\n"
               "  --help                 show this help\n"
               "  --config FILE          settings file\n"
               "  --dicts DIR,...        dictionary paths in load order\n"
               "  --userdict PATH        user dictionary file or folder (repeatable)\n"
               "  --ehnd DIR             opt-in Ehnd folder\n"
               "  --each, --raw          each line on its own (as text hooks send it), or word-pipeline-only lines\n"
               "  --speech LEVEL         strict (default): keep -다 but where the Japanese marks casual speech;\n"
               "                         soft: 해체 in 「」 and on bare lines that read as speech\n"
               "  --speech-levels MODE   auto (default): dialogue lines take the speech level of spec/register.md;\n"
               "                         keep: the translation's own levels\n"
               "  --speech-report FILE   the lines the speech levels changed (TSV: line, rule, cue, source, before, after)\n"
               "  --wrapped              input lines break mid-sentence (captions, hooked text); the line count is kept\n"
               "  --context FILE         UTF-8 lines read before the input as context, not output\n"
               "  --names FILE           names of the input document: JA<TAB>KO[<TAB>KIND[<TAB>hon]] per line\n"
               "  --propose-names        print the names the input document shows, in the --names format\n"
               "  --no-predicate-variants  keep kanji spellings of grammatical words as written (様 after a predicate)\n"
               "  --reference, --misread, --no-cg, --cg-learned, --select-shadow\n"
               "  --verify-dicts, --compile-dicts, --compile-snapshot FILE, --no-cache\n"
               "  --stages DIR, --rule-counts FILE, --dump-rules FILE\n"
               "  --documents            each input line is a document of its own; \\n in it breaks its lines\n"
               "  --show-eztrans         (Windows) show the ezTrans XP folder that host tools read from the registry\n"
               "  --register-eztrans     (Windows) point it at this folder, saving the old value; --force replaces\n"
               "                         another engine\n"
               "  --unregister-eztrans   (Windows) restore the value saved by --register-eztrans\n"
               "Legacy single-hyphen options are also accepted, except --verbose. Use -- before literal text starting with '-'.\n", file);
}

std::FILE* OpenFile(const std::string& path, bool write) {
#ifdef _WIN32
    const std::u8string utf8(path.begin(), path.end());
    return _wfopen(std::filesystem::path(utf8).c_str(), write ? L"wb" : L"rb");
#else
    return std::fopen(path.c_str(), write ? "wb" : "rb");
#endif
}

bool ReadAll(std::FILE* f, std::string& out) {
    char buf[1 << 16];
    for (;;) {
        const size_t n = std::fread(buf, 1, sizeof buf, f);
        out.append(buf, n);
        if (n < sizeof buf) return std::ferror(f) == 0;
    }
}

void WriteEscaped(std::FILE* out, std::string_view text) {
    for (char c : text) {
        switch (c) {
        case '\t': std::fputs("\\t", out); break;
        case '\n': std::fputs("\\n", out); break;
        case '\r': std::fputs("\\r", out); break;
        case '\\': std::fputs("\\\\", out); break;
        default: std::fputc(static_cast<unsigned char>(c), out); break;
        }
    }
}

void PrintEscaped(std::string_view text) { WriteEscaped(stderr, text); }

void WhyFilterLog(void*, std::string_view message) {
    std::fwrite(message.data(), 1, message.size(), stderr);
}

struct WhyContext {
    std::size_t lineBase = 0;
    std::size_t line = 1;
    // The candidate dump: every candidate of every word, with the one chosen. Each
    // line is line, chunk, sentence, token, start, surface, index, chosen, class
    // digit, part code, semantic codes, grammar codes, rule id, target.
    std::FILE* trace = nullptr;
};

void WhyLine(void* context, int line) {
    auto& why = *static_cast<WhyContext*>(context);
    why.line = why.lineBase + static_cast<std::size_t>(line) + 1;
    std::fprintf(stderr, "WHY-LINE\t%zu\n", why.line);
}

// The execution layer (docs/pipeline-layers.md) and the rule that made a choice.
std::string Decided(const hdTrans::word::Selection& s, bool ending) {
    using hdTrans::word::Provenance;
    switch (s.layer) {
    case Provenance::None: return "\t";
    case Provenance::Fixed: return "fixed\t";
    case Provenance::LocalRule: return std::string(ending ? "local-ending\t" : "local\t") + hdTrans::internal::RuleSource('L', s.id);
    case Provenance::GlobalRule: {
        std::string layer = "global-ending";
        if (!ending) {
            layer = "global-stem";
            for (const auto& g : hdTrans::internal::RulesProgram().globalRules) {
                if (g.prio == s.id && g.number > 0 && g.number < 1000) layer = "global-last";
            }
        }
        return layer + "\t" + hdTrans::internal::RuleSource('G', s.id);
    }
    case Provenance::Single:
    case Provenance::FirstXxx:
    case Provenance::Digit: return ending ? "ending-defaults\t" : "defaults\t";
    case Provenance::Sense:
    case Provenance::SenseDefault: return "senses\tsenses.tsv:" + std::to_string(s.id);
    case Provenance::Initial: return "rewrites\t";
    case Provenance::Rewrite: return "rewrites\t" + std::string(hdTrans::word::ConstructionId(s.id));
    case Provenance::Scorer: return "scorers\t";
    case Provenance::Misread: return "misread\t";
    case Provenance::Cg: return "cg-lite\t";
    case Provenance::Pack: return "packs\tpack:" + hdTrans::dict::PackRowById(s.id).id;
    }
    return "\t";
}

// The split of each Japanese token (docs: --why): token, who decided (search or lattice), the
// split taken with its cost and the cost terms of each word, and the best other split. Then the
// stretches the words leave with a defect.
void WhyAnalysis(void* context, int chunk, const hdTrans::tokenizer::Tokens&, const hdTrans::word::Analysis& analysis) {
    const auto& why = *static_cast<WhyContext*>(context);
    const auto print = [&](const char* name, const std::vector<std::string>& notes) {
        for (const std::string& note : notes) {
            std::fprintf(stderr, "%s\t%zu\t%d\t", name, why.line, chunk);
            std::fwrite(note.data(), 1, note.size(), stderr);
            std::fputc('\n', stderr);
        }
    };
    print("WHY-SPLIT", analysis.splits);
    print("WHY-DEFECT", analysis.defects);
}

// The kana no word reads that a sentence leaves out.
void WhyDropped(void* context, int chunk, int sentence, const std::vector<std::string>& runs) {
    for (const std::string& run : runs) {
        std::fprintf(stderr, "WHY-DROP\t%zu\t%d\t%d\t%s\n", static_cast<const WhyContext*>(context)->line, chunk, sentence, run.c_str());
    }
}

void WhyResolved(void* context, int chunk, int sentence, const hdTrans::word::Chain& chain) {
    const auto& why = *static_cast<WhyContext*>(context);
    for (const hdTrans::word::Item* it = chain.head; it; it = it->next) {
        std::fprintf(stderr, "WHY\t%zu\t%d\t%d\t%d:%d\t", why.line, chunk, sentence, it->tokenIndex, it->start);
        PrintEscaped(it->group ? std::string_view(it->group->surface) : std::string_view{});
        std::fprintf(stderr, "\t%d\t%s\t%d\t", it->selected, hdTrans::word::ProvenanceName(it->choice.layer),
                     it->choice.id);
        PrintEscaped(it->EntryText(it->selected));
        std::fprintf(stderr, "\t%d\t%s\t%d\t%s\t%s", it->DirectIndex(),
                     hdTrans::word::ProvenanceName(it->directChoice.layer), it->directChoice.id,
                     Decided(it->choice, false).c_str(), Decided(it->directChoice, true).c_str());
        // The text of the chosen ending, which the rule checks need; empty without one.
        std::fputc('\t', stderr);
        if (const hdTrans::word::Group* ending = it->DirectGroup()) {
            if (const hdTrans::word::Entry* e = ending->At(it->DirectIndex())) PrintEscaped(e->dst);
        }
        std::fputc('\n', stderr);
        if (why.trace && it->group) {
            for (std::size_t c = 0; c < it->group->entries.size(); c++) {
                const hdTrans::word::Entry& e = *it->group->entries[c];
                std::fprintf(why.trace, "CAND\t%zu\t%d\t%d\t%d\t%d\t",
                             why.line, chunk, sentence, it->tokenIndex, it->start);
                WriteEscaped(why.trace, it->group->surface);
                std::fprintf(why.trace, "\t%zu\t%d\t%c\t", c,
                             static_cast<int>(c) == it->selected, e.cls ? e.cls : '-');
                WriteEscaped(why.trace, e.code);
                std::fputc('\t', why.trace);
                WriteEscaped(why.trace, e.attr);
                std::fputc('\t', why.trace);
                WriteEscaped(why.trace, e.gattr);
                std::fprintf(why.trace, "\t%d\t%s\t%s\n", e.ruleId,
                             e.fixed ? "fixed" : "", e.field.empty() ? "" : std::string(e.field).c_str());
            }
        }
        // The pack rows that decided a slot of the word: id, slot and target (docs/packs.md).
        for (const int row : it->packRows) {
            const hdTrans::dict::PackRowLabel label = hdTrans::dict::PackRowById(row);
            std::fprintf(stderr, "WHY-PACK\t%zu\t%d\t%d\t%d:%d\t", why.line, chunk, sentence, it->tokenIndex, it->start);
            PrintEscaped(it->group ? std::string_view(it->group->surface) : std::string_view{});
            std::fputc('\t', stderr);
            PrintEscaped(label.id);
            std::fprintf(stderr, "\t%s\t", label.slot.c_str());
            PrintEscaped(label.target);
            std::fputc('\n', stderr);
        }
        for (const hdTrans::word::ShadowChoice& shadow : it->shadowChoices) {
            std::fprintf(stderr, "SHADOW\t%zu\t%d\t%d\t%d:%d\t", why.line, chunk, sentence, it->tokenIndex,
                         it->start);
            PrintEscaped(shadow.scorer ? shadow.scorer : "");
            std::fprintf(stderr, "\t%d\t%d\t%d\t%d\t%d\t%d\t", shadow.from, shadow.candidate,
                         shadow.currentScore, shadow.score, shadow.eligible ? 1 : 0, shadow.winner ? 1 : 0);
            PrintEscaped(shadow.target);
            std::fputc('\n', stderr);
        }
    }
}

bool WriteText(const std::string& path, const std::string& text) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    return std::fclose(f) == 0 && ok;
}

bool WriteRuleCounts(const std::string& path, const hdTrans::rules::Program& program,
                     const hdTrans::rules::Tally& tally) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fputs("kind\tindex\tpumsa\tnumber\tugan\truns\tfires\n", f);
    for (std::size_t i = 0; i < tally.localRuns.size(); i++) {
        std::fprintf(f, "L\t%zu\t\t\t\t%llu\t%llu\n", i, static_cast<unsigned long long>(tally.localRuns[i]),
                     static_cast<unsigned long long>(tally.localFires[i]));
    }
    for (std::size_t i = 0; i < tally.globalRuns.size(); i++) {
        const hdTrans::rules::GlobalRule& r = program.globalRules[i];
        std::fprintf(f, "G\t%d\t%c\t%d\t%d\t%llu\t%llu\n", r.prio, static_cast<char>(r.pumsa), r.number,
                     r.uganRule ? 1 : 0, static_cast<unsigned long long>(tally.globalRuns[i]),
                     static_cast<unsigned long long>(tally.globalFires[i]));
    }
    for (std::size_t i = 0; i < tally.constructionRuns.size(); i++) {
        const std::string_view id = hdTrans::word::ConstructionId(static_cast<int>(i));
        std::fprintf(f, "cx\t%.*s\t\t\t\t%llu\t%llu\n", static_cast<int>(id.size()), id.data(),
                     static_cast<unsigned long long>(tally.constructionRuns[i]),
                     static_cast<unsigned long long>(tally.constructionFires[i]));
    }
    return std::fclose(f) == 0;
}

// --show-eztrans, --register-eztrans, --unregister-eztrans: the ezTrans XP location host tools read.
int EzTransCommand(const std::string& command, bool force) {
#ifndef _WIN32
    (void)force;
    std::fprintf(stderr, "hdtrans: -%s is available on Windows only\n", command.c_str());
    return 2;
#else
    namespace frontend = hdTrans::frontend;
    using frontend::EzTransResult;
    using frontend::EzTransTarget;
    const std::string self = ExecutableDir();
    if (self.empty()) {
        std::fputs("hdtrans: cannot find the program folder\n", stderr);
        return 1;
    }
    frontend::EzTransState state;
    std::string error;
    if (!frontend::ReadEzTransState(state, error)) {
        std::fprintf(stderr, "hdtrans: cannot read the registry: %s\n", error.c_str());
        return 1;
    }
    const bool engineAtFilePath = state.filePath && frontend::FolderHasEngine(*state.filePath);
    if (command == "-show-eztrans") {
        const char* kind = "not set";
        switch (frontend::ClassifyFilePath(state, self, engineAtFilePath)) {
        case EzTransTarget::kNone: break;
        case EzTransTarget::kSelf: kind = "this hdTrans folder"; break;
        case EzTransTarget::kOurs: kind = "an earlier hdTrans registration"; break;
        case EzTransTarget::kMissing: kind = "no J2KEngine.dll there"; break;
        case EzTransTarget::kEngine: kind = "another engine"; break;
        }
        std::printf("HKEY_CURRENT_USER\\Software\\ChangShin\\ezTrans FilePath: %s (%s)\n",
                    state.filePath ? state.filePath->c_str() : "", kind);
        if (state.registered) {
            std::printf("restored by --unregister-eztrans: %s\n",
                        state.previous ? state.previous->c_str() : "(no value)");
        }
        return 0;
    }
    const bool registering = command == "-register-eztrans";
    const auto change = registering
        ? frontend::PlanRegister(state, self, frontend::FolderHasEngine(self), engineAtFilePath, force)
        : frontend::PlanUnregister(state, force);
    switch (change.result) {
    case EzTransResult::kChanged:
        break;
    case EzTransResult::kUnchanged:
        std::printf("FilePath already names %s\n", self.c_str());
        return 0;
    case EzTransResult::kNoEngine:
        std::fprintf(stderr, "hdtrans: J2KEngine.dll is not in %s\n", self.c_str());
        return 1;
    case EzTransResult::kOtherEngine:
        std::fprintf(stderr, "hdtrans: FilePath names another engine: %s\n"
                             "hdtrans: add --force to replace it; --unregister-eztrans restores it\n",
                     state.filePath->c_str());
        return 1;
    case EzTransResult::kNotRegistered:
        std::fputs("hdtrans: no value saved by --register-eztrans; FilePath is left as is\n", stderr);
        return 1;
    case EzTransResult::kModified:
        std::fprintf(stderr, "hdtrans: FilePath was changed after --register-eztrans: %s\n"
                             "hdtrans: add --force to restore the saved value anyway\n",
                     state.filePath ? state.filePath->c_str() : "(no value)");
        return 1;
    }
    if (!frontend::WriteEzTransState(state, change.after, error)) {
        std::fprintf(stderr, "hdtrans: cannot write the registry: %s\n", error.c_str());
        return 1;
    }
    if (registering) {
        std::printf("FilePath: %s\n", self.c_str());
        for (const unsigned char c : self) {
            if (c < 0x80) continue;
            std::fputs("hdtrans: warning: tools that read the path in the ANSI code page may not open a "
                       "non-English folder name\n", stderr);
            break;
        }
    } else {
        std::printf("FilePath: %s\n", change.after.filePath ? change.after.filePath->c_str() : "(removed)");
    }
    return 0;
#endif
}

}  // namespace

namespace {

int RunMain(int argc, char** argv) {
#ifdef _WIN32
    // The output bytes are the same on every platform: no text-mode CRLF translation.
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
    std::optional<std::string> dictsArg, snapshotOut;
    std::optional<std::vector<std::string>> userPathsArg;
    std::optional<std::string> ehndArg, configArg;
    std::string inPath, outPath, argumentText;
    bool hasText = false;
    bool json = false;
    bool version = false;
    bool verbose = false;
    bool literal = false;
    std::string ruleCountsPath;
    std::string dumpRulesPath;
    const char* dump = std::getenv("HDTRANS_DRIVER_DUMP");
    std::string stagesDir = dump ? dump : "";
    bool raw = false;
    bool each = false;
    bool documents = false;
    bool why = false;
    std::string tracePath;
    bool selectShadow = false;
    bool misread = false;
    std::optional<std::string> speechArg;
    std::optional<std::string> speechLevelsArg;
    std::string speechReportPath;
    bool wrapped = false;
    std::string contextPath;
    std::string namesPath;
    bool proposeNames = false;
    bool noCg = false;
    bool noPredicateVariants = false;
    bool cgLearned = false;
    bool reference = false;
    bool verifyDicts = false;
    bool compileDicts = false;
    bool noCache = false;
    std::string ezTransCommand;
    bool force = false;
    for (int i = 1; i < argc; i++) {
        std::string option = argv[i];
        if (!literal && option == "--") {
            literal = true;
            continue;
        }
        if (literal || option.empty() || option.front() != '-') {
            if (hasText) argumentText += ' ';
            argumentText += option;
            hasText = true;
            continue;
        }
        std::optional<std::string> value;
        if (option.starts_with("--")) {
            const auto equal = option.find('=');
            if (equal != std::string::npos) {
                value = option.substr(equal + 1);
                option.resize(equal);
            }
            option.erase(0, 1);
        }
        if (option == "-file" || option == "-i") option = "-in";
        if (option == "-o") option = "-out";
        if (option == "-v") option = "-version";
        if (option == "-h") option = "-help";
        const bool takesValue = option == "-dicts" || option == "-config" || option == "-userdict"
            || option == "-in" || option == "-out" || option == "-ehnd" || option == "-stages"
            || option == "-rule-counts" || option == "-compile-snapshot" || option == "-trace"
            || option == "-dump-rules" || option == "-speech" || option == "-context"
            || option == "-speech-levels" || option == "-speech-report" || option == "-names";
        if (takesValue && !value) {
            if (i + 1 == argc) {
                std::fprintf(stderr, "hdtrans: %s requires a value\n", argv[i]);
                return 2;
            }
            value = argv[++i];
        } else if (!takesValue && value) {
            std::fprintf(stderr, "hdtrans: %s does not take a value\n", option.c_str());
            return 2;
        }
        if (option == "-help") { Usage(stdout); return 0; }
        else if (option == "-version") version = true;
        else if (option == "-verbose" && std::string_view(argv[i]) == "--verbose") verbose = true;
        else if (option == "-json") json = true;
        else if (option == "-dicts") dictsArg = *value;
        else if (option == "-config") configArg = *value;
        else if (option == "-userdict") {
            if (!userPathsArg) userPathsArg.emplace();
            userPathsArg->push_back(*value);
        }
        else if (option == "-in") inPath = *value;
        else if (option == "-out") outPath = *value;
        else if (option == "-ehnd") ehndArg = *value;
        else if (option == "-stages") stagesDir = *value;
        else if (option == "-rule-counts") ruleCountsPath = *value;
        else if (option == "-dump-rules") dumpRulesPath = *value;
        else if (option == "-raw") raw = true;
        else if (option == "-each") each = true;
        else if (option == "-documents") documents = true;
        else if (option == "-reference") reference = true;
        else if (option == "-verify-dicts") verifyDicts = true;
        else if (option == "-compile-dicts") compileDicts = true;
        else if (option == "-compile-snapshot") snapshotOut = *value;
        else if (option == "-no-cache") noCache = true;
        else if (option == "-why") why = true;
        else if (option == "-trace") tracePath = *value;
        else if (option == "-select-shadow") selectShadow = true;
        else if (option == "-misread") misread = true;
        else if (option == "-speech") speechArg = *value;
        else if (option == "-speech-levels") speechLevelsArg = *value;
        else if (option == "-speech-report") speechReportPath = *value;
        else if (option == "-wrapped") wrapped = true;
        else if (option == "-context") contextPath = *value;
        else if (option == "-names") namesPath = *value;
        else if (option == "-propose-names") proposeNames = true;
        else if (option == "-no-cg") noCg = true;
        else if (option == "-no-predicate-variants") noPredicateVariants = true;
        else if (option == "-cg-learned") cgLearned = true;
        else if (option == "-show-eztrans" || option == "-register-eztrans" || option == "-unregister-eztrans") {
            if (!ezTransCommand.empty() && ezTransCommand != option) {
                std::fputs("hdtrans: use one of --show-eztrans, --register-eztrans and --unregister-eztrans\n", stderr);
                return 2;
            }
            ezTransCommand = option;
        }
        else if (option == "-force") force = true;
        else {
            std::fprintf(stderr, "hdtrans: unknown option %s\n", argv[i]);
            Usage(stderr);
            return 2;
        }
    }
    if (force && ezTransCommand != "-register-eztrans" && ezTransCommand != "-unregister-eztrans") {
        std::fputs("hdtrans: --force needs --register-eztrans or --unregister-eztrans\n", stderr);
        return 2;
    }
    if (!ezTransCommand.empty()) {
        if (hasText || !inPath.empty()) {
            std::fprintf(stderr, "hdtrans: -%s does not translate text\n", ezTransCommand.c_str());
            return 2;
        }
        return EzTransCommand(ezTransCommand, force);
    }
    if (hasText && !inPath.empty()) {
        std::fputs("hdtrans: text arguments and --in cannot be combined\n", stderr);
        return 2;
    }
    if ((wrapped || !contextPath.empty()) && (each || raw)) {
        std::fputs("hdtrans: --wrapped and --context cannot be combined with --each or --raw\n", stderr);
        return 2;
    }
    if (documents && (each || raw || !contextPath.empty() || proposeNames || !stagesDir.empty())) {
        std::fputs("hdtrans: --documents cannot be combined with --each, --raw, --context, --propose-names or --stages\n",
                   stderr);
        return 2;
    }
    if ((!namesPath.empty() && raw) || (proposeNames && (each || raw))) {
        std::fputs("hdtrans: --names cannot be combined with --raw, --propose-names with --each or --raw\n", stderr);
        return 2;
    }

    const std::string programDir = ExecutableDir();
    for (const auto& warning : hdTrans::dict::FolderWarnings(programDir))
        std::fprintf(stderr, "hdtrans: warning: %s\n", warning.c_str());
    const std::string configPath = configArg ? *configArg : hdTrans::dict::ConfigFile(programDir);
    const auto config = hdTrans::internal::LoadConfig(configPath);
    if (configArg && !config.found && config.diagnostics.empty()) {
        std::fprintf(stderr, "hdtrans: cannot open config file %s\n", configPath.c_str());
        return 1;
    }
    for (const auto& diagnostic : config.diagnostics) {
        if (diagnostic.environment) std::fprintf(stderr, "hdtrans: %s\n", diagnostic.message.c_str());
        else std::fprintf(stderr, "hdtrans: %s:%zu: %s\n", configPath.c_str(), diagnostic.line, diagnostic.message.c_str());
    }
    if (!userPathsArg && config.settings.userdict) userPathsArg = config.settings.userdict;
    if (!ehndArg && config.settings.ehnd) ehndArg = config.settings.ehnd;
    reference = reference || config.settings.reference;
    misread = misread || config.settings.misread;
    wrapped = wrapped || config.settings.wrapped;
    hdTrans::Speech speech = config.settings.speech;
    if (speechArg && !hdTrans::internal::SpeechOf(*speechArg, speech)) {
        std::fprintf(stderr, "hdtrans: --speech takes soft or strict\n");
        return 2;
    }
    hdTrans::SpeechLevels speechLevels = config.settings.speechLevels;
    if (speechLevelsArg) {
        for (char& ch : *speechLevelsArg) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (speechLevelsArg && !hdTrans::internal::SpeechLevelsOf(*speechLevelsArg, speechLevels)) {
        std::fprintf(stderr, "hdtrans: --speech-levels takes auto or keep\n");
        return 2;
    }
    noCg = noCg || !config.settings.cg;
    noPredicateVariants = noPredicateVariants || !config.settings.predicateVariants;
    hdTrans::internal::ConfigCache configCache;
    if (!configCache.Apply(config.settings.cache)) {
        std::fprintf(stderr, "hdtrans: cannot set cache directory\n");
        return 1;
    }

    if (static_cast<int>(compileDicts) + static_cast<int>(snapshotOut.has_value()) + static_cast<int>(noCache) > 1) {
        std::fprintf(stderr, "hdtrans: -compile-dicts, -compile-snapshot and -no-cache cannot be combined\n");
        return 2;
    }
    if (noCache) {
#ifdef _WIN32
        const int error = _putenv_s("HDTRANS_CACHE_DIR", "off");
#else
        const int error = setenv("HDTRANS_CACHE_DIR", "off", 1);
#endif
        if (error != 0) {
            std::fprintf(stderr, "hdtrans: cannot disable caching\n");
            return 1;
        }
    }
    if (hdTrans::dict::internal::RelativeCacheOverride()) {
        std::fprintf(stderr, "hdtrans: warning: relative HDTRANS_CACHE_DIR disables dictionary caching\n");
        if (compileDicts) return 1;
    }
    std::string dicts = dictsArg ? *dictsArg : hdTrans::dict::DefaultFolder(programDir);
    const auto userPaths = userPathsArg.value_or(hdTrans::dict::UserPaths(programDir));
    const auto folders = !dictsArg && config.settings.dicts ? *config.settings.dicts : SplitComma(dicts);
    if (!dictsArg && config.settings.dicts) {
        dicts.clear();
        for (const auto& folder : folders) dicts += (dicts.empty() ? "" : ",") + folder;
    }
    if (snapshotOut) {
        if (!hdTrans::dict::CompileSnapshot(folders, *snapshotOut)) {
            for (const hdTrans::dict::LoadError& e : hdTrans::dict::LoadFoldersTsv(folders).errors) {
                if (e.kind != hdTrans::dict::LoadErrorKind::MarkerClass) continue;
                std::fprintf(stderr, "hdtrans: %s:%d: %s\n", e.file.c_str(), e.line, e.message.c_str());
            }
            std::fprintf(stderr, "hdtrans: cannot compile the dictionary snapshot; a column dictionary must load successfully "
                                 "and every marker family must expand\n");
            return 1;
        }
        std::printf("%s\n", snapshotOut->c_str());
        return 0;
    }
    if (compileDicts) {
        const auto path = hdTrans::dict::internal::SnapshotPath(folders);
        if (path.empty()) {
            std::fprintf(stderr, "hdtrans: dictionary caching is disabled or no cache directory is available\n");
            return 1;
        }
        const auto previous = hdTrans::dict::internal::SnapshotResourcePath(path);
        if (!hdTrans::dict::internal::CompileCache(folders)) {
            std::fprintf(stderr, "hdtrans: cannot compile dictionary cache; a column dictionary must load successfully\n");
            return 1;
        }
        const auto resource = hdTrans::dict::internal::SnapshotResourcePath(path);
        if (!previous.empty() && previous == resource) {
            std::printf("up to date\n");
            return 0;
        }
        const auto checked = hdTrans::dict::LoadFolders(folders, {}, true, false);
        if (!checked.snapshot || !checked.snapshot->Mapped() || !checked.snapshot->Healthy()) {
            std::fprintf(stderr, "hdtrans: cannot reload the compiled dictionary cache\n");
            return 1;
        }
        std::printf("%s\n", resource.c_str());
        return 0;
    }
    if (why) std::setvbuf(stderr, nullptr, _IOFBF, 1 << 16);

    if (!dictsArg && !config.settings.dicts) {
        std::error_code error;
        const auto path = std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(dicts.data()), dicts.size()));
        if (!std::filesystem::exists(path, error) && !error) {
            std::fprintf(stderr, "hdtrans: %s을 찾을 수 없습니다\n", dicts.c_str());
            return 1;
        }
    }
    const char* verifyEnv = std::getenv("HDTRANS_VERIFY_DICTS");
    verifyDicts = verifyDicts || (verifyEnv && std::string_view(verifyEnv) == "1");
    const hdTrans::EngineOptions dictionaryOptions{
        verifyDicts ? std::optional<bool>(true) : std::nullopt, false, configPath};
    hdTrans::Engine engine(reference, hdTrans::CacheWrite::Sync, hdTrans::UserReload::Off, dictionaryOptions);
    const std::string ehnd = ehndArg ? *ehndArg : config.settings.useEhnd ? hdTrans::dict::EhndFolder(programDir) : "";
    std::vector<hdTrans::dict::UserSource> userSources;
    for (const auto& path : userPaths)
        userSources.push_back({path, false, false, userPathsArg.has_value()});
    const hdTrans::dict::UserSource ehndSource{ehnd, true, false, ehndArg.has_value()};
    static_cast<void>(hdTrans::internal::OpenEhndSource(engine, ehndSource, config));
    bool loaded = hdTrans::internal::OpenUserSources(engine, folders, verifyDicts, userSources, config);
    if (verifyDicts) {
        for (const auto& error : hdTrans::internal::UserFileErrors(engine))
            if (hdTrans::dict::FailsLoad(error.kind)) loaded = false;
        if (hdTrans::internal::FilterFileFailed(engine)) loaded = false;
    }
    if (!loaded) {
        std::fprintf(stderr, "hdtrans: no dictionary loaded from %s\n", dicts.c_str());
        // The reason a folder or a snapshot file did not load, one line per file.
        const std::string reason = engine.UserFileError();
        if (!reason.empty()) std::fprintf(stderr, "%s\n", reason.c_str());
        for (const std::string& error : engine.FilterErrors()) std::fprintf(stderr, "hdtrans: %s\n", error.c_str());
        return 1;
    }
    if (const std::string error = engine.UserFileError(); !error.empty())
        std::fprintf(stderr, "hdtrans: warning: user dictionary lines skipped:\n%s\n", error.c_str());
    for (const std::string& error : engine.FilterErrors()) std::fprintf(stderr, "hdtrans: warning: %s\n", error.c_str());
    if (verifyDicts) {
        // Verification also fails on loaded lines whose marker family does not fit their part code
        // and on negations in 지 않 that the class of their key does not account for, and on noun lines
        // whose target is a verb made a noun, and on lines whose target holds kana or kanji.
        const auto checked = hdTrans::dict::LoadFolders(folders, {}, true, false, hdTrans::dict::UserFiles(userPaths));
        std::size_t failed = 0;
        for (const hdTrans::dict::LoadError& e : checked.errors) {
            if (e.kind != hdTrans::dict::LoadErrorKind::MarkerClass &&
                e.kind != hdTrans::dict::LoadErrorKind::MissingRuleBodies &&
                e.kind != hdTrans::dict::LoadErrorKind::NegationEnding &&
                e.kind != hdTrans::dict::LoadErrorKind::VerbNoun &&
                e.kind != hdTrans::dict::LoadErrorKind::UserRow &&
                e.kind != hdTrans::dict::LoadErrorKind::JapaneseTarget)
                continue;
            std::fprintf(stderr, "hdtrans: %s:%d: %s\n", e.file.c_str(), e.line, e.message.c_str());
            failed++;
        }
        if (failed > 0) {
            std::fprintf(stderr, "hdtrans: %zu dictionary lines fail verification\n", failed);
            return 1;
        }
    }
    if (!version && (verbose || verifyDicts)) {
        for (const auto& info : hdTrans::internal::LoadedSourceInfo(engine).files)
            std::fprintf(stderr, "%s\n", hdTrans::frontend::FormatLoadFileInfo(info, programDir).c_str());
    }
    if (version) {
        const std::string dictionaryVersion = hdTrans::frontend::DictionaryVersion(folders);
        std::printf("hdTrans v%s (native) / dict %s\n", hdTrans::cli::VersionText(), dictionaryVersion.c_str());
        return 0;
    }

    std::string input = argumentText;
    if (!hasText) {
        if (inPath.empty() || inPath == "-") {
            if (!ReadAll(stdin, input)) return 1;
        } else {
            std::FILE* f = OpenFile(inPath, false);
            const bool read = f && ReadAll(f, input);
            if (f) std::fclose(f);
            if (!read) {
                std::fprintf(stderr, "hdtrans: cannot read %s\n", inPath.c_str());
                return 1;
            }
        }
    }

    std::string context;
    if (!contextPath.empty()) {
        std::FILE* f = OpenFile(contextPath, false);
        const bool read = f && ReadAll(f, context);
        if (f) std::fclose(f);
        if (!read) {
            std::fprintf(stderr, "hdtrans: cannot read %s\n", contextPath.c_str());
            return 1;
        }
        if (context.ends_with('\n')) context.pop_back();
    }

    hdTrans::names::List names;
    const auto nameFiles = hdTrans::internal::NameFiles(engine);
    if (nameFiles) names = nameFiles->list;
    if (!namesPath.empty()) {
        hdTrans::names::List listed;
        std::string text;
        std::FILE* f = OpenFile(namesPath, false);
        const bool read = f && ReadAll(f, text);
        if (f) std::fclose(f);
        if (!read) {
            std::fprintf(stderr, "hdtrans: cannot read %s\n", namesPath.c_str());
            return 1;
        }
        std::vector<std::string> errors;
        if (!hdTrans::dict::internal::ValidUtf8(text)) {
            std::fprintf(stderr, "hdtrans: error: %s: invalid UTF-8\n", namesPath.c_str());
            text.clear();
        }
        hdTrans::names::ParseList(text, listed, &errors);
        for (const std::string& error : errors)
            std::fprintf(stderr, "hdtrans: warning: %s:%s\n", namesPath.c_str(), error.c_str());
        hdTrans::names::Merge(names, listed);
    }

    const auto snapshot = engine.Dictionaries();
    std::shared_ptr<const hdTrans::pipeline::DocumentNames> documentNames;
    if (namesPath.empty()) {
        documentNames = nameFiles;
    } else if (!names.names.empty()) {
        std::unique_ptr<hdTrans::pipeline::DocumentNames> compiled;
        std::vector<std::string> errors;
        hdTrans::pipeline::CompileNames(*snapshot, names, compiled, &errors);
        // The names of the user folders compiled when they loaded, so the errors are of --names.
        for (const std::string& error : errors)
            std::fprintf(stderr, "hdtrans: error: %s:%s\n", namesPath.c_str(), error.c_str());
        documentNames = std::move(compiled);
    }
    const auto generated = hdTrans::internal::NewGenerated(*snapshot);
    const hdTrans::word::Scorer diagnosticScorers[] = {{"shortest-target", hdTrans::word::ShortestTargetScore}};
    const auto filters = engine.Filters();
    hdTrans::internal::TranslationOptions options;
    options.reference = reference;
    options.filters = filters.get();
    options.wordImprovements.misreadFilter = misread;
    options.speech = speech;
    options.speechLevels = speechLevels;
    options.wrapped = wrapped;
    std::vector<hdTrans::reg::Change> levelChanges;
    std::string speechReport;
    if (!speechReportPath.empty()) options.levelChanges = &levelChanges;
    if (!speechReportPath.empty() && (reference || speechLevels == hdTrans::SpeechLevels::Keep))
        std::fprintf(stderr, "hdtrans: speech levels are off (%s); the speech report is empty\n",
                     reference ? "--reference" : "keep");
    // The changed lines of one call, numbered from base.
    const auto reportChanges = [&](size_t base) {
        for (const hdTrans::reg::Change& c : levelChanges) {
            speechReport += std::to_string(base + c.line + 1) + "\t" + c.spec + "\t" + c.key;
            for (const std::string* text : {&c.source, &c.before, &c.after}) {
                speechReport += '\t';
                for (const char ch : *text) {
                    if (ch == '\r') continue;
                    speechReport += ch == '\t' || ch == '\n' ? ' ' : ch;
                }
            }
            speechReport += '\n';
        }
        levelChanges.clear();
    };
    options.names = documentNames.get();
    if (noCg) options.wordImprovements.cgRules = false;
    if (noPredicateVariants) options.wordImprovements.predicateVariants = false;
    options.wordImprovements.cgLearned = cgLearned;
    if (selectShadow) {
        options.shadowScorers = diagnosticScorers;
        options.selectShadow = true;
    }
    WhyContext whyContext;
    hdTrans::internal::StageObserver observer;
    std::FILE* traceFile = nullptr;
    struct TraceCloser {
        std::FILE* file = nullptr;
        ~TraceCloser() { if (file) std::fclose(file); }
    } traceCloser;
    if (!tracePath.empty()) {
        traceFile = std::fopen(tracePath.c_str(), "wb");
        if (!traceFile) {
            std::fprintf(stderr, "cannot write %s\n", tracePath.c_str());
            return 2;
        }
        traceCloser.file = traceFile;
        std::setvbuf(traceFile, nullptr, _IOFBF, 1 << 16);
        whyContext.trace = traceFile;
        observer.context = &whyContext;
        observer.line = WhyLine;
        observer.resolved = WhyResolved;
    }
    if (why) {
        observer.context = &whyContext;
        observer.line = WhyLine;
        observer.resolved = WhyResolved;
        observer.filterLog = WhyFilterLog;
        observer.analysis = WhyAnalysis;
        observer.dropped = WhyDropped;
        options.splitWhy = true;
    }
    hdTrans::internal::TraceCollector trace;
    if (json) observer = hdTrans::internal::TraceObserver(trace, observer);
    stagerecords::Collector collector;
    const bool stages = !stagesDir.empty();
    collector.families = &generated->families;
    if (stages) observer = stagerecords::ObserverFor(collector, observer);
    // The local rules are the dictionary rows' bodies, so the tally counts them only
    // against the program the dictionary assembled.
    const hdTrans::rules::Program& program =
        generated->hasRules ? generated->rules : hdTrans::internal::RulesProgram();
    hdTrans::rules::Tally tally(program);
    if (!ruleCountsPath.empty()) options.ruleTally = &tally;
    std::string output;
    auto emit = [&](std::string_view text) {
        if (json || !outPath.empty()) output.append(text);
        else std::fwrite(text.data(), 1, text.size(), stdout);
    };
    auto finish = [&] {
        if (stages && !stagerecords::Dump(stagesDir, collector)) return 1;
        if (!speechReportPath.empty() && !WriteText(speechReportPath, speechReport)) {
            std::fprintf(stderr, "hdtrans: cannot write %s\n", speechReportPath.c_str());
            return 1;
        }
        if (!dumpRulesPath.empty()) {
            const std::string rules = hdTrans::internal::RuleProgramText(*snapshot);
            if (rules.empty() || !WriteText(dumpRulesPath, rules)) {
                std::fprintf(stderr, "hdtrans: cannot write %s\n", dumpRulesPath.c_str());
                return 1;
            }
        }
        if (!ruleCountsPath.empty() && !WriteRuleCounts(ruleCountsPath, program, tally)) {
            std::fprintf(stderr, "hdtrans: cannot write %s\n", ruleCountsPath.c_str());
            return 1;
        }
        if (json) {
            trace.result.text = std::move(output);
            output = hdTrans::cli::TraceJson(trace.result);
            output += '\n';
        }
        if (!outPath.empty()) {
            std::FILE* file = OpenFile(outPath, true);
            if (!file) {
                std::fprintf(stderr, "hdtrans: cannot write %s\n", outPath.c_str());
                return 1;
            }
            const bool written = std::fwrite(output.data(), 1, output.size(), file) == output.size();
            const bool closed = std::fclose(file) == 0;
            if (!written || !closed) {
                std::fprintf(stderr, "hdtrans: cannot write %s\n", outPath.c_str());
                return 1;
            }
        } else if (json) {
            std::fwrite(output.data(), 1, output.size(), stdout);
        }
        return std::fflush(stdout) == 0 ? 0 : 1;
    };

    if (!raw && !each && !documents) {
        std::vector<std::string> lines;
        const auto addLines = [&lines](const std::string& text) {
            size_t start = 0;
            for (;;) {
                const size_t end = text.find('\n', start);
                lines.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
                if (end == std::string::npos) break;
                start = end + 1;
            }
        };
        if (!context.empty()) addLines(context);
        const size_t contextLines = lines.size();
        addLines(input);
        if (proposeNames) {
            emit(hdTrans::pipeline::ProposeNames(*snapshot, lines, options.names));
            return finish();
        }
        const std::vector<std::string> translated =
            hdTrans::internal::TranslateDocument(*snapshot, *generated, lines, observer, options, contextLines);
        reportChanges(0);
        for (size_t i = 0; i < translated.size(); i++) {
            if (stages) stagerecords::AddOutput(collector, static_cast<int>(i) + 1, translated[i]);
            if (i > 0) emit("\n");
            emit(translated[i]);
        }
        return finish();
    }
    size_t start = 0;
    while (start < input.size()) {
        size_t end = input.find('\n', start);
        if (end == std::string::npos) end = input.size();
        const std::string_view line(input.data() + start, end - start);
        std::string out;
        std::size_t count = 1;
        if (raw) {
            out = hdTrans::internal::TranslateRawLine(*snapshot, *generated, line, observer, options);
        } else if (documents) {
            // The line is a document of its own: a backslash and n break its lines, in the output too.
            std::vector<std::string> lines;
            for (size_t at = 0;;) {
                const size_t next = line.find("\\n", at);
                lines.emplace_back(line.substr(at, next == std::string_view::npos ? next : next - at));
                if (next == std::string_view::npos) break;
                at = next + 2;
            }
            const std::vector<std::string> translated =
                hdTrans::internal::TranslateDocument(*snapshot, *generated, lines, observer, options);
            reportChanges(static_cast<size_t>(whyContext.lineBase));
            for (size_t i = 0; i < translated.size(); i++) {
                if (i > 0) out += "\\n";
                out += translated[i];
            }
            count = lines.size();
        } else {
            const std::string lines[] = {std::string(line)};
            out = hdTrans::internal::TranslateDocument(*snapshot, *generated, lines, observer, options).front();
            reportChanges(static_cast<size_t>(whyContext.lineBase));
        }
        if (stages) {
            stagerecords::AddOutput(collector, collector.caseBase + 1, out);
            collector.caseBase++;
        }
        emit(out);
        emit("\n");
        whyContext.lineBase += count;
        trace.lineBase += static_cast<int>(count);
        trace.line = trace.lineBase;
        start = end + 1;
    }
    return finish();
}

// status, after reporting the marker families that reached the output unexpanded.
int ReportUnexpanded(int status) {
    if (const std::uint64_t n = hdTrans::output::UnexpandedMarkers(); n > 0) {
        std::fprintf(stderr, "hdtrans: internal error: %llu marker families reached the output unexpanded\n",
                     static_cast<unsigned long long>(n));
    }
    return status;
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> storage;
    storage.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; i++) {
        const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[i], -1, nullptr, 0, nullptr, nullptr);
        if (size == 0) return 2;
        std::string text(static_cast<std::size_t>(size), '\0');
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[i], -1, text.data(), size, nullptr, nullptr) == 0) return 2;
        text.pop_back();
        storage.push_back(std::move(text));
    }
    std::vector<char*> arguments;
    for (auto& text : storage) arguments.push_back(text.data());
    arguments.push_back(nullptr);
    return ReportUnexpanded(RunMain(argc, arguments.data()));
}
#else
int main(int argc, char** argv) {
    return ReportUnexpanded(RunMain(argc, argv));
}
#endif
