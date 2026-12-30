#include "core/dict/user_text.h"

#include <algorithm>

#include "core/text/utf8.h"

namespace hdTrans::dict {

namespace {

bool EndingTag(char tag) { return tag == 'S' || tag == 'T' || tag == 'U'; }

bool EntryBefore(const UserEntry* a, const UserEntry* b) {
    if (a->prio != b->prio) return a->prio > b->prio;
    if (a->file != b->file) return a->file > b->file;
    if (a->line != b->line) return a->line < b->line;
    return a->order < b->order;
}

}  // namespace

bool AcceptsTag(LookupMode mode, char tag) {
    switch (mode) {
    case LookupMode::General:
        return tag != 'U' && tag != 'T' && tag != 'S' && tag != 'V';
    case LookupMode::AdjectivalNounEnding:
        return tag == 'U';
    case LookupMode::AdjectiveEnding:
        return tag == 'T';
    case LookupMode::VerbEnding:
        return tag == 'S';
    case LookupMode::PrefixVerb:
        return tag == 'V';
    }
    return true;
}

UserText::UserText(std::vector<UserEntry> entries) : entries_(std::move(entries)) {
    for (const UserEntry& e : entries_) {
        const PartCode part = e.Part();
        if (e.hidden || part.Empty() || (e.key.empty() && !EndingTag(part.Tag()))) continue;
        if (e.honorific) {
            honorifics_.push_back(&e);
            continue;
        }
        if (e.kanaName) kanaNames_.insert(e.key);
        auto [it, added] = byKey_.try_emplace(e.key);
        it->second.push_back(&e);
        maxKey_ = std::max(maxKey_, e.key.size());
        if (!e.key.empty()) NoteKey(e.key);
    }
    for (auto& [key, list] : byKey_) {
        std::vector<const UserEntry*> kept;
        for (const UserEntry* e : list) {
            const bool later = std::any_of(list.begin(), list.end(), [e](const UserEntry* f) {
                return f->file > e->file && f->codes->partText == e->codes->partText &&
                       f->registerLevel == e->registerLevel && f->polite == e->polite && f->stative == e->stative;
            });
            if (!later) kept.push_back(e);
        }
        std::stable_sort(kept.begin(), kept.end(), EntryBefore);
        list = std::move(kept);
    }
}

UserText::UserText(const UserText& base, std::vector<UserEntry> entries) : UserText(std::move(entries)) {
    base_ = &base;
    maxKey_ = std::max(maxKey_, base.maxKey_);
    for (auto& [key, list] : byKey_) {
        const auto* below = base.ListOf(key);
        if (below == nullptr) continue;
        list.insert(list.begin(), below->begin(), below->end());
        const auto all = list;
        std::erase_if(list, [&all](const UserEntry* e) {
            return std::any_of(all.begin(), all.end(), [e](const UserEntry* f) {
                return f->file > e->file && f->codes->partText == e->codes->partText &&
                       f->registerLevel == e->registerLevel && f->polite == e->polite && f->stative == e->stative;
            });
        });
        std::stable_sort(list.begin(), list.end(), EntryBefore);
    }
}

const std::vector<const UserEntry*>* UserText::ListOf(std::string_view key) const {
    for (const UserText* index = this; index != nullptr; index = index->base_) {
        if (const auto it = index->byKey_.find(key); it != index->byKey_.end()) return &it->second;
    }
    return nullptr;
}

void UserText::NoteKey(std::string_view key) {
    const char32_t first = text::DecodeRune(key).cp;
    if (first >= kBmp) {
        otherLengths_ |= LengthBit(key.size());
        return;
    }
    if (pages_.empty()) pages_.assign(kBmp / kPage, 0);
    uint16_t& page = pages_[first / kPage];
    if (page == 0) {
        lengths_.resize(lengths_.size() + kPage, 0);
        page = static_cast<uint16_t>(lengths_.size() / kPage);
    }
    lengths_[(page - 1u) * std::size_t{kPage} + first % kPage] |= LengthBit(key.size());
}

uint32_t UserText::LengthsFrom(char32_t first) const {
    if (first >= kBmp) return otherLengths_;
    const uint16_t page = pages_.empty() ? uint16_t{0} : pages_[first / kPage];
    return page == 0 ? 0 : lengths_[(page - 1u) * std::size_t{kPage} + first % kPage];
}

std::size_t UserText::Len() const {
    std::size_t n = base_ ? base_->Len() : 0;
    for (const auto& [key, list] : byKey_) {
        n += list.size();
        if (base_) {
            if (const auto* below = base_->ListOf(key)) n -= below->size();
        }
    }
    return n;
}

const UserEntry* UserText::Honorific(std::string_view text) const {
    const UserEntry* best = base_ ? base_->Honorific(text) : nullptr;
    for (const UserEntry* e : honorifics_) {
        if (text.starts_with(e->key) && (!best || e->key.size() >= best->key.size())) best = e;
    }
    return best;
}

std::vector<const UserEntry*> UserText::Search(std::string_view text, LookupMode mode) const {
    std::vector<const UserEntry*> out;
    if (byKey_.empty()) return base_ ? base_->Search(text, mode) : out;
    std::vector<std::size_t> ends;
    if (text.empty()) {
        ends.push_back(0);
    } else {
        const char32_t first = text::DecodeRune(text).cp;
        uint32_t lengths = 0;
        for (const UserText* index = this; index != nullptr; index = index->base_) lengths |= index->LengthsFrom(first);
        // maxKey_ covers the keys of base_.
        for (std::size_t i = 0; i < text.size() && i < maxKey_;) {
            i += text::DecodeRune(text.substr(i)).size;
            const uint32_t bit = LengthBit(i);
            if (bit > lengths) break;  // every key is shorter
            if ((lengths & bit) != 0) ends.push_back(i);
        }
    }
    for (std::size_t k = ends.size(); k-- > 0;) {
        const std::string_view key = text.substr(0, ends[k]);
        const auto* list = ListOf(key);
        if (list == nullptr) continue;
        for (const UserEntry* e : *list) {
            if (AcceptsTag(mode, e->Part().Tag())) out.push_back(e);
        }
    }
    return out;
}

std::vector<std::size_t> UserText::KanaNamesAt(std::string_view text) const {
    std::vector<std::size_t> out;
    if (kanaNames_.empty() || text.empty()) return out;
    const uint32_t lengths = LengthsFrom(text::DecodeRune(text).cp);
    for (std::size_t i = 0; i < text.size() && i < maxKey_;) {
        i += text::DecodeRune(text.substr(i)).size;
        const uint32_t bit = LengthBit(i);
        if (bit > lengths) break;  // every key is shorter
        if ((lengths & bit) != 0 && kanaNames_.contains(text.substr(0, i))) out.push_back(i);
    }
    return out;
}

bool UserText::KeyPast(std::string_view text, std::size_t past) const {
    if (byKey_.empty()) return base_ != nullptr && base_->KeyPast(text, past);
    for (std::size_t i = 0; i < text.size() && i < maxKey_;) {
        i += text::DecodeRune(text.substr(i)).size;
        if (i <= past) continue;
        const std::string_view key = text.substr(0, i);
        if (ListOf(key) != nullptr) return true;
    }
    return false;
}

}  // namespace hdTrans::dict
