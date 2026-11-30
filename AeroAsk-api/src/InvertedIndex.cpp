// InvertedIndex.cpp
//
// Usage:  invertedindex <SEGMENT_DIR>
// Needs:  terms.bin and forward.bin  (written by forwardindex)
//
// The forward index answers   "which words are in document D?"
// The inverted index answers  "which documents contain word W?"   <- what search needs.
//
// Technique: COUNTING SORT (also called the CSR layout), two passes over forward.bin
//   pass 1 : count in how many documents each word appears  (document frequency, df)
//   then   : prefix sums of df tell us where each word's postings start in one big array
//   pass 2 : walk the documents in order and drop every (docId, tf) into its word's slot
// Documents are visited in increasing docId order, so every posting list comes out
// already sorted by docId (needed later for fast merging of multi-word queries).
// No per-word vectors, no sorting: O(total postings) time.
//
// Files written into SEGMENT_DIR
//   inverted.bin : all posting lists back to back. One posting = u32 docId, u32 weighted tf
//   termdir.bin  : u32 numTerms, then for every termId (in order):
//                    u64 byteOffset of its list inside inverted.bin, u32 df
//                  Entry size is 12 bytes, so termId t is at byte 4 + 12*t  -> O(1) lookup.

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

#include "indexio.hpp"

namespace fs = std::filesystem;

struct Posting {
    uint32_t doc;
    uint32_t tf;
};

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: invertedindex <SEGMENT_DIR>\n";
        return 1;
    }
    fs::path seg = argv[1];
    auto t0 = std::chrono::steady_clock::now();

    // How many words are in the lexicon? (first number of terms.bin)
    uint32_t num_terms = 0;
    {
        std::ifstream in(seg / "terms.bin", std::ios::binary);
        if (!in) { std::cerr << "Cannot open " << (seg / "terms.bin") << " (run forwardindex first)\n"; return 1; }
        num_terms = read_u32(in);
    }

    // ---------- pass 1: document frequency of every word ----------
    std::vector<uint32_t> df(num_terms, 0);
    uint32_t num_docs = 0;
    uint64_t total = 0;
    {
        std::ifstream in(seg / "forward.bin", std::ios::binary);
        if (!in) { std::cerr << "Cannot open " << (seg / "forward.bin") << "\n"; return 1; }
        num_docs = read_u32(in);
        for (uint32_t d = 0; d < num_docs; d++) {
            uint32_t n = read_u32(in);
            for (uint32_t i = 0; i < n; i++) {
                uint32_t tid = read_u32(in);
                read_u32(in);                                   // tf, not needed in pass 1
                if (!in || tid >= num_terms) { std::cerr << "forward.bin is corrupt\n"; return 1; }
                df[tid]++;
                total++;
            }
        }
    }

    // ---------- prefix sums: where does each word's list start? ----------
    std::vector<uint64_t> start(num_terms + 1, 0);
    for (uint32_t t = 0; t < num_terms; t++) start[t + 1] = start[t] + df[t];

    // ---------- pass 2: fill the slots ----------
    std::vector<Posting> all(total);
    std::vector<uint64_t> cursor(start.begin(), start.end() - 1);   // next free slot per word
    {
        std::ifstream in(seg / "forward.bin", std::ios::binary);
        read_u32(in);                                               // skip numDocs
        for (uint32_t d = 0; d < num_docs; d++) {
            uint32_t n = read_u32(in);
            for (uint32_t i = 0; i < n; i++) {
                uint32_t tid = read_u32(in);
                uint32_t tf  = read_u32(in);
                all[cursor[tid]++] = Posting{d, tf};
            }
        }
    }

    // ---------- write the files ----------
    {
        std::ofstream out(seg / "inverted.bin", std::ios::binary);
        for (const Posting& p : all) { write_u32(out, p.doc); write_u32(out, p.tf); }
    }
    {
        std::ofstream out(seg / "termdir.bin", std::ios::binary);
        write_u32(out, num_terms);
        for (uint32_t t = 0; t < num_terms; t++) {
            write_u64(out, start[t] * sizeof(Posting));             // byte offset
            write_u32(out, df[t]);
        }
    }

    uint32_t longest = (uint32_t)(std::max_element(df.begin(), df.end()) - df.begin());
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::cerr << "Inverted index built: " << num_terms << " words, " << num_docs << " documents, "
              << total << " postings\n"
              << "Longest posting list: termId " << longest << " (df " << df[longest] << ")\n"
              << "Time: " << secs << " s\n"
              << "Written: " << (seg / "inverted.bin") << " and " << (seg / "termdir.bin") << "\n";
    return 0;
}
