#pragma once
// Semantic-assisted retrieval for AeroAsk.
// Uses AeroAsk's existing BM25 engine plus the project's static word embeddings.
// Fusion is Reciprocal Rank Fusion (RRF); the original BM25 result list remains
// a ranking source, so semantic expansion cannot completely replace exact search.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "aero_engine.hpp"
#include "semantic_embedding.hpp"

namespace aero {

class SemanticSearch {
public:
    bool load(const fs::path& segment_dir, const fs::path& embedding_file,
              std::string& error) {
        std::ifstream in(segment_dir / "terms.bin", std::ios::binary);
        if (!in) { error = "Cannot open terms.bin while loading semantic vocabulary"; return false; }

        uint32_t count = read_u32(in);
        if (!in || count > 100000000u) {
            error = "Invalid term count in terms.bin";
            return false;
        }

        std::unordered_set<std::string> vocabulary;
        vocabulary.reserve(static_cast<size_t>(count) * 2);
        for (uint32_t i = 0; i < count; ++i) {
            std::string term = read_string(in);
            if (!in) { error = "terms.bin ended unexpectedly"; return false; }
            vocabulary.insert(std::move(term));
        }

        if (!semantic_.load_from_text(embedding_file, vocabulary)) {
            error = "Could not load any matching embeddings from " + embedding_file.string();
            return false;
        }
        enabled_ = true;
        return true;
    }

    bool enabled() const { return enabled_ && semantic_.enabled; }
    size_t loaded_vectors() const { return semantic_.terms.size(); }
    int dimensions() const { return semantic_.dim; }

    SearchResult search(Engine& engine, const std::string& query,
                        uint32_t page = 1, uint32_t size = 10,
                        int per_term = 3, int global_topk = 5,
                        float min_similarity = 0.55f,
                        float alpha = 0.60f) const {
        const auto started = std::chrono::steady_clock::now();
        page = page < 1 ? 1 : page;
        size = size < 1 ? 10 : (size > 100 ? 100 : size);

        SearchResult base = engine.search(query, 1, 100);
        if (!enabled()) {
            base.page = page;
            base.size = size;
            paginate(base, page, size);
            return base;
        }

        std::vector<std::string> tokens;
        std::unordered_set<std::string> seen;
        for (const auto& token : tokenize(query)) {
            if (token.size() >= 2 && !is_stopword(token) && seen.insert(token).second)
                tokens.push_back(token);
        }

        auto expanded = semantic_.expand(tokens, per_term, global_topk,
                                         min_similarity, alpha, 40);
        std::string expanded_query = query;
        for (const auto& item : expanded) {
            if (item.second >= 0.999f) continue; // original query term
            if (seen.insert(item.first).second) expanded_query += " " + item.first;
        }

        SearchResult semantic_results = expanded_query == query
            ? base : engine.search(expanded_query, 1, 100);

        // RRF merges ranks rather than raw BM25 scores (the score scales differ).
        constexpr double kRrf = 60.0;
        constexpr double original_weight = 1.25;
        std::unordered_map<uint32_t, double> fused;
        fused.reserve(base.hits.size() + semantic_results.hits.size());

        for (size_t i = 0; i < base.hits.size(); ++i)
            fused[base.hits[i].doc] += original_weight / (kRrf + double(i + 1));
        for (size_t i = 0; i < semantic_results.hits.size(); ++i)
            fused[semantic_results.hits[i].doc] += 1.0 / (kRrf + double(i + 1));

        std::vector<Hit> merged;
        merged.reserve(fused.size());
        for (const auto& kv : fused) merged.push_back(Hit{kv.first, kv.second, 0.0});
        std::sort(merged.begin(), merged.end(), [](const Hit& a, const Hit& b) {
            return a.score != b.score ? a.score > b.score : a.doc < b.doc;
        });

        SearchResult result = base;
        result.query = query;
        result.matched = merged.empty() ? "none" : "semantic_hybrid";
        result.found = merged.size();
        result.hits = std::move(merged);
        result.page = page;
        result.size = size;
        paginate(result, page, size);
        result.search_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - started).count();
        return result;
    }

private:
    cord19::SemanticIndex semantic_;
    bool enabled_ = false;

    static void paginate(SearchResult& r, uint32_t page, uint32_t size) {
        const size_t begin = static_cast<size_t>(page - 1) * size;
        if (begin >= r.hits.size()) {
            r.hits.clear();
        } else {
            const size_t end = std::min(r.hits.size(), begin + size);
            std::vector<Hit> page_hits(r.hits.begin() + static_cast<std::ptrdiff_t>(begin),
                                       r.hits.begin() + static_cast<std::ptrdiff_t>(end));
            r.hits.swap(page_hits);
        }
        r.page = page;
        r.size = size;
    }
};

} // namespace aero
