// The Qt piece of the rules: a word inside 「」 or 『』, also in a quote an earlier line of
// the document left open.
#include <string>
#include <vector>

#include "core/dict/snapshot.h"
#include "core/engine/driver.h"
#include "core/tokenizer/token.h"
#include "core/word/worker.h"
#include "hdtest.h"

HD_TEST(word_quote_operand) {
    const std::vector<hdTrans::dict::File> files = {
        {0, "base.tsv",
         "key\tko\tpos\tsem\tgram\tdict\trule\tid\tctx\n"
         "彼女\t그녀\tN120\tXXX\t\tGN\t0\t1\t\n"
         "彼女\t걔\tN120\t\t\tGN\t2\t2\t||1 G+0== \"Qt\"\n"
         "が\t(이)가\tP200\t\t\tGN\t0\t3\t\n"
         "来\t오&AH@\tM421\t\t\tGN\t0\t4\t\n"},
    };
    const auto loaded = hdTrans::dict::Load(files);
    HD_REQUIRE(loaded.snapshot != nullptr && loaded.errors.empty());
    const auto generated = hdTrans::internal::NewGenerated(*loaded.snapshot);
    struct Case {
        std::vector<std::string> lines;
        std::size_t at;
        const char* want;
    };
    const Case cases[] = {
        {{"彼女が"}, 0, "그녀가"},
        {{"「彼女が」"}, 0, "「걔가」"},
        {{"『彼女』"}, 0, "『걔』"},
        {{"「あ」彼女が"}, 0, "「아」그녀가"},
        {{"「あ", "彼女が」"}, 1, "걔가」"},
        {{"「あ」", "彼女が"}, 1, "그녀가"},
    };
    for (const Case& c : cases) {
        const auto out = hdTrans::internal::TranslateDocument(*loaded.snapshot, *generated, c.lines, {}, {});
        HD_REQUIRE(out.size() == c.lines.size());
        HD_CHECK_EQ(out[c.at], std::string(c.want));
    }
}

// The quotes before a place are the same read from the text of a token, from the start of that text and from a copy.
HD_TEST(word_quotes_before_a_place) {
    const auto loaded = hdTrans::dict::Load({{0, "base.tsv", "key\tko\tpos\tsem\tgram\tdict\tid\n"}});
    HD_REQUIRE(loaded.snapshot != nullptr);
    hdTrans::tokenizer::Tokens tokens;
    const std::string first = "「あ『い』", second = "う」え」「お『か";
    tokens.text = first + second;
    tokens.tokens.resize(2);
    tokens.tokens[0].raw = {0, static_cast<uint32_t>(first.size())};
    tokens.tokens[1].raw = {static_cast<uint32_t>(first.size()), static_cast<uint32_t>(second.size())};
    hdTrans::word::Arena arena;
    const hdTrans::word::Settings settings = hdTrans::word::Settings::Reference();
    hdTrans::word::Worker worker(tokens, *loaded.snapshot, {}, settings, arena, {});
    for (int j = 0; j < 2; j++) {
        const std::string_view raw = tokens.Raw(static_cast<std::size_t>(j));
        for (std::size_t end = 0; end <= raw.size(); end++) {
            const std::string copy(raw.substr(0, end));
            for (int at = 0; at <= static_cast<int>(end); at++) {
                const auto want = worker.QuotesAt(j, copy, at), got = worker.QuotesAt(j, raw.substr(0, end), at);
                HD_CHECK_EQ(got.depth, want.depth);
                HD_CHECK_EQ(got.count, want.count);
                HD_CHECK_EQ(worker.QuoteDepthAt(j, raw.substr(0, end), at), want.depth);
            }
        }
    }
    HD_CHECK_EQ(worker.QuoteDepthAt(1, tokens.Raw(1), static_cast<int>(second.size())), 2);
}
