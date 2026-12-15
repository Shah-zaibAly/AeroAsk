
#pragma once
// autocomplete.hpp -- query suggestions while the user types (target: under 100 ms, 3 to 5 suggestions).
//
// DATA STRUCTURE: a TRIE (prefix tree) over the words of the lexicon.
//   Every node stands for a prefix ("st", "sta", "stal", ...). Every node ALSO stores the ids of the
//   best few words (highest document frequency) that start with its prefix, computed ONCE when the
//   trie is built. So answering a prefix costs only "walk down the trie, one step per typed letter"
//   -- the time does not depend on the size of the lexicon (or of the dataset).
//
// "QUERY PATTERNS": the engine remembers the queries that found results (and how often). Suggestions
//   that complete a previously used query are shown first, then lexicon words.
//
// MULTI-WORD INPUT: only the last, partly typed word is completed:  "angle of att" -> "angle of attack".
//
// MEMORY: nodes use a compact first-child / next-sibling layout (32 bytes per node).
 
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
 
namespace aero {
 
class Autocomplete {
public:
    static const size_t TOP = 5;      // suggestions remembered per node
 
    // words[i] is the text of word i, df[i] = in how many documents it occurs.
    void build(const std::vector<std::string>& words, const std::vector<uint32_t>& df) {
        words_ = words;
        df_ = df;
        nodes_.clear();
        nodes_.emplace_back();                                  // node 0 = root (empty prefix)
        for (uint32_t i = 0; i < words_.size(); i++) insert(i);
        fill_top(0);
    }
 
    size_t node_count() const { return nodes_.size(); }
