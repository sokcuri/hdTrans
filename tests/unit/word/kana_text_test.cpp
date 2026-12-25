#include <string>
#include <string_view>

#include "core/word/analyze.h"
#include "hdtest.h"

using hdTrans::word::KanaTextLine;

HD_TEST(KanaTextLineNeedsSpacedKana) {
    struct Case {
        std::string_view line;
        bool kana;
    };
    const Case cases[] = {
        {"きょうは いい てんきですね", true},
        {"きょうは　いい　てんきですね", true},
        {"カミナリの おとに", true},
        {"（店員）もういちど どうぞ", true},
        {"(おしまいの おと)", true},
        {"きょうはいいてんきですね", false},
        {"　きょうはいいてんきですね", false},
        {"なまえ  しょくぎょう", false},
        {"今日は いい てんきですね", false},
        {"（店員）今日は いいですね", false},
        {"そうだ！ いこう", false},
        {"ＨＰ が", false},
        {"（店員）", false},
        {"おとが する(笑)", true},
        {"（笑）おとが する（笑）", true},
        {"母≫おとが する", true},
        {"母》おとが する", true},
        {"母≫今日は いいね", false},
        {"今日は（笑） おとが する", false},
        {"おとが(笑", false},
        {"", false},
    };
    for (const Case& c : cases) HD_CHECK_EQ(KanaTextLine(c.line), c.kana);
}
