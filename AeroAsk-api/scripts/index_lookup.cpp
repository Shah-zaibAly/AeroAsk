// index_lookup.cpp -- shows how ONE word travels through the finished index:
//   word -> lexicon barrel (which of the 64 files?) -> offset -> postings -> documents
//
// Usage: index_lookup <SEGMENT_DIR> <word> [how_many_results]
// Reads only the lexicon barrels (to find the word) and ONE inverted barrel (for its postings).

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#include "barrels.hpp"
#include "indexio.hpp"
#include "textutil.hpp"

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "Usage: index_lookup <SEGMENT_DIR> <word> [N]\n"; return 1; }
    fs::path seg = argv[1];
    std::string word = to_lower_ascii(argv[2]);
    size_t top_n = (argc > 3) ? (size_t)std::atoi(argv[3]) : 5;

    BarrelParams bp;
    if (!read_barrels_manifest(seg, bp)) { std::cerr << "No barrels.bin in " << seg << "\n"; return 1; }

    // Find the word in the lexicon barrels.
    bool found = false;
    uint32_t term_id = 0, df = 0, barrel = 0;
    uint64_t offset = 0;
    for (uint32_t b = 0; b < bp.barrel_count && !found; b++) {
        std::ifstream in(lex_barrel_path(seg, b), std::ios::binary);
        if (!in) continue;
        uint32_t n = read_u32(in);
        for (uint32_t i = 0; i < n; i++) {
            std::string term = read_string(in);
            uint32_t tid = read_u32(in);
            uint32_t d1  = read_u32(in);
            uint64_t off = read_u64(in);
            read_u32(in);                                  // df repeated
            if (term == word) { found = true; term_id = tid; df = d1; offset = off; barrel = b; break; }
        }
    }
    if (!found) { std::cout << "\"" << word << "\" is not in the index.\n"; return 0; }

    std::cout << "word: " << word << "\ntermId: " << term_id << "  (expected barrel by id range: "
              << barrel_for_term(term_id, bp) << ")\nfound in barrel: " << barrel << " of "
              << bp.barrel_count << "\ndocument frequency: " << df
              << "\npostings read: " << (uint64_t)df * 8 << " bytes from inverted_b"
              << barrel_suffix(barrel) << ".bin at offset " << offset << "\n\n";

    // Read this word's postings from the single barrel file.
    struct P { uint32_t doc, tf; };
    std::vector<P> posts(df);
    {
        std::ifstream in(inv_barrel_path(seg, barrel), std::ios::binary);
        in.seekg((std::streamoff)offset);
        for (uint32_t i = 0; i < df; i++) { posts[i].doc = read_u32(in); posts[i].tf = read_u32(in); }
    }
    std::sort(posts.begin(), posts.end(), [](const P& a, const P& b) { return a.tf > b.tf; });

    // Load doc ids/titles to print something readable.
    std::ifstream dd(seg / "docs.bin", std::ios::binary);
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
