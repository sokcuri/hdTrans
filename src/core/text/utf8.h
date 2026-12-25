#pragma once
// UTF-8 decoding and encoding of single code points. Invalid or truncated input
// decodes as U+FFFD and consumes one byte, so a scan always advances.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace hdTrans::text {

constexpr char32_t kReplacement = 0xFFFD;

struct Rune {
    char32_t cp;
    size_t size;  // bytes consumed, 1..4; 0 only when s is empty
};

// DecodeRune of any input; DecodeRune decodes the well-formed one- and three-byte characters itself.
Rune DecodeRuneSlow(std::string_view s);

inline Rune DecodeRune(std::string_view s) {
    if (s.empty()) return {kReplacement, 0};
    const auto b0 = static_cast<unsigned char>(s[0]);
    if (b0 < 0x80) return {b0, 1};
    if ((b0 & 0xF0) == 0xE0 && s.size() >= 3) {
        const auto b1 = static_cast<unsigned char>(s[1]), b2 = static_cast<unsigned char>(s[2]);
        const char32_t cp = static_cast<char32_t>(b0 & 0x0F) << 12 | static_cast<char32_t>(b1 & 0x3F) << 6 |
                            static_cast<char32_t>(b2 & 0x3F);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && cp >= 0x800 && (cp < 0xD800 || cp > 0xDFFF)) return {cp, 3};
    }
    return DecodeRuneSlow(s);
}

// Whether c is one of the characters of set, which holds few (a loop, as the class sets are written in place).
constexpr bool OneOf(char32_t c, std::u32string_view set) {
    for (const char32_t x : set) {
        if (x == c) return true;
    }
    return false;
}

void AppendRune(std::string& out, char32_t cp);
size_t RuneCount(std::string_view s);

// The first place at or after from where needle occurs in s, npos for none: s.find(needle, from). The scan looks for
// the needle's last byte, as most Japanese characters share their first byte.
size_t Find(std::string_view s, std::string_view needle, size_t from = 0);
inline bool Contains(std::string_view s, std::string_view needle) { return Find(s, needle) != std::string_view::npos; }

}  // namespace hdTrans::text
