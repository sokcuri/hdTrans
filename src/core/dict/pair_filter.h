#pragma once
// A filter of the first two kana of a set of words: tells the places of a text that start none of
// them without reading the words.
#include <bitset>
#include <cstddef>
#include <string_view>

namespace hdTrans::dict {

class PairFilter {
public:
    // Every word is at least two characters of three bytes long; a shorter one turns the filter off.
    void Add(std::string_view word) {
        if (word.size() < kPair) bits_.set();
        else bits_.set(Slot(word));
    }
    // Whether a word may start at s; true where s is shorter than two characters.
    bool May(std::string_view s) const { return s.size() < kPair || bits_.test(Slot(s)); }

private:
    static constexpr std::size_t kPair = 6;
    // The bits that tell kana apart in the bytes of both characters.
    static std::size_t Slot(std::string_view s) {
        const auto byte = [&](std::size_t k) { return static_cast<std::size_t>(static_cast<unsigned char>(s[k])); };
        return (byte(1) & 1) << 11 | (byte(2) & 31) << 6 | (byte(4) & 1) << 5 | (byte(5) & 31);
    }
    std::bitset<4096> bits_;
};

}  // namespace hdTrans::dict
