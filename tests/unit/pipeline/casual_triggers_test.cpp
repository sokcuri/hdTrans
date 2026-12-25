// RewriteCasual tries a pattern only where a text it needs occurs. The texts are written beside the patterns, so
// this test compares the gated run with one that tries every pattern, over the inputs of the rule cases and over
// strings built from the text the patterns themselves are written with: a pattern that a later edit lets match
// something its texts leave out fails here.
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "core/pipeline/normalize.h"
#include "core/text/utf8.h"
#include "hdtest.h"

namespace {

using hdTrans::pipeline::RunLookup;
using hdTrans::pipeline::internal::RewriteCasual;

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Rng {
    uint64_t state;
    size_t Below(size_t n) {
        state = state * 6364136223846793005u + 1442695040888963407u;
        return static_cast<size_t>((state >> 33) % n);
    }
};

// One piece of a pattern: a text, or one character of a set.
struct Fragment {
    std::string text;
    bool set = false;
};

std::string Pick(const Fragment& f, Rng& rng) {
    if (!f.set) return f.text;
    std::vector<std::string_view> runes;
    for (size_t i = 0; i < f.text.size();) {
        const size_t n = hdTrans::text::DecodeRune(std::string_view(f.text).substr(i)).size;
        runes.push_back(std::string_view(f.text).substr(i, n));
        i += n;
    }
    return runes.empty() ? std::string() : std::string(runes[rng.Below(runes.size())]);
}

// The literals of source in order, one list for each definition ("..." a text, U"..." and U'.' sets), and the
// Japanese words of its comments, which show what the patterns are for.
std::vector<std::vector<Fragment>> Definitions(std::string_view source, std::vector<std::string>& examples) {
    std::vector<std::vector<Fragment>> out(1);
    for (size_t i = 0; i < source.size();) {
        const std::string_view rest = source.substr(i);
        if (rest.starts_with("\n}")) {
            if (!out.back().empty()) out.emplace_back();
            i += 2;
        } else if (rest.starts_with("//")) {
            const std::string_view line = rest.substr(0, rest.find('\n'));
            std::string word;
            for (size_t k = 0; k <= line.size();) {
                const auto r = hdTrans::text::DecodeRune(line.substr(k));
                if (k < line.size() && r.cp >= 0x3005 && r.cp < 0xAC00) {
                    word += line.substr(k, r.size);
                } else if (!word.empty()) {
                    examples.push_back(std::move(word));
                    word.clear();
                }
                k += r.size == 0 ? 1 : r.size;
            }
            i += line.size();
        } else if (rest.front() == '"' || rest.front() == '\'') {
            size_t end = 1;
            while (end < rest.size() && rest[end] != rest.front()) end += rest[end] == '\\' ? 2 : 1;
            const std::string_view text = rest.substr(1, end - 1);
            if (!text.empty() && static_cast<unsigned char>(text.front()) >= 0x80) {
                out.back().push_back({std::string(text), i > 0 && source[i - 1] == 'U'});
            }
            i += end + 1;
        } else {
            i++;
        }
    }
    return out;
}

// Lookups that answer at random, but the same for the same text.
bool Guess(const void* salt, std::string_view text) {
    uint64_t h = *static_cast<const uint64_t*>(salt);
    for (const char c : text) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211u;
    return (h >> 20) % 3 != 0;
}

}  // namespace

HD_TEST(pipeline_rewrite_casual_triggers) {
    const char* dicts = std::getenv("HDTRANS_DICTS");
    if (dicts == nullptr || *dicts == '\0') return hdtest::Skip("HDTRANS_DICTS is not set");
    const std::filesystem::path root = std::filesystem::path(dicts).parent_path();
    const std::string source = ReadFile(root / "src/core/pipeline/casual.cpp");
    HD_REQUIRE(!source.empty());

    std::vector<std::string> inputs;
    const std::vector<std::vector<Fragment>> definitions = Definitions(source, inputs);
    HD_CHECK(definitions.size() > 50);
    for (const auto& entry : std::filesystem::directory_iterator(root / "tests/rules/cases")) {
        if (entry.path().extension() != ".tsv") continue;
        const std::string text = ReadFile(entry.path());
        for (size_t at = 0; at < text.size();) {
            const std::string_view line = std::string_view(text).substr(at, text.find('\n', at) - at);
            at += line.size() + 1;
            const size_t tab = line.find('\t');
            if (line.starts_with("#") || tab == std::string_view::npos) continue;
            inputs.emplace_back(line.substr(tab + 1, line.find('\t', tab + 1) - tab - 1));
        }
    }
    HD_CHECK(inputs.size() > 10000);

    // Two texts whose neighbours no definition writes beside them.
    for (const std::string_view s : {"寒いよぅううぅ", "読むぅううぅ！", "読んどきました", "読んどきゃいい"}) inputs.emplace_back(s);

    constexpr std::string_view kBefore[] = {"", "", "", "俺", "見", "食べ", "行か", "それ", "わから", "読ん", "言っ", "赤い", "「", "カメラ", "だ"};
    constexpr std::string_view kAfter[] = {"", "", "", "。", "！", "よ", "か", "の", "た", "が", "、", "」", "ー"};
    Rng rng{31};
    for (const std::vector<Fragment>& pieces : definitions) {
        if (pieces.empty()) continue;
        for (size_t n = 0; n < 200 + 20 * pieces.size(); n++) {
            std::string s(kBefore[rng.Below(std::size(kBefore))]);
            // Pieces of one definition in their order, near one another, as a pattern reads them.
            size_t at = rng.Below(pieces.size());
            for (size_t k = 1 + rng.Below(4); k > 0 && at < pieces.size(); k--, at += rng.Below(4)) s += Pick(pieces[at], rng);
            s += kAfter[rng.Below(std::size(kAfter))];
            inputs.push_back(std::move(s));
        }
    }

    const uint64_t salt = 1469598103934665603u;
    RunLookup guessed;
    guessed.context = &salt;
    guessed.dictionaryVerb = guessed.verbForm = guessed.adjectiveStem = guessed.word = Guess;
    size_t wrong = 0;
    for (const std::string& in : inputs) {
        for (const RunLookup& runs : {RunLookup{}, guessed}) {
            for (const bool contracted : {true, false}) {
                const std::string want = RewriteCasual(in, runs, contracted, true);
                const std::string got = RewriteCasual(in, runs, contracted);
                if (got != want && wrong++ < 10) HD_CHECK_EQ(in + " > " + got, in + " > " + want);
            }
        }
    }
    HD_CHECK_EQ(wrong, size_t{0});
}
