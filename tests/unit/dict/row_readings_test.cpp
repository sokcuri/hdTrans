#include "core/dict/row_readings.h"

#include <string_view>

#include "hdtest.h"

namespace hdTrans::dict {

HD_TEST(dict_same_reading) {
    HD_CHECK(SameReading("なまもの", "なまもの"));
    HD_CHECK(!SameReading("なまもの", "せいぶつ"));
    // One of several readings, katakana, づ for ず, a voiced first kana and っ inside a word.
    HD_CHECK(SameReading("え/つか", "つか"));
    HD_CHECK(SameReading("カズ", "かづ"));
    HD_CHECK(!SameReading("はく", "ばく"));
    HD_CHECK_EQ(Voiceless("ばなし"), std::string("はなし"));
    HD_CHECK(SameReading("がく", "がっ"));
    HD_CHECK(!SameReading("かい", "かっ"));
    // The whole reading, not a part of it.
    HD_CHECK(!SameReading("すがる", "すが"));
    HD_CHECK(!SameReading("いく", ""));
}

HD_TEST(dict_same_stem) {
    HD_CHECK(SameStem("くだす", "くだ", U'し'));
    HD_CHECK(!SameStem("くだる", "くだ", U'し'));
    HD_CHECK(SameStem("つまずく", "つまづ", U'い'));
    HD_CHECK(SameStem("ボケる", "ぼけ", U'て'));
    HD_CHECK(SameStem("たまる/たえる", "た", U'え'));
    HD_CHECK(SameStem("すがる", "すがる", 0));
    HD_CHECK(!SameStem("すがる", "すが", 0));
    HD_CHECK(!SameStem("いく", "いった", U'た'));
    HD_CHECK(!SameStem("いく", "", U'く'));
}

HD_TEST(dict_conjugates) {
    HD_CHECK(Conjugates(U"う", U'わ'));
    HD_CHECK(Conjugates(U"う", U'っ'));
    HD_CHECK(Conjugates(U"む", U'ん'));
    HD_CHECK(Conjugates(U"く", U'い'));
    HD_CHECK(Conjugates(U"い", U'か'));
    HD_CHECK(!Conjugates(U"す", U'っ'));
    HD_CHECK(!Conjugates(U"る", U'が'));
}

HD_TEST(dict_ruby_row) {
    const std::string row = RubyRow("もなか", "모나카");
    HD_CHECK_EQ(std::string(RubyRowReading(row)), std::string("もなか"));
    HD_CHECK_EQ(std::string(RubyRowKo(row)), std::string("모나카"));
    HD_CHECK(ReadingsKey("最中", false) != ReadingsKey("最中", true));
}

}  // namespace hdTrans::dict
