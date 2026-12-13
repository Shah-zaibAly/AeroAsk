#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace aero {

class Autocomplete {
public:
    // words[i] is the text of word i.
    void build(const std::vector<std::string>& words, const std::vector<uint32_t>& df) {
        words_ = words;
        df_ = df;
        nodes_.clear();
        nodes_.emplace_back();

        for (uint32_t i = 0; i < words_.size(); i++) insert(i);
    }

    size_t node_count() const { return nodes_.size(); }

private:
    struct Node {
        char c = 0;
        uint32_t child = 0;
        uint32_t sibling = 0;
        int32_t word = -1;
    };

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

    std::vector<Node> nodes_;
    std::vector<std::string> words_;
    std::vector<uint32_t> df_;
};

} // namespace aero