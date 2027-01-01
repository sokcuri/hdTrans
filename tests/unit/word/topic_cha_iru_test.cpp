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
                                            "が\t1지만\tS500\t\t\tGN\t0\t5\n"}});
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
