
// ForwardIndex.cpp  (Aviation Stack Exchange version)
//
// Usage:  forwardindex <Posts.xml> <SEGMENT_DIR>
// Next:   invertedindex <SEGMENT_DIR>   (builds the inverted index)
//
// What this tool does
//   1. PASS 1  - read every question once and remember its title, tags and view count.
//                (Answers have no title/tags/views of their own, so they inherit them.)
//   2. PASS 2  - for every question/answer ("document"):
//                  * tokenize title, tags and body
//                  * count term frequencies with FIELD WEIGHTS (title/tags > body)
//                  * give every new word the next free term id  -> LEXICON (terms.bin)
//                  * store (termId, weightedTf) pairs            -> FORWARD INDEX (forward.bin)
//                  * store metadata for ranking/display          -> docs.bin, postmeta.bin
//                  * store the plain text for snippets           -> text.bin
//
// Files written into SEGMENT_DIR
//   terms.bin    : u32 count, then count x string        (termId = position in this list)
//   forward.bin  : u32 numDocs, then per doc: u32 n, n x (u32 termId, u32 tf)
//   stats.bin    : u32 numDocs, f32 avgDocLen
//   docs.bin     : u32 numDocs, per doc: string uid("q123"/"a456"), string title, string "", u32 docLen
//   postmeta.bin : u32 numDocs, per doc:
//                    u32 postId, u32 type(1=Q,2=A), u32 parentId, u32 score(int32), u32 views,
//                    u32 answerCount, u32 commentCount, u32 createdDays(int32),
//                    u64 textOffset, u32 textLen, string owner, string license, string tags
//   text.bin     : the plain-text bodies, back to back (offset/len are in postmeta.bin)
 
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unordered_map>
#include <vector>
 
#include "aviation_parser.hpp"
#include "index_config.hpp"
#include "indexio.hpp"
#include "textutil.hpp"
 
namespace fs = std::filesystem;
 
// Field weights ("frequency AND position" ranking): a word in the title or tags counts 3x, a word in the body 1x.
// They live in index_config.hpp so that documents added later use exactly the same weights.
using aero::W_TITLE;
using aero::W_TAGS;
using aero::W_BODY;
 
// What an answer inherits from its question.
struct QuestionInfo {
    std::string title;
    std::string tags;      // space separated
    uint32_t views = 0;
    uint32_t answers = 0;
};
 
// Everything we remember about one indexed document.
struct DocRecord {
    uint32_t post_id = 0, type = 0, parent_id = 0;
    int32_t  score = 0;
    uint32_t views = 0, answers = 0, comments = 0;
    int32_t  created_days = 0;
    uint64_t text_off = 0;
    uint32_t text_len = 0, doc_len = 0;
    std::string title, tags, owner, license;
};

static std::string join_tags(const std::vector<std::string>& tags) {
    std::string s;
    for (size_t i = 0; i < tags.size(); i++) {
        if (i) s.push_back(' ');
        s += tags[i];
    }
    return s;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: forwardindex <Posts.xml> <SEGMENT_DIR>\n";
        return 1;
    }
    fs::path xml = argv[1];
    fs::path seg = argv[2];
    if (!fs::exists(xml)) { std::cerr << "File not found: " << xml << "\n"; return 1; }
    fs::create_directories(seg);

    // ---------- PASS 1: remember question info ----------
    std::unordered_map<uint32_t, QuestionInfo> questions;
    aviation::for_each_post(xml, [&](const aviation::Post& p) {
        if (p.type != 1) return;
        questions[p.id] = QuestionInfo{p.title, join_tags(p.tags), p.views, p.answers};
    });
    std::cerr << "Pass 1: " << questions.size() << " questions\n";

    // ---------- PASS 2: tokenize and build forward index ----------
    std::unordered_map<std::string, uint32_t> term_to_id;   // the lexicon
    term_to_id.reserve(200000);
    std::vector<std::string> id_to_term;

    std::vector<DocRecord> docs;
    std::vector<std::vector<std::pair<uint32_t, uint32_t>>> forward;
    uint64_t total_len = 0;

    std::ofstream text_out(seg / "text.bin", std::ios::binary);
    if (!text_out) { std::cerr << "Cannot write text.bin\n"; return 1; }
    uint64_t text_pos = 0;

    aviation::for_each_post(xml, [&](const aviation::Post& p) {
        // Term frequencies for this document. `order` remembers the order in which
        // words first appear, so term ids are the same on every machine and every run.
        std::unordered_map<std::string, uint32_t> tf;
        std::vector<std::string> order;
        uint32_t doc_len = 0;

        auto add_field = [&](const std::string& text, uint32_t weight) {
            for (const std::string& t : tokenize(text)) {
                if (t.size() < 2 || is_stopword(t)) continue;
                auto it = tf.find(t);
                if (it == tf.end()) { tf.emplace(t, weight); order.push_back(t); }
                else it->second += weight;
                doc_len += weight;
            }
        };

        const std::string own_tags = join_tags(p.tags);
        if (p.type == 1) {                       // only questions have a title and tags
            add_field(p.title, W_TITLE);
            add_field(own_tags, W_TAGS);
        }
        add_field(p.body, W_BODY);
        if (doc_len == 0) return;                // nothing searchable in this post

        // Build the DocRecord (answers inherit title/tags/views from their question).
        DocRecord d;
        d.post_id = p.id;  d.type = p.type;  d.parent_id = p.parent_id;
        d.score = p.score; d.comments = p.comments; d.created_days = p.created_days;
        d.owner = p.owner; d.license = p.license;
        d.doc_len = doc_len;
        if (p.type == 1) {
            d.title = p.title; d.tags = own_tags; d.views = p.views; d.answers = p.answers;
        } else {
            auto q = questions.find(p.parent_id);
            if (q != questions.end()) {
                d.title = q->second.title; d.tags = q->second.tags;
                d.views = q->second.views; d.answers = q->second.answers;
            }
        }

        // Save the plain text for result snippets.
        d.text_off = text_pos;
        d.text_len = (uint32_t)p.body.size();
        text_out.write(p.body.data(), (std::streamsize)p.body.size());
        text_pos += p.body.size();

        // Forward index entry: (termId, weighted tf) pairs, sorted by termId.
        std::vector<std::pair<uint32_t, uint32_t>> postings;
        postings.reserve(order.size());
        for (const std::string& t : order) {
            auto it = term_to_id.find(t);
            uint32_t tid;
            if (it == term_to_id.end()) {        // new word -> next free id
                tid = (uint32_t)id_to_term.size();
                term_to_id.emplace(t, tid);
                id_to_term.push_back(t);
            } else {
                tid = it->second;
            }
            postings.push_back({tid, tf[t]});
        }
        std::sort(postings.begin(), postings.end());

        total_len += doc_len;
        docs.push_back(std::move(d));
        forward.push_back(std::move(postings));

        if (docs.size() % 10000 == 0) std::cerr << "Docs: " << docs.size() << "\n";
    });
    text_out.close();

    if (docs.empty()) { std::cerr << "No documents indexed. Is this a Posts.xml file?\n"; return 1; }
    float avgdl = (float)((double)total_len / (double)docs.size());

    // ---------- write the files ----------
    {   // docs.bin (same layout the original engine reads)
        std::ofstream out(seg / "docs.bin", std::ios::binary);
        write_u32(out, (uint32_t)docs.size());
        for (const DocRecord& d : docs) {
            write_string(out, std::string(d.type == 1 ? "q" : "a") + std::to_string(d.post_id));
            write_string(out, d.title);
            write_string(out, "");
            write_u32(out, d.doc_len);
        }
    }
    {   // stats.bin
        std::ofstream out(seg / "stats.bin", std::ios::binary);
        write_u32(out, (uint32_t)docs.size());
        write_f32(out, avgdl);
    }
    {   // forward.bin
        std::ofstream out(seg / "forward.bin", std::ios::binary);
        write_u32(out, (uint32_t)forward.size());
        for (const auto& vec : forward) {
            write_u32(out, (uint32_t)vec.size());
            for (const auto& [tid, tfv] : vec) { write_u32(out, tid); write_u32(out, tfv); }
        }
    }
    {   // terms.bin  (the lexicon)
        std::ofstream out(seg / "terms.bin", std::ios::binary);
        write_u32(out, (uint32_t)id_to_term.size());
        for (const std::string& t : id_to_term) write_string(out, t);
    }
    {   // postmeta.bin  (ranking + display metadata)
        std::ofstream out(seg / "postmeta.bin", std::ios::binary);
        write_u32(out, (uint32_t)docs.size());
        for (const DocRecord& d : docs) {
            write_u32(out, d.post_id);
            write_u32(out, d.type);
            write_u32(out, d.parent_id);
            write_u32(out, (uint32_t)d.score);
            write_u32(out, d.views);
            write_u32(out, d.answers);
            write_u32(out, d.comments);
            write_u32(out, (uint32_t)d.created_days);
            write_u64(out, d.text_off);
            write_u32(out, d.text_len);
            write_string(out, d.owner);
            write_string(out, d.license);
            write_string(out, d.tags);
        }
    }

    std::cerr << "Indexed " << docs.size() << " documents, " << id_to_term.size()
              << " distinct terms, avg length " << avgdl << "\n"
              << "Segment written to: " << seg << "\n"
              << "Now run: invertedindex " << seg << "\n";
    return 0;
}

