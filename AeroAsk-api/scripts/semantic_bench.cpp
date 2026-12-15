// semantic_bench.cpp
// Standalone smoke benchmark for AeroAsk's existing SemanticIndex implementation.
// Usage: semantic_bench <embeddings.vec> <query-term> [query-term ...]
//
// The embedding file is expected to contain: word v1 v2 ... vD
// It may optionally start with: <vocabulary_size> <dimension>
//
// NOTE: An empty needed-terms set loads the complete embedding vocabulary so
// that nearest neighbours can be discovered. Use a suitably sized model.

#include "semantic_embedding.hpp"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <unordered_set>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: semantic_bench <embeddings.vec> <query-term> [query-term ...]\n";
        return 1;
    }

    const std::filesystem::path embedding_path = argv[1];
    std::vector<std::string> query_terms;
    for (int i = 2; i < argc; ++i) query_terms.emplace_back(argv[i]);

    cord19::SemanticIndex index;
    const std::unordered_set<std::string> needed_terms; // empty = load all terms

    const auto load_start = std::chrono::steady_clock::now();
    const bool loaded = index.load_from_text(embedding_path, needed_terms);
    const auto load_end = std::chrono::steady_clock::now();

    const double load_ms =
        std::chrono::duration<double, std::milli>(load_end - load_start).count();

    if (!loaded) {
        std::cerr << "Could not load usable embeddings from: " << embedding_path << "\n";
        return 2;
    }

    const auto query_start = std::chrono::steady_clock::now();
    const auto expanded = index.expand(query_terms, 3, 5, 0.45f, 0.6f, 40);
    const auto query_end = std::chrono::steady_clock::now();

    const double query_ms =
        std::chrono::duration<double, std::milli>(query_end - query_start).count();

    std::cout << std::fixed << std::setprecision(3);
    std::cout << "Semantic embedding smoke benchmark\n"
              << "-----------------------------------\n"
              << "Embedding file: " << embedding_path.string() << "\n"
              << "Vocabulary loaded: " << index.terms.size() << "\n"
              << "Vector dimensions: " << index.dim << "\n"
              << "Load time: " << load_ms << " ms\n"
              << "Expansion time: " << query_ms << " ms\n"
              << "Input query:";
    for (const auto& term : query_terms) std::cout << " " << term;
    std::cout << "\nExpanded terms (weight):\n";

    for (const auto& item : expanded) {
        std::cout << "  " << item.first << " (" << item.second << ")\n";
    }

    std::cout << "\nStatus: " << (index.enabled ? "semantic expansion enabled" : "disabled") << "\n";
    return 0;
}
