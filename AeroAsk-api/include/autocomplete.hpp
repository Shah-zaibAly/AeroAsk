
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace aero {

class Autocomplete {
public:
    static const size_t TOP = 5;

    // words[i] is the text of word i, df[i] = in how many documents it occurs.
    void build(const std::vector<std::string>& words, const std::vector<uint32_t>& df) {
        words_ = words;
        df_ = df;
        nodes_.clear();
        nodes_.emplace_back();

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

        std::string head = s.substr(0, cut);
        head.erase(0, head.find_first_not_of(' '));

        std::string part = s.substr(cut);

        // lexicon words that start with the last word
        if (!part.empty()) {
            uint32_t v = 0;
            bool ok = true;

            for (char c : part) {
                uint32_t n = nodes_[v].child;

                while (n && nodes_[n].c != c) n = nodes_[n].sibling;

                if (!n) {
                    ok = false;
                    break;
                }

                v = n;
            }

            if (ok)
                for (size_t i = 0; i < nodes_[v].n && out.size() < k; i++) {
                    std::string cand = head + words_[nodes_[v].top[i]];

                    if (std::find(out.begin(), out.end(), cand) == out.end())
                        out.push_back(cand);
                }
        }

        if (out.size() > k) out.resize(k);

        return out;
    }

private:
    struct Node {
        char c = 0;
        uint32_t child = 0;
        uint32_t sibling = 0;
        int32_t word = -1;
        uint8_t n = 0;
        uint32_t top[TOP] = {0, 0, 0, 0, 0};
    };

    static std::string lower(std::string s) {
        for (char& c : s) c = (char)std::tolower((unsigned char)c);
        return s;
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

    bool better(uint32_t a, uint32_t b) const {
        return df_[a] != df_[b] ? df_[a] > df_[b] : words_[a] < words_[b];
    }

    void fill_top(uint32_t v) {
        std::vector<uint32_t> cand;

        if (nodes_[v].word >= 0)
            cand.push_back((uint32_t)nodes_[v].word);

        for (uint32_t c = nodes_[v].child; c; c = nodes_[c].sibling) {
            fill_top(c);
            for (size_t i = 0; i < nodes_[c].n; i++)
                cand.push_back(nodes_[c].top[i]);
        }

        std::sort(cand.begin(), cand.end(),
            [&](uint32_t a, uint32_t b) { return better(a, b); });

        if (cand.size() > TOP) cand.resize(TOP);

        nodes_[v].n = (uint8_t)cand.size();

        for (size_t i = 0; i < cand.size(); i++)
            nodes_[v].top[i] = cand[i];
    }

    std::vector<Node> nodes_;
    std::vector<std::string> words_;
    std::vector<uint32_t> df_;
};

} // namespace aero
