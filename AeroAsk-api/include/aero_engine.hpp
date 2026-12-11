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

    SearchResult search() {}
   
    std::vector<Hit> intersect_and_score() const {}

    // Documents that contain AT LEAST ONE word; documents with more words simply score higher.
    std::vector<Hit> union_and_score() const {}

};
}
