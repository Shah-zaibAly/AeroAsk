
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


    // Remember a query that found results (called by the engine after a successful search).
    void record_query(const std::string& query) {
        std::string q = trim(lower(query));
        if (q.empty() || q.size() > 120) return;
        std::lock_guard<std::mutex> lock(m_);
        if (history_.size() >= 5000 && history_.find(q) == history_.end()) return;   // cap the memory
        history_[q]++;
    }

private:
    struct Node {
        char c = 0;
        uint32_t child = 0;                 // first child (0 = none; the root is never a child)
        uint32_t sibling = 0;               // next node with the same parent
        int32_t word = -1;                  // index of the word that ends exactly here
        uint8_t n = 0;                      // how many of top[] are filled
        uint32_t top[TOP] = {0, 0, 0, 0, 0};
    };

    static std::string lower(std::string s) {
        for (char& c : s) c = (char)std::tolower((unsigned char)c);
        return s;
    }
    static std::string trim(const std::string& s) {
        size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
        return a == std::string::npos ? "" : s.substr(a, b - a + 1);
    }

    void insert(uint32_t w) {
        uint32_t cur = 0;
        for (char c : words_[w]) {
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
        }
        nodes_[cur].word = (int32_t)w;
    }

    void update_top(uint32_t v, uint32_t w) {                 // offer word w to node v's best list
        std::vector<uint32_t> cand(nodes_[v].top, nodes_[v].top + nodes_[v].n);
        cand.push_back(w);
        std::sort(cand.begin(), cand.end(), [&](uint32_t a, uint32_t b) { return better(a, b); });
        if (cand.size() > TOP) cand.resize(TOP);
        nodes_[v].n = (uint8_t)cand.size();
        for (size_t i = 0; i < cand.size(); i++) nodes_[v].top[i] = cand[i];
    }

    bool better(uint32_t a, uint32_t b) const {      // higher document frequency first, then alphabetical
        return df_[a] != df_[b] ? df_[a] > df_[b] : words_[a] < words_[b];
    }

    // Post-order: a node's best words = best of (its own word, the best words of its children).
    void fill_top(uint32_t v) {
        std::vector<uint32_t> cand;
        if (nodes_[v].word >= 0) cand.push_back((uint32_t)nodes_[v].word);
        for (uint32_t c = nodes_[v].child; c; c = nodes_[c].sibling) {
            fill_top(c);
            for (size_t i = 0; i < nodes_[c].n; i++) cand.push_back(nodes_[c].top[i]);
        }
        std::sort(cand.begin(), cand.end(), [&](uint32_t a, uint32_t b) { return better(a, b); });
        if (cand.size() > TOP) cand.resize(TOP);
        nodes_[v].n = (uint8_t)cand.size();
        for (size_t i = 0; i < cand.size(); i++) nodes_[v].top[i] = cand[i];
    }

    std::vector<Node> nodes_;
    std::vector<std::string> words_;
    std::vector<uint32_t> df_;
    mutable std::mutex m_;
    std::unordered_map<std::string, uint32_t> history_;
};

} // namespace aero

