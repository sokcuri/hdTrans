// The words that take in the kana that the reading before them left unread (spec LEX-8923).
#include <string>
#include <string_view>

#include "core/dict/snapshot.h"
#include "core/tokenizer/tokenize.h"
#include "core/word/analyze.h"
#include "core/word/worker.h"
#include "hdtest.h"

using namespace hdTrans;

HD_TEST(word_joins) {
    const auto loaded = dict::Load({{0, "base.tsv",
                                     "key\tko\tpos\tsem\tgram\tdict\trule\tid\n"
                                     "急\t서&E1@\tM462\tXXX\t\tGN\t0\t1\n"
                                     "急いで\t서둘러\tA9D0\t\t\tGN\t0\t2\n"
                                     "下\t내&A2@\tM458\tXXX\t\tGN\t0\t3\n"
                                     "下って\t그 후\tE330\t\t\tGN\t0\t4\n"
                                     "学生\t학생\tN110\t\t\tGN\t0\t5\n"
                                     "が\t가\tP211\t\t\tGN\t0\t6\n"
                                     "よ\t야\tP210\t\t\tGN\t0\t7\n"
                                     "る\t1고 있는\tS570\t\t\tGN\t0\t8\n"
                                     "るよ\t1고 있어\tS570\t\t\tGN\t0\t9\n"
                                     "る間\t1고 있는 사이\tS570\t\t\tGN\t0\t10\n"
                                     "間\t사이\tN110\t\t\tGN\t0\t11\n"
                                     "ところ\t곳\tN110\t\t\tGN\t0\t12\n"
                                     "ところ\t곳\tP200\t\t\tGN\t0\t13\n"
                                     "と\t풀&AA@\tM418\t\t\tGN\t0\t14\n"
                                     "と\t와\tP200\t\t\tGN\t0\t15\n"}});
    HD_CHECK(loaded.errors.empty());
    HD_REQUIRE(loaded.snapshot != nullptr);
    // The words of text with their part codes, "snd" for a kana that no row reads.
    auto words = [&](std::string_view text) {
        tokenizer::Tokens tokens;
        tokenizer::Tokenize(text, tokens);
        word::Arena arena;
        word::Analysis analysis;
        word::Settings settings = word::Settings::Reference();
        settings.text = true;
        word::Analyze(tokens, *loaded.snapshot, dict::LookupContext{}, settings, arena, analysis);
        std::string out;
        for (const word::Sentence& s : analysis.sentences) {
            for (const word::Item* it = s.chain.head; it != nullptr; it = it->next) {
                const word::Entry& e = *it->group->entries.front();
                if (!out.empty()) out += " | ";
                out += it->text.substr(static_cast<std::size_t>(it->start), static_cast<std::size_t>(it->length));
                out += e.field.empty() ? "/snd" : "/" + std::string(1, e.cls) + std::string(e.code);
            }
        }
        return out;
    };
    HD_CHECK_EQ(words("急いで学生が"), std::string("急いで/A9D0 | 学生/N110 | が/P211"));
    // The kana left after 急いで are the ending of the verb that starts there.
    HD_CHECK_EQ(words("急いでるよ"), std::string("急いでるよ/M462"));
    HD_CHECK_EQ(words("急いでる学生"), std::string("急いでる/M462 | 学生/N110"));
    // One word at most in a segment; where two fit, none is taken.
    HD_CHECK_EQ(words("急いでる下ってる"), std::string("急いで/A9D0 | る/snd | 下って/E330 | る/snd"));
    HD_CHECK_EQ(words("急いでるよ下ってる"), std::string("急いでるよ/M462 | 下ってる/M458"));
    // One that changes the row of the word after it is dropped (ところ is a particle after 間 and a noun after a verb), however
    // many of them the line has; the others stay.
    const std::string refused = "急いで/A9D0 | る/snd | 間/N110 | ところ/P200";
    HD_CHECK_EQ(words("急いでる間ところ。急いでる。急いでる間ところ。"), refused + " | 急いでる/M462 | " + refused);
    // A token of more than 240 bytes is read once.
    std::string pairs;
    for (int i = 0; i < 25; i++) pairs += "学生が";
    HD_CHECK(words(pairs + "急いでる").ends_with("| 急いでる/M462"));
    HD_CHECK(words(pairs + "学生が急いでる").ends_with("| 急いで/A9D0 | る/snd"));
}
