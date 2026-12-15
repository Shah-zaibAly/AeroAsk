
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

    // input = everything the user has typed so far.
    std::vector<std::string> suggest(const std::string& input, size_t k = 5) const {
        std::vector<std::string> out;
        std::string s = lower(input);
        size_t cut = s.size();
        while (cut > 0 && std::isalnum((unsigned char)s[cut - 1])) cut--;
        std::string head = s.substr(0, cut);                     // everything before the last word
        head.erase(0, head.find_first_not_of(' '));              // ignore leading spaces
        std::string part = s.substr(cut);                        // the word being typed

        // 1. earlier queries that start with what was typed
        {
            std::lock_guard<std::mutex> lock(m_);
            std::vector<std::pair<uint32_t, const std::string*>> found;
            std::string typed = trim(s);
            if (!typed.empty())
                for (const auto& kv : history_)
                    if (kv.first.size() > typed.size() && kv.first.compare(0, typed.size(), typed) == 0)
                        found.push_back({kv.second, &kv.first});
            std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
                return a.first != b.first ? a.first > b.first : *a.second < *b.second;
            });
            for (size_t i = 0; i < found.size() && out.size() < 2 && out.size() < k; i++) out.push_back(*found[i].second);
        }

        // 2. lexicon words that start with the last word
        if (!part.empty()) {
            uint32_t v = 0;                                      // walk down the trie
            bool ok = true;
            for (char c : part) {
                uint32_t n = nodes_[v].child;
                while (n && nodes_[n].c != c) n = nodes_[n].sibling;
                if (!n) { ok = false; break; }
                v = n;
            }
            if (ok)
                for (size_t i = 0; i < nodes_[v].n && out.size() < k; i++) {
                    std::string cand = head + words_[nodes_[v].top[i]];
                    if (std::find(out.begin(), out.end(), cand) == out.end()) out.push_back(cand);
                }
        }
        if (out.size() > k) out.resize(k);
        return out;
    }

    // Add ONE new word after build() (used when a document with new words is added). Only the nodes on the
    // word's path are touched. The caller must make sure nobody calls suggest() at the same moment.
    void add_word(const std::string& word, uint32_t df) {
        uint32_t idx = (uint32_t)words_.size();
        words_.push_back(word);
        df_.push_back(df);
        uint32_t cur = 0;
        update_top(cur, idx);
        for (char c : word) {
            uint32_t n = nodes_[cur].child;
            while (n && nodes_[n].c != c) n = nodes_[n].sibling;
            if (!n) {
                nodes_.emplace_back();
                n = (uint32_t)nodes_.size() - 1;
                nodes_[n].c = c;
                nodes_[n].sibling = nodes_[cur].child;
                nodes_[cur].child = n;
            }
            cur = n;
            update_top(cur, idx);
        }
        nodes_[cur].word = (int32_t)idx;
    }


