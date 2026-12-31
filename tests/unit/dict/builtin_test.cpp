#include "core/dict/builtin.h"

#include <string>
#include <string_view>

#include "core/text/utf8.h"
#include "hdtest.h"

using namespace hdTrans::dict;

HD_TEST(builtin_unknown_file) {
    HD_CHECK(BuiltinText("none.tsv").empty());
    HD_CHECK(BuiltinText("none.tsv", true).empty());
    HD_CHECK(ExtraBuiltinText("none.tsv").empty());
}

HD_TEST(builtin_extra_isolation) {
    const std::string row = "駄目で元々\t밑져야 본전\tphrase\n";
    HD_CHECK(BuiltinText("phrases.tsv").find(row) == std::string::npos);
    HD_CHECK(BuiltinText("phrases.tsv", true).find(row) != std::string::npos);
    HD_CHECK(ExtraBuiltinText("phrases.tsv").find(row) != std::string::npos);
    HD_CHECK(BuiltinText("none.tsv", true).empty());
    HD_CHECK(BuiltinText("phrases.tsv").find(row) == std::string::npos);
}

// Every row of the tables searched by SortedValue is found by its key, and what is no key is not.
HD_TEST(builtin_sorted_tables) {
    for (const std::string_view name : {"kanji_on.tsv", "kanji_readings.tsv", "name_heads.tsv", "name_kana.tsv", "name_parts.tsv",
                                        "verb_nominals.tsv", "word_readings.tsv"}) {
        const auto rows = internal::SortedRows(name);
        HD_CHECK(rows.size() > 100);
        // These are asked for one character.
        const bool characters = name.starts_with("kanji_") || name == "name_heads.tsv" || name == "name_kana.tsv";
        std::string wrong;
        for (const std::string_view row : rows) {
            if (row.starts_with('#')) continue;
            const std::size_t tab = row.find('\t');
            const std::string key(row.substr(0, tab));
            const std::string_view value = internal::SortedValue(rows, key);
            // The value is that of this row, not of another one with its key.
            if (tab == std::string_view::npos || value.empty() || value.data() != row.data() + tab + 1 ||
                value != row.substr(tab + 1, row.find('\n') - tab - 1) || (characters && hdTrans::text::RuneCount(key) != 1)) {
                wrong += key + " ";
            }
            // Only the whole key finds a row: no more of the line, and a part of the key only where that is a key too.
            const std::string_view part = internal::SortedValue(rows, key.substr(0, key.size() - 1));
            if (!internal::SortedValue(rows, row).empty() || !internal::SortedValue(rows, row.substr(0, tab + 1)).empty() ||
                !internal::SortedValue(rows, row.substr(0, tab + 4)).empty() || part.data() == row.data() + tab + 1) {
                wrong += key + "+ ";
            }
        }
        HD_CHECK_EQ(wrong, std::string());
        HD_CHECK(internal::SortedValue(rows, "").empty() && internal::SortedValue(rows, "ん").empty());
        HD_CHECK(internal::SortedValue(rows, "\xF4\x8F\xBF\xBF").empty());
    }
    const std::string_view lines[] = {"# note\tnone\n", "b\tone\ttwo\n", "ba\t\n", "bb\tlast"};
    HD_CHECK_EQ(std::string(internal::SortedValue(lines, "b")), std::string("one\ttwo"));
    HD_CHECK_EQ(std::string(internal::SortedValue(lines, "bb")), std::string("last"));
    for (const std::string_view none : {"# note", "#", "", "a", "b\tone", "b\t", "ba", "bab", "c"}) HD_CHECK(internal::SortedValue(lines, none).empty());
    HD_CHECK(internal::SortedRows("none.tsv").empty() && internal::SortedValue({}, "a").empty());
}
