// The segments that the word search leaves with a defect, as --why writes them (spec LEX-8921).
#include <string>
#include <string_view>

#include "core/dict/snapshot.h"
#include "core/tokenizer/tokenize.h"
#include "core/word/analyze.h"
#include "core/word/worker.h"
#include "hdtest.h"

using namespace hdTrans;

HD_TEST(word_defect_segments) {
    dict::File base;
    base.name = "base.tsv";
    base.text =
        "key\tko\tpos\tsem\tgram\tdict\tid\n"
        "学生\t학생\tN110\t\t\tGN\t1\n"
        "海辺\t해변\tN110\t\t\tGN\t2\n"
        "が\t가\tP210\t\t\tGN\t3\n"
        "だ\t이다\tP200\t\t\tGN\t4\n"
        "な\t나\tP200\t\t\tGN\t5\n"
        "ん\t\tQ110\t\t\tGN\t6\n";
    const auto snapshot = dict::Load({base}).snapshot;
    HD_REQUIRE(snapshot != nullptr);
    // The notes of text, one per line.
    auto notes = [&](std::string_view text, bool why = true) {
        tokenizer::Tokens tokens;
        tokenizer::Tokenize(text, tokens);
        word::Arena arena;
        word::Analysis analysis;
        word::Settings settings = word::Settings::Reference();
        settings.text = true;
        settings.splitWhy = why;
        word::Analyze(tokens, *snapshot, dict::LookupContext{}, settings, arena, analysis);
        std::string out;
        for (const std::string& note : analysis.defects) out += note + '\n';
        return out;
    };
    HD_CHECK_EQ(notes("学生が学生だ"), std::string());
    HD_CHECK_EQ(notes("学生ぬ", false), std::string());
    // From firm cut to firm cut: が stands between two words that are read.
    HD_CHECK_EQ(notes("学生ぬよ学生が学生ぬ"),
                std::string("0:0\tarmed\t学生/N110 | [ぬ/snd | よ/snd] | 学生/N110\n0:21\tarmed\t学生/N110 | [ぬ/snd]\n"));
    // A word of one kana is a weaker defect, and part of a run beside unread kana.
    HD_CHECK_EQ(notes("学生ん学生"), std::string("0:0\tweak\t学生/N110 | ん/Q110* | 学生/N110\n"));
    HD_CHECK_EQ(notes("学生ぬんな"), std::string("0:0\tarmed\t学生/N110 | [ぬ/snd | ん/Q110] | な/P200\n"));
    // But not the ん that explains before a copula that is read.
    HD_CHECK_EQ(notes("学生ぬんだ"), std::string("0:0\tarmed\t学生/N110 | [ぬ/snd] | ん/Q110* | だ/P200\n"));
    // A word said again is read copy by copy: the copies are the words of one token.
    HD_CHECK_EQ(notes("海辺、海辺ぬ"), std::string("0:0\tarmed\t海辺/N110 | 、/snd* | 海辺/N110 | [ぬ/snd]\n"));
    // Each token has its own segments; text that is not Japanese has none.
    HD_CHECK_EQ(notes("ぬ abc ぬ"), std::string("0:0\tarmed\t[ぬ/snd]\n4:0\tarmed\t[ぬ/snd]\n"));
}
