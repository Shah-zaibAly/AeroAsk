
#pragma once
// barrel_store.hpp -- LOADS barrels on demand.
//
// How a query uses it:
//   1. The caller turns a word into a term id (using the lexicon).
//   2. store.get(termId, postings) looks the id up in the DIRECTORY (always in RAM, ~1.6 MB)
//      to learn which barrel holds that word and where.
//   3. If that barrel is not in memory yet it is read from disk (a "miss"); otherwise it is
//      already cached (a "hit"). Only barrels that queries actually need are ever loaded.
//   4. The cache holds at most `max_cached_barrels` barrels. When it is full, the barrel that
//      was used LONGEST AGO is dropped (LRU = least recently used). So RAM use has a hard cap.
//
// Thread safety: every public call takes a mutex, so the engine can call it from several
// request threads.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "indexio.hpp"

namespace barrels {

struct Posting {
    uint32_t doc;   // document id (position in docs.bin)
    uint32_t tf;    // weighted term frequency (title/tags count more than body)
};

struct DirEntry {
    uint32_t barrel = 0;
    uint64_t offset = 0;   // byte offset inside the barrel file
    uint32_t df = 0;       // number of postings (document frequency)
};

struct Stats {
    uint64_t hits = 0;          // barrel was already in memory
    uint64_t misses = 0;        // barrel had to be read from disk
    uint64_t evictions = 0;     // barrels dropped to respect the cache limit
    uint64_t bytes_loaded = 0;  // total bytes read from barrel files
};

class BarrelStore {
public:
    // dir = the folder that contains barrel_dir.bin and barrel_000.bin ...
    bool open(const std::filesystem::path& dir, size_t max_cached_barrels = 8) {
        std::lock_guard<std::mutex> lock(m_);
        dir_ = dir;
        max_cached_ = max_cached_barrels < 1 ? 1 : max_cached_barrels;
        std::ifstream in(dir / "barrel_dir.bin", std::ios::binary);
        if (!in) return false;
        barrel_count_ = read_u32(in);
        uint32_t T = read_u32(in);
        entries_.assign(T, DirEntry{});
        for (uint32_t t = 0; t < T; t++) {
            entries_[t].barrel = read_u32(in);
            entries_[t].offset = read_u64(in);
            entries_[t].df     = read_u32(in);
        }
        return (bool)in;
    }

    uint32_t num_terms() const { return (uint32_t)entries_.size(); }
    uint32_t barrel_count() const { return barrel_count_; }
    uint32_t df(uint32_t term_id) const { return term_id < entries_.size() ? entries_[term_id].df : 0; }
    uint32_t barrel_of(uint32_t term_id) const { return term_id < entries_.size() ? entries_[term_id].barrel : 0; }

    // Copies the posting list of `term_id` into `out` (sorted by document id).
    // Returns false if the id is unknown or the barrel file is damaged.
    bool get(uint32_t term_id, std::vector<Posting>& out) {
        std::lock_guard<std::mutex> lock(m_);
        out.clear();
        if (term_id >= entries_.size()) return false;
        const DirEntry& e = entries_[term_id];
        if (e.df == 0) return true;
        const std::vector<char>* data = load_barrel(e.barrel);
        if (!data) return false;
        uint64_t len = (uint64_t)e.df * sizeof(Posting);
        if (e.offset + len > data->size()) return false;
        out.resize(e.df);
        std::memcpy(out.data(), data->data() + e.offset, (size_t)len);
        return true;
    }

    Stats stats() const { std::lock_guard<std::mutex> lock(m_); return stats_; }
    size_t cached_barrels() const { std::lock_guard<std::mutex> lock(m_); return cache_.size(); }
    uint64_t cached_bytes() const { std::lock_guard<std::mutex> lock(m_); return cached_bytes_; }

private:
    struct Slot {
        std::vector<char> data;
        std::list<uint32_t>::iterator pos;   // position in the LRU list
    };

    const std::vector<char>* load_barrel(uint32_t b) {
        auto it = cache_.find(b);
        if (it != cache_.end()) {                       // HIT: mark as most recently used
            stats_.hits++;
            lru_.splice(lru_.begin(), lru_, it->second.pos);
            return &it->second.data;
        }
        stats_.misses++;                                // MISS: read the whole barrel file
        char name[32];
        std::snprintf(name, sizeof(name), "barrel_%03u.bin", b);
        std::ifstream in(dir_ / name, std::ios::binary | std::ios::ate);
        if (!in) return nullptr;
        Slot slot;
        slot.data.resize((size_t)in.tellg());
        in.seekg(0);
        in.read(slot.data.data(), (std::streamsize)slot.data.size());
        stats_.bytes_loaded += slot.data.size();
        cached_bytes_ += slot.data.size();
        lru_.push_front(b);
        slot.pos = lru_.begin();
        auto ins = cache_.emplace(b, std::move(slot));

        while (cache_.size() > max_cached_) {           // over the limit: drop least recently used
            uint32_t victim = lru_.back();
            cached_bytes_ -= cache_[victim].data.size();
            cache_.erase(victim);
            lru_.pop_back();
            stats_.evictions++;
        }
        return &ins.first->second.data;
    }

    mutable std::mutex m_;
    std::filesystem::path dir_;
    uint32_t barrel_count_ = 0;
    size_t max_cached_ = 8;
    std::vector<DirEntry> entries_;
    std::unordered_map<uint32_t, Slot> cache_;
    std::list<uint32_t> lru_;                           // front = most recently used
    Stats stats_;
    uint64_t cached_bytes_ = 0;
};

} // namespace barrels
