#include "core/dict/lookup_impl.h"

namespace hdTrans::dict {

namespace {

bool EndingTag(char tag) { return tag == 'S' || tag == 'T' || tag == 'U'; }

}  // namespace

Candidates Snapshot::GetWordInfo(std::string_view text, LookupMode mode, const LookupContext& ctx) const {
    Candidates out;
    if (Healthy()) out = GetWordInfoImpl(text, mode, ctx);
    if (Healthy()) return out;
    const auto fallback = Fallback();
    if (!fallback) return {};
    LookupContext own = ctx;
    own.memo = nullptr;  // of this snapshot
    return fallback->GetWordInfo(text, mode, own);
}

void Snapshot::BaseCandidates(std::string_view text, LookupMode mode, const LookupContext& ctx, std::vector<Candidate>& list,
                              int& found) const {
    if (ctx.read != nullptr || ctx.stems != nullptr) return BaseCandidatesRead(text, mode, ctx, list, found);
    BaseCandidatesOf(text, mode, ctx, list, found, [&](int k, std::string_view, auto&& take) { base_.EachRecord(k, take); });
}

Candidates Snapshot::GetWordInfoImpl(std::string_view text, LookupMode mode, const LookupContext& ctx) const {
    Candidates result;
    std::vector<Candidate>& list = result.list;
    if (ctx.memo != nullptr && text.size() <= LookupMemo::kLongest) {
        LookupMemo::Slot& slot = ctx.memo->At(text, mode);
        if (!slot.set || slot.mode != mode || slot.text != text) {
            BaseCandidates(text, mode, ctx, slot.list, slot.count);
            slot.set = Healthy();
            slot.mode = mode;
            slot.text = text;
        }
        list = slot.list;
        for (Candidate& c : list) {
            if (c.source.data() != nullptr) c.source = text.substr(0, c.source.size());
        }
        result.count = slot.count;
    } else {
        BaseCandidates(text, mode, ctx, list, result.count);
    }

    // Plain and name entries.
    std::vector<const UserEntry*> owned;
    if (ctx.plain) owned = ctx.plain->Search(text, mode);
    NameEntries(text, mode, ctx, owned, result.names);
    // The ruby picks the word of its base, not a name of the name layer with another reading.
    if (ctx.read != nullptr) std::erase_if(result.names, [&](const UserEntry& e) { return ctx.read->contains(e.key); });
    if (!result.names.empty()) {
        // Each name entry (longer keys first) goes before the first plain entry with a
        // shorter key.
        std::vector<const UserEntry*> merged;
        merged.reserve(owned.size() + result.names.size());
        std::size_t i = 0;
        for (const UserEntry& e : result.names) {
            while (i < owned.size() && owned[i]->key.size() >= e.key.size()) merged.push_back(owned[i++]);
            merged.push_back(&e);
        }
        merged.insert(merged.end(), owned.begin() + static_cast<std::ptrdiff_t>(i), owned.end());
        owned = std::move(merged);
    }
    if (ctx.skip.fn) std::erase_if(owned, [&](const UserEntry* e) { return ctx.skip(*e); });

    if (owned.empty()) return result;

    // A base candidate with the key and class digit of an owned entry is dropped (an
    // ending only with its subclass as well), except for end rows: the base
    // candidates stay behind them. Force entries come first among the owned ones;
    // rank[i] is the number of owned entries placed before kept[i].
    std::stable_sort(owned.begin(), owned.end(), [](const UserEntry* a, const UserEntry* b) { return a->force && !b->force; });
    std::vector<Candidate> base;
    base.swap(list);
    list.reserve(base.size() + owned.size());
    std::vector<int> kept, rank;
    int dropped = 0;
    for (std::size_t r = 0; r < base.size(); r++) {
        const Candidate& c = base[r];
        const PartCode rp = c.codes->part;
        bool shadowed = false;
        int n = 0;
        for (const UserEntry* e : owned) {
            const PartCode ep = e->Part();
            if (e->key == c.source && ep.SameClass(rp) && !e->end && (!EndingTag(ep.Tag()) || ep.SameSub(rp))) {
                shadowed = true;
            }
            if (ctx.strategy == Strategy::UserFirst || e->force || e->key.size() >= c.source.size()) n++;
        }
        if (shadowed) {
            dropped++;
            continue;
        }
        kept.push_back(static_cast<int>(r));
        rank.push_back(n);
    }
    for (std::size_t k = 0; k <= owned.size(); k++) {
        for (std::size_t i = 0; i < kept.size(); i++) {
            if (static_cast<std::size_t>(rank[i]) == k) list.push_back(base[static_cast<std::size_t>(kept[i])]);
        }
        if (k < owned.size()) {
            const UserEntry* e = owned[k];
            Candidate c;
            c.source = e->key;
            c.target = e->target;
            c.codes = e->codes;
            c.user = e;
            list.push_back(c);
        }
    }
    result.count += static_cast<int>(owned.size()) - dropped;
    return result;
}

std::vector<Candidate> Snapshot::RetrieveRecords(std::string_view key, LookupMode mode) const {
    std::vector<Candidate> out;
    if (Healthy()) out = RetrieveRecordsImpl(key, mode);
    if (Healthy()) return out;
    const auto fallback = Fallback();
    return fallback ? fallback->RetrieveRecords(key, mode) : std::vector<Candidate>{};
}

std::vector<Candidate> Snapshot::RetrieveRecordsImpl(std::string_view key, LookupMode mode) const {
    const int m = static_cast<int>(mode);
    if (key.empty() && m >= 1 && m <= 3) key = kSentinelKeys[static_cast<std::size_t>(m - 1)];
    std::vector<Candidate> out;
    const int k = base_.Find(key);
    if (k < 0) return out;
    base_.EachRecord(k, [&](const Record& r) {
        Candidate c;
        c.source = key;
        c.target = r.target;
        c.codes = r.codes;
        c.rule = r.rule;
        c.id = r.id;
        out.push_back(c);
        return true;
    });
    return out;
}

std::size_t Snapshot::MemoryBytes() const {
    std::size_t n = sizeof(Snapshot) + codes_.MemoryBytes() + base_.MemoryBytes() + user_.MemoryBytes() +
                    names_.MemoryBytes();
    for (const auto& [key, sp] : places_) n += 64 + key.capacity() + sp.ko.capacity() + sp.person.capacity();
    for (const File& f : plain_) n += sizeof(File) + f.name.capacity() + f.text.capacity();
    for (const UserText* u : {rawPlain_.get(), textPlain_.get(), rawExtraPlain_.get(), textExtraPlain_.get(), kanaText_.get(), kanaFallback_.get()}) {
        if (!u) continue;
        for (const UserEntry& e : u->Entries()) {
            n += sizeof(UserEntry) + 2 * sizeof(void*) + e.key.capacity() + e.target.capacity() + e.negative.capacity();
        }
    }
    for (const auto& [key, list] : senses_) {
        n += 64 + key.capacity();
        for (const userdict::Sense& x : list) {
            n += sizeof(x) + x.key.capacity() + x.target.capacity();
            for (const std::string& t : x.triggers) n += sizeof(t) + t.capacity();
        }
    }
    return n + families_.MemoryBytes();
}

}  // namespace hdTrans::dict
