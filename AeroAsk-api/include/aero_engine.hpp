#pragma once
// aero_engine.hpp -- the search engine core (word query -> ranked results) AND dynamic document addition.
//
// HOW A QUERY TRAVELS
//   1. WORDS     : the query is cut into lowercase words with the same tokenizer used at index time;
//                  stop words and 1-letter words are dropped (they are not in the index).
//   2. LEXICON   : each word is turned into a word id (the main lexicon first, then the words of added documents).
//                  Words that are in neither are "unknown".
//   3. POSTINGS  : for every known word the posting list (document id, weighted tf) is fetched from the BARRELS
//                  through BarrelStore, then the postings of documents added later are appended.
//   4. AND       : documents that contain ALL the words are found by intersecting the lists, starting from the
//                  SHORTEST list and binary-searching the longer ones. If there is no such document (or a word is
//                  unknown) we fall back to OR: documents containing at least one word (matched = "any").
//   5. SCORE     : BM25 per word, summed, then multiplied by a metadata boost (votes, views, recency).
//                  All weights are in RankWeights below -- tune them!
//   6. PAGE      : partial sort for the requested page only; `found` is the total number of matches.
//   7. SUGGEST   : autocomplete (autocomplete.hpp) completes the last typed word from a trie.
//   8. JSON      : snippets are read from text.bin (offset and length from postmeta.bin) only for the page shown.
//
// DYNAMIC ADDITION (a document added while the engine is running)
//   The big index on disk (barrels) never changes. New documents go into a small in-memory DELTA INDEX:
//   their own posting lists (a word that is new gets a new id), their metadata and their text. Delta documents get
//   document ids AFTER all the old ones, so appending a delta list to a barrel list keeps it sorted by document id,
//   and everything else (AND, BM25, ranking, autocomplete) works unchanged.
//   * The slow work (tokenizing and counting words) happens WITHOUT any lock.
//   * Only the final few appends take a short exclusive lock. Searches take a shared lock, so they run together
//     with each other and wait only for that tiny append. Indexing never blocks searching.
//   * Every added document is also written to added.jsonl in the segment folder and replayed when the engine
//     starts, so added documents survive a restart.
//
// Files read (all in the segment folder): terms.bin, docs.bin, stats.bin, postmeta.bin, text.bin, barrels/, added.jsonl.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "autocomplete.hpp"
#include "aviation_parser.hpp"
#include "barrel_store.hpp"
#include "index_config.hpp"
#include "indexio.hpp"
#include "mini_json.hpp"
#include "rw_lock.hpp"
#include "textutil.hpp"

namespace aero {

namespace fs = std::filesystem;
using barrels::Posting;

// What we remember about each document (loaded from postmeta.bin, or created when a document is added).
struct DocMeta {
    uint32_t post_id = 0;
    uint32_t type = 0;            // 1 = question, 2 = answer
    uint32_t parent_id = 0;       // answers: id of their question
    int32_t  votes = 0;           // Stack Exchange score
    uint32_t views = 0;           // questions only; answers inherit their question's views
    uint32_t answers = 0;
    uint32_t comments = 0;
    int32_t  created_days = 0;    // days since 1970-01-01
    uint64_t text_off = 0;        // where the plain text is in text.bin (added documents: index into delta_body_)
    uint32_t text_len = 0;
    bool     user_added = false;  // true for documents added through the engine
    std::string owner, license, tags;   // tags are space separated
};

// All the numbers that decide the ranking. Change them, rerun a few queries, compare.
struct RankWeights {
    double k1 = 1.2;        // BM25: how fast repeating a word stops helping
    double b = 0.75;        // BM25: how much long documents are penalised
    double votes = 0.15;    // boost per ln(1 + votes)
    double views = 0.05;    // boost per ln(1 + views)
    double recency = 0.10;  // newest post gets +10%, oldest +0%
};

struct Hit {
    uint32_t doc = 0;
    double score = 0;       // final score = bm25 * boost
    double bm25 = 0;
};

struct SearchResult {
    std::string query;
    std::vector<std::string> terms;     // known words that were searched
    std::vector<std::string> unknown;   // words that are not in the lexicon
    std::string matched = "none";       // "all" = every word matched, "any" = OR fallback, "none"
    uint64_t found = 0;                 // total matches (not just this page)
    uint32_t page = 1, size = 10;
    double search_ms = 0;
    std::vector<Hit> hits;              // only the hits of the requested page
};

// A document that is about to be added (read from JSON, a text file or the manual form).
struct NewDoc {
    std::string title, body;            // body = plain text
    std::vector<std::string> tags;
    uint32_t type = 1;                  // 1 = question, 2 = answer
    int32_t votes = 0;
    uint32_t views = 0, answers = 0, comments = 0;
    int32_t created_days = 0;
    std::string owner = "added by user";
    std::string license = "user-added";
};

struct AddResult {
    bool ok = false;
    std::string error;
    uint32_t added = 0;
    std::vector<uint32_t> doc_ids;
    double ms = 0;                      // time to index the documents
    uint32_t total_documents = 0;
};

class Engine {
public:
    RankWeights weights;
    static const uint32_t ADDED_POST_ID_BASE = 900000000u;   // post ids of added documents start here

    // seg = folder with the index files. cache_barrels = how many barrels may stay in RAM.
    bool load(const fs::path& seg, size_t cache_barrels, std::string& err) {
        seg_ = seg;
        {   // lexicon: word -> id
            std::ifstream in(seg / "terms.bin", std::ios::binary);
            if (!in) { err = "Cannot open terms.bin"; return false; }
            uint32_t n = read_u32(in);
            lexicon_.reserve((size_t)n * 2);
            for (uint32_t id = 0; id < n; id++) lexicon_.emplace(read_string(in), id);
        }
        {   // docs.bin: id string, title, (unused), length
            std::ifstream in(seg / "docs.bin", std::ios::binary);
            if (!in) { err = "Cannot open docs.bin"; return false; }
            uint32_t n = read_u32(in);
            titles_.resize(n);
            doc_len_.resize(n);
            for (uint32_t i = 0; i < n; i++) {
                read_string(in);
                titles_[i] = read_string(in);
                read_string(in);
                doc_len_[i] = read_u32(in);
            }
        }
        {   // stats.bin: number of documents, average length
            std::ifstream in(seg / "stats.bin", std::ios::binary);
            if (!in) { err = "Cannot open stats.bin"; return false; }
            read_u32(in);
            avgdl_ = read_f32(in);
            if (avgdl_ <= 0) avgdl_ = 1;
        }
        {   // postmeta.bin: ranking and display metadata
            std::ifstream in(seg / "postmeta.bin", std::ios::binary);
            if (!in) { err = "Cannot open postmeta.bin"; return false; }
            uint32_t n = read_u32(in);
            meta_.resize(n);
            for (uint32_t i = 0; i < n; i++) {
                DocMeta& m = meta_[i];
                m.post_id = read_u32(in);
                m.type = read_u32(in);
                m.parent_id = read_u32(in);
                m.votes = (int32_t)read_u32(in);
                m.views = read_u32(in);
                m.answers = read_u32(in);
                m.comments = read_u32(in);
                m.created_days = (int32_t)read_u32(in);
                m.text_off = read_u64(in);
                m.text_len = read_u32(in);
                m.owner = read_string(in);
                m.license = read_string(in);
                m.tags = read_string(in);
            }
            if (!in) { err = "postmeta.bin is damaged"; return false; }
        }
        if (meta_.size() != titles_.size()) { err = "docs.bin and postmeta.bin disagree"; return false; }

        main_docs_ = (uint32_t)titles_.size();
        main_terms_ = (uint32_t)lexicon_.size();
        total_len_ = 0;
        for (uint32_t l : doc_len_) total_len_ += l;

        min_days_ = 1 << 30; max_days_ = 0;
        for (const DocMeta& m : meta_) {
            if (m.created_days <= 0) continue;
            min_days_ = std::min(min_days_, m.created_days);
            max_days_ = std::max(max_days_, m.created_days);
        }
        if (max_days_ <= min_days_) { min_days_ = 0; max_days_ = 1; }

        if (!store_.open(seg / "barrels", cache_barrels)) {
            err = "Cannot open barrels (run barrels.bat build first)";
            return false;
        }
        text_.open(seg / "text.bin", std::ios::binary);
        if (!text_) { err = "Cannot open text.bin"; return false; }

        // autocomplete: trie over the lexicon, ranked by document frequency
        std::vector<std::string> words(lexicon_.size());
        std::vector<uint32_t> dfs(lexicon_.size());
        for (const auto& kv : lexicon_) { words[kv.second] = kv.first; dfs[kv.second] = store_.df(kv.second); }
        ac_.build(words, dfs);

        // replay the documents that were added in earlier runs
        std::ifstream log(seg / "added.jsonl");
        std::string line;
        std::vector<NewDoc> old;
        while (std::getline(log, line)) {
            if (line.empty()) continue;
            JsonValue v;
            std::string e2;
            NewDoc d;
            if (JsonParser::parse(line, v, e2) && doc_from_json(v, d, e2)) old.push_back(std::move(d));
        }
        if (!old.empty()) {
            AddResult r = add_documents(old, false);
            if (!r.ok) { err = "could not replay added.jsonl: " + r.error; return false; }
        }
        return true;
    }

    uint32_t num_docs() const { return (uint32_t)titles_.size(); }
    uint32_t num_added() const { return num_docs() - main_docs_; }
    uint32_t num_terms() const { return main_terms_ + (uint32_t)delta_lex_.size(); }
    barrels::BarrelStore& store() { return store_; }

    // ================================================================ search
    SearchResult search(const std::string& query, uint32_t page = 1, uint32_t size = 10) {
        auto t0 = std::chrono::steady_clock::now();
        std::shared_lock<WriterPriorityLock> lock(rw_);            // many searches may run together
        SearchResult r;
        r.query = query;
        r.page = page < 1 ? 1 : page;
        r.size = size < 1 ? 1 : (size > 100 ? 100 : size);

        // 1-3. words -> ids -> posting lists (barrels + documents added later)
        std::vector<TermList> lists;
        std::unordered_set<std::string> seen;
        for (const std::string& w : tokenize(query)) {
            if (w.size() < 2 || is_stopword(w)) continue;
            if (!seen.insert(w).second) continue;
            uint32_t id = 0;
            bool known = false;
            auto it = lexicon_.find(w);
            if (it != lexicon_.end()) { id = it->second; known = true; }
            else {
                auto jt = delta_lex_.find(w);
                if (jt != delta_lex_.end()) { id = jt->second; known = true; }
            }
            if (!known) { r.unknown.push_back(w); continue; }
            TermList tl;
            tl.id = id;
            if (id < main_terms_ && store_.df(id) > 0) store_.get(id, tl.postings);      // barrels
            auto dp = delta_post_.find(id);                                              // added documents
            if (dp != delta_post_.end()) tl.postings.insert(tl.postings.end(), dp->second.begin(), dp->second.end());
            tl.df = (uint32_t)tl.postings.size();
            tl.idf = std::log(1.0 + (double(num_docs()) - tl.df + 0.5) / (tl.df + 0.5));
            r.terms.push_back(w);
            lists.push_back(std::move(tl));
        }

        // 4. AND first, OR as fallback
        std::vector<Hit> hits;
        if (!lists.empty() && r.unknown.empty()) hits = intersect_and_score(lists);
        if (!hits.empty()) r.matched = "all";
        else if (!lists.empty()) {
            hits = union_and_score(lists);
            if (!hits.empty()) r.matched = "any";
        }

        // 6. page
        r.found = hits.size();
        size_t begin = (size_t)(r.page - 1) * r.size;
        if (begin < hits.size()) {
            size_t end = std::min(hits.size(), begin + r.size);
            std::partial_sort(hits.begin(), hits.begin() + (std::ptrdiff_t)end, hits.end(),
                              [](const Hit& a, const Hit& b) {
                                  return a.score != b.score ? a.score > b.score : a.doc < b.doc;
                              });
            r.hits.assign(hits.begin() + (std::ptrdiff_t)begin, hits.begin() + (std::ptrdiff_t)end);
        }
        r.search_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (r.found > 0) ac_.record_query(query);       // "query patterns" for autocomplete
        return r;
    }

    // ================================================================ autocomplete
    std::vector<std::string> suggest(const std::string& input, size_t k = 5) const {
        std::shared_lock<WriterPriorityLock> lock(rw_);
        return ac_.suggest(input, k);
    }

    // JSON for GET /api/suggest  ->  { "query": "...", "limit": 5, "suggestions": ["...", ...] }
    std::string suggest_json(const std::string& input, size_t k = 5) const {
        std::string o = "{\"query\":";
        json_str(o, input);
        o += ",\"limit\":" + std::to_string(k) + ",\"suggestions\":";
        json_array(o, suggest(input, k));
        o += "}";
        return o;
    }

    // ================================================================ adding documents
    // JSON: one object, an array of objects, or one object per line. Keys follow the Stack Exchange dump
    // (Title, Body, Tags, Score, ViewCount, CreationDate, OwnerDisplayName, PostTypeId ...) in any letter case;
    // the simpler names title / body / tags / votes / views / created / owner are accepted too.
    AddResult add_json(const std::string& content) {
        AddResult res;
        std::vector<NewDoc> docs;
        std::string err;
        JsonValue v;
        if (JsonParser::parse(content, v, err)) {
            if (!docs_from_value(v, docs, res.error)) return res;
        } else {                                                    // maybe "one JSON object per line"
            size_t start = 0;
            bool any = false;
            while (start <= content.size()) {
                size_t nl = content.find('\n', start);
                if (nl == std::string::npos) nl = content.size();
                std::string line = content.substr(start, nl - start);
                start = nl + 1;
                if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
                JsonValue lv;
                std::string e2;
                if (!JsonParser::parse(line, lv, e2)) { res.error = "invalid JSON: " + err; return res; }
                any = true;
                if (!docs_from_value(lv, docs, res.error)) return res;
            }
            if (!any) { res.error = "invalid JSON: " + err; return res; }
        }
        return add_documents(docs, true);
    }

    // Plain text file: first line = title, an optional "Tags: a, b" line, then the text.
    AddResult add_text(const std::string& content) {
        AddResult res;
        NewDoc d;
        if (!doc_from_text(content, d, res.error)) return res;
        return add_documents(std::vector<NewDoc>{d}, true);
    }

    // Manual entry (the web form): title, text, tags separated by commas or spaces.
    AddResult add_manual(const std::string& title, const std::string& body, const std::string& tags) {
        NewDoc d;
        d.title = trim(title);
        d.body = trim(body);
        d.tags = split_tags(tags);
        d.created_days = today_days();
        return add_documents(std::vector<NewDoc>{d}, true);
    }

    // The common path of all three formats. persist = write the documents to added.jsonl.
    AddResult add_documents(const std::vector<NewDoc>& docs, bool persist) {
        auto t0 = std::chrono::steady_clock::now();
        AddResult res;
        if (docs.empty()) { res.error = "no documents found"; return res; }
        if (docs.size() > 1000) { res.error = "too many documents at once (limit 1000)"; return res; }

        // 1. SLOW PART, no lock: tokenize and count the words of every document.
        std::vector<Prepared> prepared;
        prepared.reserve(docs.size());
        for (const NewDoc& d : docs) {
            Prepared p;
            if (!prepare(d, p, res.error)) return res;
            prepared.push_back(std::move(p));
        }

        // 2. FAST PART, short exclusive lock: append to the delta index.
        {
            std::unique_lock<WriterPriorityLock> lock(rw_);
            for (Prepared& p : prepared) res.doc_ids.push_back(append_prepared(p));
            res.total_documents = num_docs();
        }

        if (persist) log_documents(docs);
        res.added = (uint32_t)docs.size();
        res.ok = true;
        res.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }

    // JSON answer for POST /api/add_document
    static std::string add_result_json(const AddResult& r) {
        std::string o = "{\"ok\":";
        o += r.ok ? "true" : "false";
        if (!r.ok) { o += ",\"error\":"; json_str(o, r.error); o += "}"; return o; }
        o += ",\"added\":" + std::to_string(r.added);
        o += ",\"docIds\":[";
        for (size_t i = 0; i < r.doc_ids.size(); i++) { if (i) o += ","; o += std::to_string(r.doc_ids[i]); }
        o += "],\"indexing_ms\":" + fmt(r.ms, 3) + ",\"total_documents\":" + std::to_string(r.total_documents) + "}";
        return o;
    }

    // ================================================================ JSON for search results (the API contract in docs/PLAN.md)
    std::string to_json(const SearchResult& r) {
        auto t0 = std::chrono::steady_clock::now();
        std::shared_lock<WriterPriorityLock> lock(rw_);
        std::string o;
        o += "{\"query\":"; json_str(o, r.query);
        o += ",\"page\":" + std::to_string(r.page) + ",\"size\":" + std::to_string(r.size);
        o += ",\"k\":" + std::to_string(r.size) + ",\"segments\":1";          // old field names, kept for the web UI
        o += ",\"found\":" + std::to_string(r.found);
        o += ",\"matched\":"; json_str(o, r.matched);
        o += ",\"terms\":"; json_array(o, r.terms);
        o += ",\"unknown_terms\":"; json_array(o, r.unknown);
        o += ",\"results\":[";
        for (size_t i = 0; i < r.hits.size(); i++) {
            const Hit& h = r.hits[i];
            const DocMeta& m = meta_[h.doc];
            if (i) o += ",";
            o += "\n{\"docId\":" + std::to_string(h.doc);
            o += ",\"postId\":" + std::to_string(m.post_id);
            o += std::string(",\"type\":\"") + (m.type == 1 ? "question" : "answer") + "\"";
            o += ",\"parentId\":" + std::to_string(m.parent_id);
            o += ",\"title\":"; json_str(o, titles_[h.doc]);
            o += ",\"snippet\":"; json_str(o, make_snippet(read_body(m), r.terms));
            o += ",\"score\":" + fmt(h.score, 4);
            o += ",\"votes\":" + std::to_string(m.votes);
            o += ",\"views\":" + std::to_string(m.views);
            o += ",\"answers\":" + std::to_string(m.answers);
            o += ",\"created\":"; json_str(o, days_to_date(m.created_days));
            o += ",\"tags\":"; json_array(o, split_words(m.tags));
            o += ",\"owner\":"; json_str(o, m.owner);
            o += ",\"license\":"; json_str(o, m.license);
            o += ",\"url\":"; json_str(o, url_of(m));
            o += ",\"added\":"; o += m.user_added ? "true" : "false";
            // legacy aliases (the first web UI was written for the old backend); remove once the web types use the fields above
            o += std::string(",\"cord_uid\":\"") + (m.type == 1 ? "q" : "a") + std::to_string(m.post_id) + "\"";
            o += ",\"segment\":\"main\",\"json_relpath\":\"\"";
            o += ",\"publish_time\":"; json_str(o, days_to_date(m.created_days));
            o += ",\"author\":"; json_str(o, m.owner);
            o += "}";
        }
        o += "\n],\"cached\":false";
        double build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        o += ",\"search_time_ms\":" + fmt(r.search_ms, 3);
        o += ",\"total_time_ms\":" + fmt(r.search_ms + build_ms, 3) + "}";
        return o;
    }

    // ================================================================ one full document (used by the AI summary)
    // JSON for GET /api/document?cord_uid=q123 (q = question, a = answer, then the post id).
    // Returns an empty string when there is no such post. The body is cut to max_chars bytes.
    std::string document_json(const std::string& cord_uid, size_t max_chars = 20000) {
        if (cord_uid.size() < 2 || (cord_uid[0] != 'q' && cord_uid[0] != 'a')) return "";
        for (size_t i = 1; i < cord_uid.size(); i++)
            if (cord_uid[i] < '0' || cord_uid[i] > '9') return "";
        if (cord_uid.size() > 11) return "";
        uint32_t type = cord_uid[0] == 'q' ? 1u : 2u;
        uint64_t pid = std::stoull(cord_uid.substr(1));
        std::shared_lock<WriterPriorityLock> lock(rw_);
        for (uint32_t d = 0; d < (uint32_t)meta_.size(); d++) {
            const DocMeta& m = meta_[d];
            if (m.post_id != pid || m.type != type) continue;
            std::string body = read_body(m);
            bool truncated = false;
            if (body.size() > max_chars) {
                size_t end = max_chars;
                while (end > 0 && (static_cast<unsigned char>(body[end]) & 0xC0) == 0x80) end--;   // keep UTF-8 whole
                body.resize(end);
                truncated = true;
            }
            std::string o;
            o += "{\"ok\":true,\"docId\":" + std::to_string(d);
            o += ",\"postId\":" + std::to_string(m.post_id);
            o += std::string(",\"type\":\"") + (m.type == 1 ? "question" : "answer") + "\"";
            o += ",\"parentId\":" + std::to_string(m.parent_id);
            o += ",\"cord_uid\":"; json_str(o, cord_uid);
            o += ",\"title\":"; json_str(o, titles_[d]);
            o += ",\"body\":"; json_str(o, body);
            o += ",\"truncated\":"; o += truncated ? "true" : "false";
            o += ",\"votes\":" + std::to_string(m.votes);
            o += ",\"created\":"; json_str(o, days_to_date(m.created_days));
            o += ",\"tags\":"; json_array(o, split_words(m.tags));
            o += ",\"owner\":"; json_str(o, m.owner);
            o += ",\"url\":"; json_str(o, url_of(m));
            o += "}";
            return o;
        }
        return "";
    }

    // helpers for the command-line tools (NOT safe to call while another thread adds documents)
    const DocMeta& meta(uint32_t doc) const { return meta_[doc]; }
    const std::string& title(uint32_t doc) const { return titles_[doc]; }
    std::string snippet(uint32_t doc, const std::vector<std::string>& terms) {
        return make_snippet(read_body(meta_[doc]), terms);
    }
    static std::string url_of(const DocMeta& m) {
        if (m.user_added) return "";                   // added documents have no page on Stack Exchange
        return std::string("https://aviation.stackexchange.com/") + (m.type == 1 ? "q/" : "a/") + std::to_string(m.post_id);
    }
    static std::string days_to_date(int32_t z) {       // days since 1970-01-01 -> "YYYY-MM-DD"
        if (z <= 0) return "";
        z += 719468;
        int era = (z >= 0 ? z : z - 146096) / 146097;
        unsigned doe = (unsigned)(z - era * 146097);
        unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        int y = (int)yoe + era * 400;
        unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        unsigned mp = (5 * doy + 2) / 153;
        unsigned d = doy - (153 * mp + 2) / 5 + 1;
        unsigned m = mp < 10 ? mp + 3 : mp - 9;
        if (m <= 2) y++;
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u", y, m, d);
        return buf;
    }
    static int32_t today_days() { return (int32_t)(std::time(nullptr) / 86400); }

private:
    struct TermList {
        uint32_t id = 0;
        uint32_t df = 0;
        double idf = 0;
        std::vector<Posting> postings;
    };

    // A new document after tokenizing: its words with weighted counts, in order of first appearance.
    struct Prepared {
        NewDoc doc;
        std::vector<std::pair<std::string, uint32_t>> terms;
        uint32_t len = 0;
    };

    // ---------------------------------------------------------------- scoring
    double term_score(const TermList& tl, uint32_t tf, uint32_t doc) const {
        double dl = doc_len_[doc];
        double denom = tf + weights.k1 * (1.0 - weights.b + weights.b * dl / avgdl_);
        return tl.idf * (double(tf) * (weights.k1 + 1.0)) / denom;
    }

    double boost(uint32_t doc) const {
        const DocMeta& m = meta_[doc];
        double v = 1.0 + weights.votes * std::log1p((double)std::max(0, m.votes));
        double w = 1.0 + weights.views * std::log1p((double)m.views);
        double rec = 1.0 + weights.recency *
                     std::min(1.0, std::max(0.0, double(m.created_days - min_days_) / double(max_days_ - min_days_)));
        return v * w * rec;
    }

    std::vector<Hit> intersect_and_score(std::vector<TermList>& lists) const {
        std::vector<size_t> order(lists.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return lists[a].postings.size() < lists[b].postings.size();
        });
        const TermList& first = lists[order[0]];
        std::vector<size_t> pos(order.size(), 0);
        std::vector<Hit> hits;
        for (const Posting& p : first.postings) {
            bool ok = true, exhausted = false;
            double bm = term_score(first, p.tf, p.doc);
            for (size_t k = 1; k < order.size(); k++) {
                const std::vector<Posting>& L = lists[order[k]].postings;
                pos[k] = (size_t)(std::lower_bound(L.begin() + (std::ptrdiff_t)pos[k], L.end(), p.doc,
                                 [](const Posting& a, uint32_t d) { return a.doc < d; }) - L.begin());
                if (pos[k] == L.size()) { exhausted = true; ok = false; break; }
                if (L[pos[k]].doc != p.doc) { ok = false; break; }
                bm += term_score(lists[order[k]], L[pos[k]].tf, p.doc);
            }
            if (exhausted) break;
            if (ok) hits.push_back(Hit{p.doc, bm * boost(p.doc), bm});
        }
        return hits;
    }

    std::vector<Hit> union_and_score(const std::vector<TermList>& lists) const {
        std::vector<double> acc(num_docs(), 0.0);
        std::vector<uint32_t> touched;
        for (const TermList& tl : lists)
            for (const Posting& p : tl.postings) {
                if (acc[p.doc] == 0.0) touched.push_back(p.doc);
                acc[p.doc] += term_score(tl, p.tf, p.doc);
            }
        std::vector<Hit> hits;
        hits.reserve(touched.size());
        for (uint32_t d : touched) hits.push_back(Hit{d, acc[d] * boost(d), acc[d]});
        return hits;
    }

    // ---------------------------------------------------------------- adding documents (internal)
    bool prepare(const NewDoc& d, Prepared& p, std::string& err) const {
        if (d.title.size() > 1000 || d.body.size() > 1000000) { err = "document too long"; return false; }
        std::unordered_map<std::string, size_t> where;           // word -> position in p.terms
        auto add_field = [&](const std::string& text, uint32_t weight) {
            for (const std::string& t : tokenize(text)) {
                if (t.size() < 2 || is_stopword(t)) continue;
                auto it = where.find(t);
                if (it == where.end()) { where.emplace(t, p.terms.size()); p.terms.push_back({t, weight}); }
                else p.terms[it->second].second += weight;
                p.len += weight;
            }
        };
        std::string tags_joined;
        for (const std::string& t : d.tags) { if (!tags_joined.empty()) tags_joined += ' '; tags_joined += t; }
        add_field(d.title, W_TITLE);
        add_field(tags_joined, W_TAGS);
        add_field(d.body, W_BODY);
        if (p.len == 0) { err = "the document has no searchable words (it needs a title or some text)"; return false; }
        p.doc = d;
        if (p.doc.created_days <= 0) p.doc.created_days = today_days();
        return true;
    }

    // Caller holds the exclusive lock. Returns the new document id.
    uint32_t append_prepared(const Prepared& p) {
        uint32_t doc = (uint32_t)titles_.size();
        DocMeta m;
        m.post_id = ADDED_POST_ID_BASE + (doc - main_docs_);
        m.type = p.doc.type;
        m.votes = p.doc.votes;
        m.views = p.doc.views;
        m.answers = p.doc.answers;
        m.comments = p.doc.comments;
        m.created_days = p.doc.created_days;
        m.user_added = true;
        m.text_off = delta_body_.size();
        m.text_len = (uint32_t)p.doc.body.size();
        m.owner = p.doc.owner;
        m.license = p.doc.license;
        for (const std::string& t : p.doc.tags) { if (!m.tags.empty()) m.tags += ' '; m.tags += t; }
        delta_body_.push_back(p.doc.body);

        for (const auto& wt : p.terms) {
            uint32_t id;
            auto it = lexicon_.find(wt.first);
            if (it != lexicon_.end()) id = it->second;
            else {
                auto jt = delta_lex_.find(wt.first);
                if (jt != delta_lex_.end()) id = jt->second;
                else {                                           // a brand new word
                    id = main_terms_ + (uint32_t)delta_lex_.size();
                    delta_lex_.emplace(wt.first, id);
                    ac_.add_word(wt.first, 1);
                }
            }
            delta_post_[id].push_back(Posting{doc, wt.second});
        }
        titles_.push_back(p.doc.title);
        doc_len_.push_back(p.len);
        meta_.push_back(std::move(m));

        total_len_ += p.len;                                     // BM25 statistics stay correct
        avgdl_ = (float)(total_len_ / (double)titles_.size());
        if (p.doc.created_days > max_days_) max_days_ = p.doc.created_days;
        if (p.doc.created_days < min_days_ && p.doc.created_days > 0) min_days_ = p.doc.created_days;
        return doc;
    }

    void log_documents(const std::vector<NewDoc>& docs) {
        std::lock_guard<std::mutex> lock(log_mutex_);
        std::ofstream out(seg_ / "added.jsonl", std::ios::app | std::ios::binary);
        for (const NewDoc& d : docs) {
            std::string o = "{\"plain\":true,\"title\":";
            json_str(o, d.title);
            o += ",\"body\":"; json_str(o, d.body);
            o += ",\"tags\":"; json_array(o, d.tags);
            o += ",\"type\":" + std::to_string(d.type);
            o += ",\"votes\":" + std::to_string(d.votes);
            o += ",\"views\":" + std::to_string(d.views);
            o += ",\"answers\":" + std::to_string(d.answers);
            o += ",\"comments\":" + std::to_string(d.comments);
            o += ",\"created\":"; json_str(o, days_to_date(d.created_days));
            o += ",\"owner\":"; json_str(o, d.owner);
            o += ",\"license\":"; json_str(o, d.license);
            o += "}\n";
            out << o;
        }
    }

    // ---------------------------------------------------------------- reading the three input formats
    static std::string trim(const std::string& s) {
        size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
        return a == std::string::npos ? "" : s.substr(a, b - a + 1);
    }

    static std::vector<std::string> split_tags(const std::string& s) {      // "a, b c" / "<a><b>" -> {"a","b","c"}
        std::vector<std::string> v;
        std::string cur;
        auto flush = [&]() { if (!cur.empty() && v.size() < 20) v.push_back(cur); cur.clear(); };
        for (char c : s) {
            if (c == ',' || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '<' || c == '>' || c == ';') flush();
            else cur.push_back((char)std::tolower((unsigned char)c));
        }
        flush();
        return v;
    }

    static double as_number(const JsonValue* v) {
        if (!v) return 0;
        if (v->type == JsonValue::Number) return v->num;
        if (v->type == JsonValue::String) return std::strtod(v->str.c_str(), nullptr);
        if (v->type == JsonValue::Bool) return v->b ? 1 : 0;
        return 0;
    }

    static const JsonValue* first_key(const JsonValue& o, std::initializer_list<const char*> names) {
        for (const char* n : names) { const JsonValue* v = o.get(n); if (v) return v; }
        return nullptr;
    }

    static bool doc_from_json(const JsonValue& o, NewDoc& d, std::string& err) {
        if (o.type != JsonValue::Object) { err = "each document must be a JSON object"; return false; }
        const JsonValue* t = first_key(o, {"Title", "title"});
        if (t && t->type == JsonValue::String) d.title = trim(t->str);
        const JsonValue* b = first_key(o, {"Body", "body", "text", "content"});
        if (b && b->type == JsonValue::String) {
            const JsonValue* plain = o.get("plain");
            bool is_plain = plain && plain->type == JsonValue::Bool && plain->b;
            d.body = (!is_plain && b->str.find('<') != std::string::npos)
                         ? aviation::html_to_text(b->str)         // the dump stores HTML
                         : trim(b->str);
        }
        if (d.title.empty() && d.body.empty()) { err = "a document needs a Title or a Body"; return false; }
        const JsonValue* g = first_key(o, {"Tags", "tags"});
        if (g) {
            if (g->type == JsonValue::Array) {
                for (const JsonValue& e : g->arr) if (e.type == JsonValue::String && d.tags.size() < 20) {
                    auto parts = split_tags(e.str);
                    for (auto& s : parts) if (d.tags.size() < 20) d.tags.push_back(s);
                }
            } else if (g->type == JsonValue::String) d.tags = split_tags(g->str);
        }
        const JsonValue* ty = first_key(o, {"PostTypeId", "type"});
        if (ty) {
            if (ty->type == JsonValue::String && ty->str.size() && (ty->str[0] == 'a' || ty->str[0] == 'A')) d.type = 2;
            else if (as_number(ty) == 2) d.type = 2;
        }
        d.votes = (int32_t)as_number(first_key(o, {"Score", "votes", "score"}));
        d.views = (uint32_t)std::max(0.0, as_number(first_key(o, {"ViewCount", "views"})));
        d.answers = (uint32_t)std::max(0.0, as_number(first_key(o, {"AnswerCount", "answers"})));
        d.comments = (uint32_t)std::max(0.0, as_number(first_key(o, {"CommentCount", "comments"})));
        const JsonValue* c = first_key(o, {"CreationDate", "created"});
        d.created_days = (c && c->type == JsonValue::String) ? aviation::date_to_days(c->str) : 0;
        if (d.created_days <= 0) d.created_days = today_days();
        const JsonValue* ow = first_key(o, {"OwnerDisplayName", "owner", "author"});
        if (ow && ow->type == JsonValue::String && !ow->str.empty()) d.owner = ow->str;
        const JsonValue* li = first_key(o, {"ContentLicense", "license"});
        if (li && li->type == JsonValue::String && !li->str.empty()) d.license = li->str;
        return true;
    }

    static bool docs_from_value(const JsonValue& v, std::vector<NewDoc>& out, std::string& err) {
        if (v.type == JsonValue::Array) {
            for (const JsonValue& e : v.arr) { NewDoc d; if (!doc_from_json(e, d, err)) return false; out.push_back(std::move(d)); }
            return true;
        }
        NewDoc d;
        if (!doc_from_json(v, d, err)) return false;
        out.push_back(std::move(d));
        return true;
    }

    static bool doc_from_text(const std::string& text, NewDoc& d, std::string& err) {
        std::vector<std::string> lines;
        size_t start = 0;
        while (start <= text.size()) {
            size_t nl = text.find('\n', start);
            if (nl == std::string::npos) nl = text.size();
            lines.push_back(text.substr(start, nl - start));
            start = nl + 1;
        }
        size_t i = 0;
        while (i < lines.size() && trim(lines[i]).empty()) i++;
        if (i == lines.size()) { err = "the text file is empty"; return false; }
        std::string title = trim(lines[i++]);
        while (!title.empty() && title[0] == '#') title.erase(0, 1);
        d.title = trim(title);
        size_t j = i;
        while (j < lines.size() && trim(lines[j]).empty()) j++;
        if (j < lines.size()) {
            std::string l = trim(lines[j]);
            if (l.size() >= 5 && std::tolower((unsigned char)l[0]) == 't' && std::tolower((unsigned char)l[1]) == 'a' &&
                std::tolower((unsigned char)l[2]) == 'g' && std::tolower((unsigned char)l[3]) == 's' && l[4] == ':') {
                d.tags = split_tags(l.substr(5));
                i = j + 1;
            }
        }
        std::string body;
        for (; i < lines.size(); i++) { body += lines[i]; body += '\n'; }
        d.body = trim(body);
        d.created_days = today_days();
        return true;
    }

    // ---------------------------------------------------------------- text and JSON helpers
    std::string read_body(const DocMeta& m) {
        if (m.user_added) return delta_body_[(size_t)m.text_off];
        std::lock_guard<std::mutex> lock(text_mutex_);
        std::string s(m.text_len, '\0');
        text_.clear();
        text_.seekg((std::streamoff)m.text_off);
        text_.read(&s[0], (std::streamsize)m.text_len);
        if (!text_) s.clear();
        return s;
    }

    static std::string make_snippet(const std::string& body, const std::vector<std::string>& terms) {
        const size_t WIN = 220;
        if (body.size() <= WIN) return body;
        std::string low = to_lower_ascii(body);                 // same length as body (ASCII only)
        size_t best = std::string::npos;
        for (const std::string& t : terms) {
            size_t p = low.find(t);
            if (p != std::string::npos && (best == std::string::npos || p < best)) best = p;
        }
        size_t start = (best != std::string::npos && best > 60) ? best - 60 : 0;
        if (start > 0) {
            size_t sp = body.find(' ', start);
            if (sp != std::string::npos && sp < start + 40) start = sp + 1;
        }
        while (start < body.size() && (static_cast<unsigned char>(body[start]) & 0xC0) == 0x80) start++;
        size_t end = std::min(body.size(), start + WIN);
        if (end < body.size()) {
            size_t sp = body.rfind(' ', end);
            if (sp != std::string::npos && sp > start + WIN / 2) end = sp;
            while (end > start && (static_cast<unsigned char>(body[end]) & 0xC0) == 0x80) end--;
        }
        std::string out = body.substr(start, end - start);
        if (start > 0) out = "..." + out;
        if (end < body.size()) out += "...";
        return out;
    }

    static std::vector<std::string> split_words(const std::string& s) {
        std::vector<std::string> v;
        size_t i = 0;
        while (i < s.size()) {
            size_t j = s.find(' ', i);
            if (j == std::string::npos) j = s.size();
            if (j > i) v.push_back(s.substr(i, j - i));
            i = j + 1;
        }
        return v;
    }

    static std::string fmt(double x, int digits) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.*f", digits, x);
        return buf;
    }

    static void json_str(std::string& out, const std::string& s) {
        out.push_back('"');
        for (unsigned char c : s) {
            switch (c) {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); out += b; }
                    else out.push_back((char)c);
            }
        }
        out.push_back('"');
    }

    static void json_array(std::string& out, const std::vector<std::string>& v) {
        out.push_back('[');
        for (size_t i = 0; i < v.size(); i++) { if (i) out.push_back(','); json_str(out, v[i]); }
        out.push_back(']');
    }

    fs::path seg_;
    std::unordered_map<std::string, uint32_t> lexicon_;        // main lexicon (never changes after load)
    std::vector<std::string> titles_;
    std::vector<uint32_t> doc_len_;
    std::vector<DocMeta> meta_;
    double total_len_ = 0;
    float avgdl_ = 1;
    int32_t min_days_ = 0, max_days_ = 1;
    uint32_t main_docs_ = 0, main_terms_ = 0;
    barrels::BarrelStore store_;
    Autocomplete ac_;
    std::ifstream text_;
    std::mutex text_mutex_;

    // the delta index (documents added while running)
    std::unordered_map<std::string, uint32_t> delta_lex_;      // new word -> id (ids start at main_terms_)
    std::unordered_map<uint32_t, std::vector<Posting>> delta_post_;
    std::vector<std::string> delta_body_;
    mutable WriterPriorityLock rw_;                             // shared = searching, exclusive = appending (a waiting writer goes first)
    std::mutex log_mutex_;
};

} // namespace aero