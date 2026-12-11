// barrel_bench.cpp -- measures query speed and memory with the barrel store.
//
// Usage: barrel_bench <BARREL_DIR> <SEGMENT_DIR> [cache_barrels=8] [queries_per_length=200]
//
// For query lengths 1..5 it runs random multi-word AND queries (mostly common words, like real users):
//   fetch each word's postings from the barrels, then intersect the lists starting from the SHORTEST one.
// Pass 1 starts with an empty cache (cold); pass 2 repeats the same queries (warm).
// It prints average / 95th percentile / worst time per query and the cache statistics.
// Targets from the project: 1 word < 500 ms, 5 words < 1500 ms, RAM <= 2 GB.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#include "barrel_store.hpp"

namespace fs = std::filesystem;
using barrels::Posting;

// Intersection of several sorted posting lists: start with the shortest, keep only docs found in all.
static size_t intersect_count(std::vector<std::vector<Posting>>& lists) {
    std::sort(lists.begin(), lists.end(), [](const std::vector<Posting>& a, const std::vector<Posting>& b) {
        return a.size() < b.size();
    });
    std::vector<uint32_t> cur;
    for (const Posting& p : lists[0]) cur.push_back(p.doc);
    for (size_t k = 1; k < lists.size() && !cur.empty(); k++) {
        std::vector<uint32_t> next;
        size_t j = 0;
        const std::vector<Posting>& L = lists[k];
        for (uint32_t d : cur) {
            while (j < L.size() && L[j].doc < d) j++;
            if (j == L.size()) break;
            if (L[j].doc == d) next.push_back(d);
        }
        cur.swap(next);
    }
    return cur.size();
}

static double percentile(std::vector<double> v, double p) {
    std::sort(v.begin(), v.end());
    size_t idx = (size_t)std::ceil(p * (double)v.size());
    if (idx > 0) idx--;
    return v[std::min(idx, v.size() - 1)];
}

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "Usage: barrel_bench <BARREL_DIR> <SEGMENT_DIR> [cache_barrels] [queries_per_length]\n"; return 1; }
    fs::path bdir = argv[1];
    size_t cache_barrels = (argc > 3) ? (size_t)std::atoi(argv[3]) : 8;
    int per_len = (argc > 4) ? std::atoi(argv[4]) : 200;

    barrels::BarrelStore store;
    if (!store.open(bdir, cache_barrels)) { std::cerr << "Cannot open barrel_dir.bin in " << bdir << "\n"; return 1; }

    // Query words: 80% from common words (df >= 100), 20% from any word. Fixed seed = repeatable.
    std::vector<uint32_t> common, any;
    for (uint32_t t = 0; t < store.num_terms(); t++) {
        if (store.df(t) == 0) continue;
        any.push_back(t);
        if (store.df(t) >= 100) common.push_back(t);
    }
    if (common.size() < 20) common = any;
    std::mt19937 rng(42);
    std::vector<std::vector<std::vector<uint32_t>>> queries(6);   // queries[len] = list of queries
    for (int len = 1; len <= 5; len++)
        for (int q = 0; q < per_len; q++) {
            std::vector<uint32_t> terms;
            for (int w = 0; w < len; w++) {
                const std::vector<uint32_t>& pool = (rng() % 5 == 0) ? any : common;
                terms.push_back(pool[rng() % pool.size()]);
            }
            queries[len].push_back(terms);
        }

    uint64_t total = 0;
    for (const auto& f : fs::directory_iterator(bdir))
        if (f.path().filename().string().rfind("barrel_0", 0) == 0) total += fs::file_size(f.path());
    std::cout << "barrels: " << store.barrel_count() << "   words: " << store.num_terms()
              << "   inverted index on disk: " << total / 1048576.0 << " MB\n"
              << "cache limit: " << cache_barrels << " barrels   queries per length: " << per_len << "\n";

    for (int pass = 1; pass <= 2; pass++) {
        std::cout << "\nPASS " << pass << (pass == 1 ? " (cold cache)" : " (warm cache)") << "\n"
                  << std::setw(8) << "words" << std::setw(12) << "avg ms" << std::setw(12) << "p95 ms"
                  << std::setw(12) << "worst ms" << std::setw(14) << "avg matches" << "\n";
        for (int len = 1; len <= 5; len++) {
            std::vector<double> times;
            double matches = 0;
            for (const auto& terms : queries[len]) {
                auto t0 = std::chrono::steady_clock::now();
                std::vector<std::vector<Posting>> lists(terms.size());
                for (size_t i = 0; i < terms.size(); i++) store.get(terms[i], lists[i]);
                matches += (double)intersect_count(lists);
                times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            }
            double avg = 0;
            for (double x : times) avg += x;
            avg /= (double)times.size();
            std::cout << std::fixed << std::setprecision(3) << std::setw(8) << len << std::setw(12) << avg
                      << std::setw(12) << percentile(times, 0.95) << std::setw(12) << percentile(times, 1.0)
                      << std::setw(14) << std::setprecision(1) << matches / (double)times.size() << "\n";
        }
    }

    barrels::Stats s = store.stats();
    std::cout << "\ncache hits: " << s.hits << "   misses: " << s.misses << "   evictions: " << s.evictions
              << "   hit rate: " << std::setprecision(1) << 100.0 * (double)s.hits / (double)(s.hits + s.misses) << " %\n"
              << "barrels in memory at the end: " << store.cached_barrels() << "  (" << store.cached_bytes() / 1024 << " KB)\n";
    return 0;
}
