#pragma once
// aero_engine.hpp -- the search engine core (word query -> ranked results).
//
// HOW A QUERY TRAVELS
//   1. WORDS     : the query is cut into lowercase words with the same tokenizer used at index time;
//                  stop words and 1-letter words are dropped (they are not in the index).
//   2. LEXICON   : each word is turned into a word id. Words that are not in the lexicon are "unknown".
//   3. POSTINGS  : for every known word the posting list (document id, weighted tf) is fetched from the
//                  BARRELS through BarrelStore. Only the barrels these words live in are loaded.
//   4. AND       : documents that contain ALL the words are found by intersecting the lists, starting from
//                  the SHORTEST list and binary-searching the longer ones (so adding words never slows
//                  the query much). If there is no such document (or a word is unknown) we fall back to
//                  OR: documents containing at least one word (matched = "any").
//   5. SCORE     : BM25 per word, summed, then multiplied by a metadata boost
//                  (votes, views, recency). All weights are in RankWeights below -- tune them!
//   6. PAGE      : partial sort for the requested page only; `found` is the total number of matches.
//   7. JSON      : snippets are read from text.bin (offset and length from postmeta.bin) only for the
//                  documents on the requested page.
//
// Files read (all in the segment folder): terms.bin, docs.bin, stats.bin, postmeta.bin, text.bin,
// and barrels/ (written by barrelbuilder).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "barrel_store.hpp"
#include "indexio.hpp"
#include "textutil.hpp"

namespace aero {

namespace fs = std::filesystem;
using barrels::Posting;

// What we remember about each document (loaded from postmeta.bin).
struct DocMeta {
    uint32_t post_id = 0;
    uint32_t type = 0;            // 1 = question, 2 = answer
    uint32_t parent_id = 0;       // answers: id of their question
    int32_t  votes = 0;           // Stack Exchange score
    uint32_t views = 0;           // questions only; answers inherit their question's views
    uint32_t answers = 0;
    uint32_t comments = 0;
    int32_t  created_days = 0;    // days since 1970-01-01
    uint64_t text_off = 0;        // where the plain text is in text.bin
    uint32_t text_len = 0;
    std::string owner, license, tags;   // tags are space separated
};

// All the numbers that decide the ranking. Change them, rerun a few queries, compare.
struct RankWeights {
    double k1 = 1.2;        // BM25: how fast repeating a word stops helping
    double b = 0.75;        // BM25: how much long documents are penalised
    double votes = 0.15;    // boost per ln(1 + votes)
    double views = 0.05;    // boost per ln(1 + views)
    double recency = 0.10;  // newest post gets +10%, oldest +0%
};

struct Hit {
    uint32_t doc = 0;
    double score = 0;       // final score = bm25 * boost
    double bm25 = 0;
};

struct SearchResult {
    std::string query;
    std::vector<std::string> terms;     // known words that were searched
    std::vector<std::string> unknown;   // words that are not in the lexicon
    std::string matched = "none";       // "all" = every word matched, "any" = OR fallback, "none"
    uint64_t found = 0;                 // total matches (not just this page)
    uint32_t page = 1, size = 10;
    double search_ms = 0;
    std::vector<Hit> hits;              // only the hits of the requested page
};

class Engine {
public:
    RankWeights weights;

    // seg = folder with the index files. cache_barrels = how many barrels may stay in RAM.
    bool load(const fs::path& seg, size_t cache_barrels, std::string& err) {
        seg_ = seg;
        {   // lexicon: word -> id
            std::ifstream in(seg / "terms.bin", std::ios::binary);
            if (!in) { err = "Cannot open terms.bin"; return false; }
            uint32_t n = read_u32(in);
            lexicon_.reserve((size_t)n * 2);
            for (uint32_t id = 0; id < n; id++) lexicon_.emplace(read_string(in), id);
        }
        {   // docs.bin: id string, title, (unused), length
            std::ifstream in(seg / "docs.bin", std::ios::binary);
            if (!in) { err = "Cannot open docs.bin"; return false; }
            uint32_t n = read_u32(in);
            titles_.resize(n);
            doc_len_.resize(n);
            for (uint32_t i = 0; i < n; i++) {
                read_string(in);
                titles_[i] = read_string(in);
                read_string(in);
                doc_len_[i] = read_u32(in);
            }
        }
        {   // stats.bin: number of documents, average length
            std::ifstream in(seg / "stats.bin", std::ios::binary);
            if (!in) { err = "Cannot open stats.bin"; return false; }
            read_u32(in);
            avgdl_ = read_f32(in);
            if (avgdl_ <= 0) avgdl_ = 1;
        }
        {   // postmeta.bin: ranking and display metadata
            std::ifstream in(seg / "postmeta.bin", std::ios::binary);
            if (!in) { err = "Cannot open postmeta.bin"; return false; }
            uint32_t n = read_u32(in);
            meta_.resize(n);
            for (uint32_t i = 0; i < n; i++) {
                DocMeta& m = meta_[i];
                m.post_id = read_u32(in);
                m.type = read_u32(in);
                m.parent_id = read_u32(in);
                m.votes = (int32_t)read_u32(in);
                m.views = read_u32(in);
                m.answers = read_u32(in);
                m.comments = read_u32(in);
                m.created_days = (int32_t)read_u32(in);
                m.text_off = read_u64(in);
                m.text_len = read_u32(in);
                m.owner = read_string(in);
                m.license = read_string(in);
                m.tags = read_string(in);
            }
            if (!in) { err = "postmeta.bin is damaged"; return false; }
        }
        if (meta_.size() != titles_.size()) { err = "docs.bin and postmeta.bin disagree"; return false; }

        min_days_ = 1 << 30; max_days_ = 0;
        for (const DocMeta& m : meta_) {
            if (m.created_days <= 0) continue;
            min_days_ = std::min(min_days_, m.created_days);
            max_days_ = std::max(max_days_, m.created_days);
        }
        if (max_days_ <= min_days_) { min_days_ = 0; max_days_ = 1; }

        if (!store_.open(seg / "barrels", cache_barrels)) {
            err = "Cannot open barrels (run barrels.bat build first)";
            return false;
        }
        text_.open(seg / "text.bin", std::ios::binary);
        if (!text_) { err = "Cannot open text.bin"; return false; }
        return true;
    }

    uint32_t num_docs() const { return (uint32_t)titles_.size(); }
    uint32_t num_terms() const { return (uint32_t)lexicon_.size(); }
    barrels::BarrelStore& store() { return store_; }

private:
    fs::path seg_;
    std::unordered_map<std::string, uint32_t> lexicon_;
    std::vector<std::string> titles_;
    std::vector<uint32_t> doc_len_;
    std::vector<DocMeta> meta_;
    double avgdl_ = 1;
    int32_t min_days_ = 0, max_days_ = 1;
    barrels::BarrelStore store_;
    std::ifstream text_;
};
}// namespace aero
