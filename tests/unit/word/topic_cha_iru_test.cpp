// The ちゃ before a form of いる is the は after the て form (負けちゃいるが 지고는 있지만; spec GRM-8540), where the words read
// the whole stem: a stem in kana right after a kana that no word reads is a piece of another verb (ほ|つれちゃいるが).
#include <string>
#include <string_view>

#include "core/engine/driver.h"
#include "hdtest.h"

using namespace hdTrans;

namespace {

std::string Translate(std::string_view text) {
    static const auto loaded = dict::Load({{0, "base.tsv",
                                            "key\tko\tpos\tsem\tgram\tdict\trule\tid\n"
                                            "負け\t&AL@\tM427\t\t\tGN\t0\t1\n"
                                            "つれ\t&AL@\tM427\t\t\tGN\t0\t2\n"
                                            "い\t&HN@\tM427\t\t\tGN\t0\t3\n"
                                            "は\t1고는\tS570\t\t\tGN\t0\t4\n"
                                            "が\t1지만\tS500\t\t\tGN\t0\t5\n"
                                            "によっては\t에 따라서는\tP200\t\t\tGN\t0\t6\n"
                                            "物\t물건\tN110\t\t\tGN\t0\t7\n"
                                            "いたんだ\t있었다\tA9D1\t\t\tGN\t0\t8\n"
                                            "いた\t손상&C6@\tM425\t\t\tGN\t0\t9\n"
                                            "んだが\t5는데\tS560\t\t\tGN\t0\t10\n"
                                            "まま\t8 채로\tS560\t\t\tGN\t0\t11\n"}});
    HD_CHECK(loaded.errors.empty());
    if (loaded.snapshot == nullptr) return {};
    const auto generated = internal::NewGenerated(*loaded.snapshot);
    const std::string line(text);
    const auto out = internal::TranslateDocument(*loaded.snapshot, *generated, {&line, 1}, {}, {});
    return out.empty() ? std::string() : out[0];
}

}  // namespace

HD_TEST(word_topic_cha_iru) {
    HD_CHECK_EQ(Translate("負けちゃいるが"), "지고는 있지만");
    HD_CHECK_EQ(Translate("つれちゃいるが"), "지고는 있지만");
    HD_CHECK(Translate("ほつれちゃいるが").find("고는") == std::string::npos);
    HD_CHECK_EQ(Translate("ほ負けちゃいるが"), "지고는 있지만");
}

// After the は of a verb's て form いた is the past of いる, not the phrase いたんだ or 傷む, unless another word reads further
// (傷んだまま); によっては is no verb.
HD_TEST(word_iru_past_after_topic) {
    HD_CHECK_EQ(Translate("負けてはいたんだが"), "지고는 있었는데");
    HD_CHECK_EQ(Translate("負けちゃいたんだが"), "지고는 있었는데");
    HD_CHECK_EQ(Translate("負けては いたんだが"), "지고는 있었는데");
    HD_CHECK(Translate("負けてはいたんだまま").find("손상된 채로") != std::string::npos);
    HD_CHECK(Translate("物によってはいたんだまま").find("손상된 채로") != std::string::npos);
}
