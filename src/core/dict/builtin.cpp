#include "core/dict/builtin.h"

#include <algorithm>

namespace hdTrans::dict {

std::vector<std::string_view> BuiltinNames() {
    std::vector<std::string_view> out;
    for (const internal::BuiltinTable& t : internal::BuiltinTables()) out.push_back(t.name);
    return out;
}

std::string BuiltinText(std::string_view name, bool extra) {
    std::string out;
    for (const internal::BuiltinTable& t : internal::BuiltinTables()) {
        if (t.name != name) continue;
        std::size_t size = 0;
        for (const std::string_view line : t.lines) size += line.size();
        out.reserve(size);
        for (const std::string_view line : t.lines) out += line;
    }
    if (extra) {
        const std::string added = ExtraBuiltinText(name);
        if (!added.empty()) {
            if (!out.empty() && out.back() != '\n') out += '\n';
            out += added;
        }
    }
    return out;
}

std::string ExtraBuiltinText(std::string_view name) {
    std::string out;
    for (const internal::BuiltinTable& t : internal::ExtraBuiltinFiles()) {
        if (t.name == name) {
            for (const std::string_view line : t.lines) out += line;
        }
    }
    return out;
}

namespace internal {

std::span<const std::string_view> SortedRows(std::string_view name) {
    for (const BuiltinTable& t : ExtraBuiltinFiles()) {
        if (t.name == name) return t.lines;
    }
    return {};
}

std::string_view SortedValue(std::span<const std::string_view> rows, std::string_view key) {
    // The tab after a key sorts before any character of a longer one.
    const auto row = std::lower_bound(rows.begin(), rows.end(), key,
                                      [](std::string_view line, std::string_view k) { return line.substr(0, k.size()) < k; });
    if (row == rows.end() || row->starts_with('#')) return {};
    const std::size_t tab = row->find('\t');
    if (tab == std::string_view::npos || row->substr(0, tab) != key) return {};
    std::string_view value = row->substr(tab + 1);
    if (value.ends_with('\n')) value.remove_suffix(1);
    return value;
}

}  // namespace internal

}  // namespace hdTrans::dict
