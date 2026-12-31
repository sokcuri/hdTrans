#include "core/pipeline/runes.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>

#include "core/dict/classes.h"
#include "core/text/unicode.h"
#include "core/text/utf8.h"
#include "core/tokenizer/charsets.h"
#include "hdtest.h"

using namespace hdTrans::pipeline::internal;

HD_TEST(pipeline_last_rune_widths_and_invalid_tails) {
    const struct {
        std::string_view text;
        char32_t last;
        size_t bytes;
        bool valid;
    } cases[] = {
        {"", 0xfffd, 0, true}, {"A", U'A', 1, true}, {"가Z", U'Z', 1, true},
        {std::string_view("a\0", 2), 0, 1, true}, {"a\x7f", 0x7f, 1, true},
        {"¢", 0xa2, 2, true}, {"a¢", 0xa2, 2, true}, {"가", U'가', 3, true},
        {"x한", U'한', 3, true}, {"😀", 0x1f600, 4, true}, {"한😀", 0x1f600, 4, true},
        {"𠀀", 0x20000, 4, true}, {"x𠀀", 0x20000, 4, true},
        {"a\xf4\x8f\xbf\xbf", 0x10ffff, 4, true}, {"a\xef\xbf\xbd", 0xfffd, 3, true},
        {"\x80", 0xfffd, 1, false}, {"a\xbf", 0xfffd, 1, false},
        {"a\xc2", 0xfffd, 1, false}, {"a\xe3\x81", 0xfffd, 1, false},
        {"a\xf0\x9f\x98", 0xfffd, 1, false}, {"a\xf0\x9f\x98\x80\x80", 0xfffd, 1, false},
        {"a\xc0\xaf", 0xfffd, 1, false}, {"a\xed\xa0\x80", 0xfffd, 1, false},
        {"a\xf4\x90\x80\x80", 0xfffd, 1, false}, {"\xff😀", 0x1f600, 4, false},
        {"\xffZ", U'Z', 1, false},
    };
    for (const auto& c : cases) {
        const auto rune = LastRune(c.text);
        HD_CHECK_EQ(static_cast<uint32_t>(rune.cp), static_cast<uint32_t>(c.last));
        HD_CHECK_EQ(rune.size, c.bytes);
        HD_CHECK_EQ(ValidUtf8(c.text), c.valid);
    }
}

// The bits of ChineseRuns agree with what makes a kanji Chinese: in script.chinese-han, or outside Japanese and no old form.
HD_TEST(pipeline_chinese_characters) {
    using namespace hdTrans;
    std::set<char32_t> old;
    for (const std::string_view pair : dict::ClassMembers(HDTRANS_CLASS("spelling.old-form"))) old.insert(text::DecodeRune(pair).cp);
    std::string wrong;
    int chinese = 0;
    for (char32_t c = 0x3400; c < 0xFB00; c++) {
        std::string one;
        text::AppendRune(one, c);
        const bool is = text::IsKanji(c) && (dict::InClassRune(HDTRANS_CLASS("script.chinese-han"), c) ||
                                             dict::InClassRune(HDTRANS_CLASS("script.chinese-particle"), c) ||
                                             (!tokenizer::IsJapaneseHan(c) && old.count(c) == 0));
        chinese += is ? 1 : 0;
        if (ChineseRuns(one).empty() == is) wrong += one;
    }
    HD_CHECK_EQ(wrong, std::string());
    HD_CHECK(chinese > 10000);
}
