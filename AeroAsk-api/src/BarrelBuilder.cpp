// BarrelBuilder.cpp
//
// Splits the inverted index into BARRELS (smaller files), as described in the Google paper,
// so a query only has to load the few barrels that contain its words.
//
// Usage
//   barrelbuilder <SEGMENT_DIR> report [N]                       compare the three rules, writes nothing
//   barrelbuilder <SEGMENT_DIR> build <range|hash|balanced> [N]  writes <SEGMENT_DIR>/barrels/
//   (N = number of barrels, default 64)
//
// Needs (written earlier by forwardindex + invertedindex): terms.bin, termdir.bin, inverted.bin
//
// THE RULE: which barrel does a word go to?
//   range    : by word id  (id / ceil(numTerms / N)).  This is the naive rule.
//              Word ids follow first appearance, so the very common words (small ids)
//              all pile up in the first barrels  -> unbalanced.
//   hash     : FNV-1a hash of the word text, modulo N. Spreads words evenly BY COUNT,
//              but one huge word still makes its barrel big.
//   balanced : greedy "largest first": sort words by posting-list size, give each word
//              to the barrel that currently holds the fewest postings. Barrels end up
//              almost the same size.
//
// Files written into <SEGMENT_DIR>/barrels/
//   barrel_000.bin ... : the posting lists of the words in that barrel, back to back.
//                        One posting = u32 docId, u32 weighted tf.
//   barrel_dir.bin     : u32 barrelCount, u32 numTerms, then per termId (in order):
//                        u32 barrel, u64 byteOffset inside that barrel, u32 df   (16 bytes)
//                        The directory is tiny (about 1.6 MB for 98k words) and is always kept in RAM.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <queue>
#include <string>
#include <vector>

#include "indexio.hpp"

namespace fs = std::filesystem;

static const uint32_t POSTING_BYTES = 8;                 // u32 doc + u32 tf

static uint64_t fnv1a(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}

static std::vector<uint32_t> assign_range(uint32_t T, uint32_t N) {
    std::vector<uint32_t> a(T);
    uint32_t per = (T + N - 1) / N;
    if (per == 0) per = 1;
    for (uint32_t t = 0; t < T; t++) a[t] = std::min(t / per, N - 1);
    return a;
}

static std::vector<uint32_t> assign_hash(const std::vector<std::string>& terms, uint32_t N) {
    std::vector<uint32_t> a(terms.size());
    for (size_t t = 0; t < terms.size(); t++) a[t] = (uint32_t)(fnv1a(terms[t]) % N);
    return a;
}

static std::vector<uint32_t> assign_balanced(const std::vector<uint32_t>& df, uint32_t N) {
    uint32_t T = (uint32_t)df.size();
    std::vector<uint32_t> order(T);
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(), [&](uint32_t x, uint32_t y) {
        return df[x] != df[y] ? df[x] > df[y] : x < y;          // biggest first, ties by id
    });
    using Item = std::pair<uint64_t, uint32_t>;                  // (postings so far, barrel)
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
    for (uint32_t b = 0; b < N; b++) pq.push({0, b});
    std::vector<uint32_t> a(T);
    for (uint32_t t : order) {
        Item top = pq.top(); pq.pop();                           // currently smallest barrel
        a[t] = top.second;
        pq.push({top.first + df[t], top.second});
    }
    return a;
}

static std::vector<uint64_t> barrel_bytes(const std::vector<uint32_t>& a, const std::vector<uint32_t>& df, uint32_t N) {
    std::vector<uint64_t> bytes(N, 0);
    for (size_t t = 0; t < a.size(); t++) bytes[a[t]] += (uint64_t)df[t] * POSTING_BYTES;
    return bytes;
}

static void print_header() {
    std::cout << std::left << std::setw(10) << "rule" << std::right
              << std::setw(12) << "smallest KB" << std::setw(12) << "median KB" << std::setw(12) << "largest KB"
              << std::setw(14) << "largest/mean" << std::setw(14) << "empty barrels" << "\n";
}

static void print_row(const std::string& name, std::vector<uint64_t> bytes) {
    uint64_t total = std::accumulate(bytes.begin(), bytes.end(), (uint64_t)0);
    double mean = (double)total / (double)bytes.size();
    size_t empty = (size_t)std::count(bytes.begin(), bytes.end(), (uint64_t)0);
    std::sort(bytes.begin(), bytes.end());
    std::cout << std::fixed << std::setprecision(1) << std::left << std::setw(10) << name << std::right
              << std::setw(12) << bytes.front() / 1024.0
              << std::setw(12) << bytes[bytes.size() / 2] / 1024.0
              << std::setw(12) << bytes.back() / 1024.0
              << std::setw(14) << std::setprecision(2) << (mean > 0 ? (double)bytes.back() / mean : 0.0)
              << std::setw(14) << empty << "\n";
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage:\n  barrelbuilder <SEGMENT_DIR> report [N]\n"
                     "  barrelbuilder <SEGMENT_DIR> build <range|hash|balanced> [N]\n";
        return 1;
    }
    fs::path seg = argv[1];
    std::string action = argv[2];
    std::string mode;
    uint32_t N = 64;
    if (action == "report") {
        if (argc > 3) N = (uint32_t)std::atoi(argv[3]);
    } else if (action == "build") {
        if (argc < 4) { std::cerr << "build needs a rule: range, hash or balanced\n"; return 1; }
        mode = argv[3];
        if (argc > 4) N = (uint32_t)std::atoi(argv[4]);
    } else {
        std::cerr << "Unknown action: " << action << "\n";
        return 1;
    }
    if (N == 0 || N > 4096) { std::cerr << "N must be between 1 and 4096\n"; return 1; }

    // ---- load the lexicon (word text) and the directory (offset, df per word) ----
    std::vector<std::string> terms;
    {
        std::ifstream in(seg / "terms.bin", std::ios::binary);
        if (!in) { std::cerr << "Cannot open terms.bin (run forwardindex first)\n"; return 1; }
        uint32_t n = read_u32(in);
        terms.reserve(n);
        for (uint32_t i = 0; i < n; i++) terms.push_back(read_string(in));
    }
    uint32_t T = (uint32_t)terms.size();
    std::vector<uint64_t> off(T);
    std::vector<uint32_t> df(T);
    {
        std::ifstream in(seg / "termdir.bin", std::ios::binary);
        if (!in) { std::cerr << "Cannot open termdir.bin (run invertedindex first)\n"; return 1; }
        if (read_u32(in) != T) { std::cerr << "termdir.bin and terms.bin disagree\n"; return 1; }
        for (uint32_t t = 0; t < T; t++) { off[t] = read_u64(in); df[t] = read_u32(in); }
    }
    uint64_t total_postings = std::accumulate(df.begin(), df.end(), (uint64_t)0);
    uint32_t biggest = *std::max_element(df.begin(), df.end());

    std::cout << "words: " << T << "   postings: " << total_postings << "   inverted index: "
              << std::fixed << std::setprecision(1) << total_postings * POSTING_BYTES / 1048576.0 << " MB"
              << "   barrels: " << N << "\n"
              << "largest single posting list: " << biggest * POSTING_BYTES / 1024.0
              << " KB (a word cannot be split, so no rule can beat this)\n\n";

    // ---- REPORT: compare the three rules in memory ----
    if (action == "report") {
        print_header();
        print_row("range", barrel_bytes(assign_range(T, N), df, N));
        print_row("hash", barrel_bytes(assign_hash(terms, N), df, N));
        print_row("balanced", barrel_bytes(assign_balanced(df, N), df, N));
        std::cout << "\n'largest/mean' = how much bigger the biggest barrel is than the average (1.00 is perfect).\n";
        return 0;
    }

    // ---- BUILD: write the barrels ----
    std::vector<uint32_t> assign;
    if      (mode == "range")    assign = assign_range(T, N);
    else if (mode == "hash")     assign = assign_hash(terms, N);
    else if (mode == "balanced") assign = assign_balanced(df, N);
    else { std::cerr << "Unknown rule: " << mode << " (use range, hash or balanced)\n"; return 1; }

    std::vector<char> inv;                                       // the whole inverted index (build time only)
    {
        std::ifstream in(seg / "inverted.bin", std::ios::binary | std::ios::ate);
        if (!in) { std::cerr << "Cannot open inverted.bin (run invertedindex first)\n"; return 1; }
        inv.resize((size_t)in.tellg());
        in.seekg(0);
        in.read(inv.data(), (std::streamsize)inv.size());
    }

    fs::path out_dir = seg / "barrels";
    fs::create_directories(out_dir);

    std::vector<std::vector<uint32_t>> members(N);               // words of each barrel, in id order
    for (uint32_t t = 0; t < T; t++) members[assign[t]].push_back(t);

    std::vector<uint64_t> offset_in_barrel(T, 0);
    for (uint32_t b = 0; b < N; b++) {
        char name[32];
        std::snprintf(name, sizeof(name), "barrel_%03u.bin", b);
        std::ofstream out(out_dir / name, std::ios::binary);
        uint64_t pos = 0;
        for (uint32_t t : members[b]) {
            uint64_t len = (uint64_t)df[t] * POSTING_BYTES;
            if (off[t] + len > inv.size()) { std::cerr << "inverted.bin is shorter than termdir.bin says\n"; return 1; }
            out.write(inv.data() + off[t], (std::streamsize)len);
            offset_in_barrel[t] = pos;
            pos += len;
        }
    }
    {
        std::ofstream out(out_dir / "barrel_dir.bin", std::ios::binary);
        write_u32(out, N);
        write_u32(out, T);
        for (uint32_t t = 0; t < T; t++) {
            write_u32(out, assign[t]);
            write_u64(out, offset_in_barrel[t]);
            write_u32(out, df[t]);
        }
    }

    print_header();
    print_row(mode, barrel_bytes(assign, df, N));
    std::cout << "\nWrote " << N << " barrels and barrel_dir.bin to " << out_dir << "\n";
    return 0;
}
