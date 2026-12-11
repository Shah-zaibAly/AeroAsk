// barrel_lookup.cpp -- demo: which barrels does a query touch?
//
// Usage: barrel_lookup <BARREL_DIR> <SEGMENT_DIR> <word> [word ...]
// Example: barrel_lookup data\segment\barrels data\segment stall aircraft wing stall
//
// For every word it prints the word id, the barrel it lives in, its document frequency, and whether
// the barrel had to be LOADED from disk or was already in the cache. At the end it shows how little
// of the index was actually loaded.

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "barrel_store.hpp"
#include "indexio.hpp"
#include "textutil.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
    if (argc < 4) { std::cerr << "Usage: barrel_lookup <BARREL_DIR> <SEGMENT_DIR> <word> [word ...]\n"; return 1; }
    fs::path bdir = argv[1], seg = argv[2];

    barrels::BarrelStore store;
    if (!store.open(bdir, 4)) { std::cerr << "Cannot open " << (bdir / "barrel_dir.bin") << " (run barrelbuilder first)\n"; return 1; }

    std::unordered_map<std::string, uint32_t> lexicon;           // word -> id
    {
        std::ifstream in(seg / "terms.bin", std::ios::binary);
        uint32_t n = read_u32(in);
        lexicon.reserve((size_t)n * 2);
        for (uint32_t id = 0; id < n; id++) lexicon.emplace(read_string(in), id);
    }
    std::vector<std::string> title;
    {
        std::ifstream in(seg / "docs.bin", std::ios::binary);
        uint32_t nd = read_u32(in);
        title.resize(nd);
        for (uint32_t i = 0; i < nd; i++) { read_string(in); title[i] = read_string(in); read_string(in); read_u32(in); }
    }

    std::cout << "cache limit: 4 barrels\n\n";
    for (int a = 3; a < argc; a++) {
        std::string word = to_lower_ascii(argv[a]);
        auto it = lexicon.find(word);
        if (it == lexicon.end()) { std::cout << "\"" << word << "\": not in the lexicon\n\n"; continue; }
        uint32_t id = it->second;

        barrels::Stats before = store.stats();
        auto t0 = std::chrono::steady_clock::now();
        std::vector<barrels::Posting> posts;
        store.get(id, posts);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        bool hit = store.stats().hits > before.hits;

        std::cout << "\"" << word << "\"  termId " << id << "  barrel " << store.barrel_of(id)
                  << "  df " << store.df(id) << "  -> barrel "
                  << (hit ? "already in cache (hit)" : "LOADED from disk (miss)") << "  [" << ms << " ms]\n";
        std::sort(posts.begin(), posts.end(), [](const barrels::Posting& x, const barrels::Posting& y) { return x.tf > y.tf; });
        for (size_t i = 0; i < posts.size() && i < 3; i++)
            std::cout << "    doc " << posts[i].doc << "  tf=" << posts[i].tf << "  " << title[posts[i].doc] << "\n";
        std::cout << "\n";
    }

    uint64_t total = 0;
    for (const auto& f : fs::directory_iterator(bdir))
        if (f.path().filename().string().rfind("barrel_0", 0) == 0) total += fs::file_size(f.path());
    barrels::Stats s = store.stats();
    std::cout << "barrels loaded from disk: " << s.misses << " of " << store.barrel_count()
              << "   cache hits: " << s.hits << "   evictions: " << s.evictions << "\n"
              << "bytes read from disk: " << s.bytes_loaded / 1024 << " KB   (whole inverted index: "
              << total / 1024 << " KB)\n"
              << "barrels in memory now: " << store.cached_barrels() << "  (" << store.cached_bytes() / 1024 << " KB)\n";
    return 0;
}
