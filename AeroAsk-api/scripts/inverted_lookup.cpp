// inverted_lookup.cpp -- shows how ONE word is found in the inverted index:
//   word -> termId (lexicon) -> directory entry (offset, df) -> postings -> documents
//
// Usage: inverted_lookup <SEGMENT_DIR> <word> [how_many_results]

#include <cstdlib>
#include <algorithm>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "indexio.hpp"
#include "textutil.hpp"

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "Usage: inverted_lookup <SEGMENT_DIR> <word> [N]\n"; return 1; }
    std::string seg = argv[1];
    std::string word = to_lower_ascii(argv[2]);
    size_t top_n = (argc > 3) ? (size_t)std::atoi(argv[3]) : 5;

    // 1. Lexicon: word -> termId
    std::unordered_map<std::string, uint32_t> lexicon;
    {
        std::ifstream in(seg + "/terms.bin", std::ios::binary);
        if (!in) { std::cerr << "Cannot open terms.bin in " << seg << "\n"; return 1; }
        uint32_t n = read_u32(in);
        lexicon.reserve(n * 2);
        for (uint32_t id = 0; id < n; id++) lexicon.emplace(read_string(in), id);
    }
    auto it = lexicon.find(word);
    if (it == lexicon.end()) { std::cout << "\"" << word << "\" is not in the lexicon.\n"; return 0; }
    uint32_t term_id = it->second;

    // 2. Directory: termId -> (byte offset, df).  Entry t sits at byte 4 + 12*t.
    uint64_t offset = 0;
    uint32_t df = 0;
    {
        std::ifstream in(seg + "/termdir.bin", std::ios::binary);
        if (!in) { std::cerr << "Cannot open termdir.bin (run invertedindex first)\n"; return 1; }
        in.seekg((std::streamoff)(4 + 12ull * term_id));
        offset = read_u64(in);
        df = read_u32(in);
    }

    // 3. Postings: seek straight to this word's list.
    struct P { uint32_t doc, tf; };
    std::vector<P> posts(df);
    {
        std::ifstream in(seg + "/inverted.bin", std::ios::binary);
        in.seekg((std::streamoff)offset);
        for (uint32_t i = 0; i < df; i++) { posts[i].doc = read_u32(in); posts[i].tf = read_u32(in); }
    }
    std::cout << "word: " << word << "\ntermId: " << term_id << "\ndocument frequency: " << df
              << "\nread " << (uint64_t)df * 8 << " bytes from inverted.bin at offset " << offset << "\n\n";

    std::sort(posts.begin(), posts.end(), [](const P& a, const P& b) { return a.tf > b.tf; });

    // 4. Document titles, so the output is readable.
    std::ifstream dd(seg + "/docs.bin", std::ios::binary);
    uint32_t nd = read_u32(dd);
    std::vector<std::string> uid(nd), title(nd);
    for (uint32_t i = 0; i < nd; i++) {
        uid[i] = read_string(dd); title[i] = read_string(dd); read_string(dd); read_u32(dd);
    }
    std::cout << "top " << std::min<size_t>(top_n, posts.size()) << " by weighted term frequency:\n";
    for (size_t i = 0; i < posts.size() && i < top_n; i++) {
        uint32_t d = posts[i].doc;
        std::cout << "  doc " << d << " (" << uid[d] << ")  tf=" << posts[i].tf << "  " << title[d] << "\n";
    }
    return 0;
}
