// Rows of a user's dictionary on words whose endings the dictionaries give: a Latin letter after a user's stem is no ending
// without text, and a phrase row that writes a verb leaves a user's word that takes no ending as it is.
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/dict/snapshot.h"
#include "core/engine/driver.h"
#include "core/output/families.h"
#include "hdtest.h"

namespace {

const std::string kHeader = "key\tko\tpos\tsem\tgram\tdict\trule\tid\tctx\n";

std::string Translate(const std::string& base, const std::string& user, const std::string& input) {
    const std::vector<hdTrans::dict::File> files = {{0, "base.tsv", kHeader + base}, {0, "user.tsv", user + "\n"}};
    const auto loaded = hdTrans::dict::Load(files);
    HD_CHECK(loaded.snapshot != nullptr && loaded.errors.empty());
    if (loaded.snapshot == nullptr) return {};
    const auto generated = hdTrans::internal::NewGenerated(*loaded.snapshot);
    const auto out = hdTrans::internal::TranslateDocument(*loaded.snapshot, *generated, {&input, 1}, {}, {});
    return out.empty() ? std::string() : out[0];
}

}  // namespace

HD_TEST(word_letter_after_user_stem) {
    // The endings without text stand under D, I and V; more than 20 of a kind, as in the dictionary.
    std::string base = "大手\t대기업\tN110\t\t\tGN\t0\t1\t\n";
    int id = 2;
    for (const auto& [key, tag] : {std::pair("V", "S5:0"), std::pair("I", "T5c0"), std::pair("D", "U5I1")}) {
        for (int i = 0; i < 24; i++) base += std::string(key) + "\t1고\t" + tag + "\t\t\tGN\t0\t" + std::to_string(id++) + "\t\n";
    }
    // The ending without text still follows the stem.
    HD_CHECK_EQ(Translate(base, "Qる\t먹다\tv1", "Q大手"), std::string("먹고 대기업"));
    HD_CHECK_EQ(Translate(base, "Qる\t먹다\tv1", "QV大手"), std::string("먹고 V 대기업"));
    for (const char* user : {"Qる\t먹다\tv1", "Qい\t높다\tadj", "Q\t활발하다\tna", "Qする\t연구하다\tv"}) {
        for (const std::string tail : {"大手", "カー", ""}) {
            const std::string other = Translate(base, user, "QX" + tail);
            for (const char letter : {'D', 'I', 'V'}) {
                std::string got = Translate(base, user, std::string("Q") + letter + tail);
                std::ranges::replace(got, letter, 'X');
                HD_CHECK_EQ(got, other);
            }
        }
    }
}

HD_TEST(word_phrase_verb_on_user_word) {
    const std::string base =
        "意地悪\t심술\tN110\t\t\tGN\t0\t1\t\n"
        "横恋慕\t짝사랑\tN110\t\t\tGN\t0\t2\t\n"
        "を\t(을)를\tP200\t\t\tGN\t0\t3\t\n"
        "V\t4다\tS5:0\t\t\tGN\t0\t4\t\n"
        "V\t6\tS570\t\t\tGN\t0\t5\t\n";
    const std::string run = "駆け寄る\t달려가다\tv5\n";
    const auto before = hdTrans::output::UnexpandedMarkers();
    // The verb written on the word, and moved onto it from the word before.
    HD_CHECK_EQ(Translate(base, "する\t라자미", "意地悪をする"), std::string("심술을 라자미"));
    HD_CHECK_EQ(Translate(base, "する\t라자미", "横恋慕する"), std::string("짝사랑 라자미"));
    HD_CHECK_EQ(Translate(base, run + "くる\t라자미", "駆け寄ってくる"), std::string("달려가 라자미"));
    // The verb moves on to the ending of the next word.
    HD_CHECK_EQ(Translate(base, "横恋慕\t라자미\nする\t굴다\tv", "横恋慕する"), std::string("남의 짝을 넘본다"));
    // A word with endings takes the verb of the phrase.
    HD_CHECK_EQ(Translate(base, "する\t굴다\tv", "意地悪をする"), std::string("심술을 부린다"));
    HD_CHECK_EQ(Translate(base, "する\t굴다\tv", "横恋慕する"), std::string("남의 짝을 넘본다"));
    HD_CHECK_EQ(Translate(base, run + "くる\t오다\tv", "駆け寄ってくる"), std::string("달려온다"));
    // Korean that ends in @ is no stem.
    HD_CHECK_EQ(Translate(base + "に限って\t에 한해서\tE300\t\t\tGN\t0\t6\t\n", "今日\t라자@", "今日に限って"), std::string("라자@따라"));
    HD_CHECK_EQ(hdTrans::output::UnexpandedMarkers(), before);
}
