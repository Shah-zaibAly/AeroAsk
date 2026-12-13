#pragma once
// aero_engine.hpp -- the search engine core (word query -> ranked results).
//
// HOW A QUERY TRAVELS
//   1. WORDS     : the query is cut into lowercase words with the same tokenizer used at index time;
//                  stop words and 1-letter words are dropped (they are not in the index).
//   2. LEXICON   : each word is turned into a word id. Words that are not in the lexicon are "unknown".
//   3. POSTINGS  : for every known word the posting list (document id, weighted tf) is fetched from the
//                  BARRELS through BarrelStore. Only the barrels these words live in are loaded.
//   4. AND       : documents that contain ALL the words are found by intersecting the lists, starting from
//                  the SHORTEST list and binary-searching the longer ones (so adding words never slows
//                  the query much). If there is no such document (or a word is unknown) we fall back to
//                  OR: documents containing at least one word (matched = "any").
//   5. SCORE     : BM25 per word, summed, then multiplied by a metadata boost
//                  (votes, views, recency). All weights are in RankWeights below -- tune them!
//   6. PAGE      : partial sort for the requested page only; `found` is the total number of matches.
//   7. SUGGEST   : autocomplete (autocomplete.hpp) completes the last typed word from a trie.
//   8. JSON      : snippets are read from text.bin (offset and length from postmeta.bin) only for the
//                  documents on the requested page.
//
// Files read (all in the segment folder): terms.bin, docs.bin, stats.bin, postmeta.bin, text.bin,
// and barrels/ (written by barrelbuilder).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "autocomplete.hpp"
#include "barrel_store.hpp"
#include "indexio.hpp"
#include "textutil.hpp"

namespace aero {

namespace fs = std::filesystem;
using barrels::Posting;

// What we remember about each document (loaded from postmeta.bin).
struct DocMeta {
    uint32_t post_id = 0;
    uint32_t type = 0;            // 1 = question, 2 = answer
    uint32_t parent_id = 0;       // answers: id of their question
    int32_t  votes = 0;           // Stack Exchange score
    uint32_t views = 0;           // questions only; answers inherit their question's views
    uint32_t answers = 0;
    uint32_t comments = 0;
    int32_t  created_days = 0;    // days since 1970-01-01
    uint64_t text_off = 0;        // where the plain text is in text.bin
    uint32_t text_len = 0;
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

class Engine {
public:
    RankWeights weights;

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
        return true;
    }

    uint32_t num_docs() const { return (uint32_t)titles_.size(); }
    uint32_t num_terms() const { return (uint32_t)lexicon_.size(); }
    barrels::BarrelStore& store() { return store_; }

    // ---------------------------------------------------------------- search
    SearchResult search(const std::string& query, uint32_t page = 1, uint32_t size = 10) {
        auto t0 = std::chrono::steady_clock::now();
        SearchResult r;
        r.query = query;
        r.page = page < 1 ? 1 : page;
        r.size = size < 1 ? 1 : (size > 100 ? 100 : size);

        // 1-2. words -> ids
        std::vector<TermList> lists;
        std::unordered_set<std::string> seen;
        for (const std::string& w : tokenize(query)) {
            if (w.size() < 2 || is_stopword(w)) continue;
            if (!seen.insert(w).second) continue;
            auto it = lexicon_.find(w);
            if (it == lexicon_.end()) { r.unknown.push_back(w); continue; }
            TermList tl;
            tl.id = it->second;
            tl.df = store_.df(tl.id);
            tl.idf = std::log(1.0 + (double(num_docs()) - tl.df + 0.5) / (tl.df + 0.5));
            store_.get(tl.id, tl.postings);                       // 3. barrels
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

    // ---------------------------------------------------------------- autocomplete
    std::vector<std::string> suggest(const std::string& input, size_t k = 5) const { return ac_.suggest(input, k); }

    // JSON for GET /api/suggest  ->  { "query": "...", "limit": 5, "suggestions": ["...", ...] }
    std::string suggest_json(const std::string& input, size_t k = 5) const {
        std::string o = "{\"query\":";
        json_str(o, input);
        o += ",\"limit\":" + std::to_string(k) + ",\"suggestions\":";
        json_array(o, ac_.suggest(input, k));
        o += "}";
        return o;
    }

    // ---------------------------------------------------------------- JSON (the API contract in docs/PLAN.md)
    std::string to_json(const SearchResult& r) {
        auto t0 = std::chrono::steady_clock::now();
        std::string o;
        o += "{\"query\":"; json_str(o, r.query);
        o += ",\"page\":" + std::to_string(r.page) + ",\"size\":" + std::to_string(r.size);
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
            o += "}";
        }
        o += "\n],\"cached\":false";
        double build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        o += ",\"search_time_ms\":" + fmt(r.search_ms, 3);
        o += ",\"total_time_ms\":" + fmt(r.search_ms + build_ms, 3) + "}";
        return o;
    }

    // helpers the command-line tool also uses
    const DocMeta& meta(uint32_t doc) const { return meta_[doc]; }
    const std::string& title(uint32_t doc) const { return titles_[doc]; }
    std::string snippet(uint32_t doc, const std::vector<std::string>& terms) {
        return make_snippet(read_body(meta_[doc]), terms);
    }
    static std::string url_of(const DocMeta& m) {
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

private:
    struct TermList {
        uint32_t id = 0;
        uint32_t df = 0;
        double idf = 0;
        std::vector<Posting> postings;
    };

    // BM25 contribution of one word in one document.
    double term_score(const TermList& tl, uint32_t tf, uint32_t doc) const {
        double dl = doc_len_[doc];
        double denom = tf + weights.k1 * (1.0 - weights.b + weights.b * dl / avgdl_);
        return tl.idf * (double(tf) * (weights.k1 + 1.0)) / denom;
    }

    // Metadata boost: 1.0 or more. Uses votes, views and date (three metadata fields).
    double boost(uint32_t doc) const {
        const DocMeta& m = meta_[doc];
        double v = 1.0 + weights.votes * std::log1p((double)std::max(0, m.votes));
        double w = 1.0 + weights.views * std::log1p((double)m.views);
        double rec = 1.0 + weights.recency *
                     std::min(1.0, std::max(0.0, double(m.created_days - min_days_) / double(max_days_ - min_days_)));
        return v * w * rec;
    }

    // Documents that contain EVERY word. Start from the shortest list; for each of its documents,
    // binary-search the other lists (the search position only moves forward).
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
            if (exhausted) break;               // a list ran out: no later document can match everything
            if (ok) hits.push_back(Hit{p.doc, bm * boost(p.doc), bm});
        }
        return hits;
    }

    // Documents that contain AT LEAST ONE word; documents with more words simply score higher.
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

    std::string read_body(const DocMeta& m) {
        std::lock_guard<std::mutex> lock(text_mutex_);
        std::string s(m.text_len, '\0');
        text_.clear();
        text_.seekg((std::streamoff)m.text_off);
        text_.read(&s[0], (std::streamsize)m.text_len);
        if (!text_) s.clear();
        return s;
    }

    // About 220 characters around the first query word (or the start of the text).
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
    std::unordered_map<std::string, uint32_t> lexicon_;
    std::vector<std::string> titles_;
    std::vector<uint32_t> doc_len_;
    std::vector<DocMeta> meta_;
    double avgdl_ = 1;
    int32_t min_days_ = 0, max_days_ = 1;
    barrels::BarrelStore store_;
    Autocomplete ac_;
    std::ifstream text_;
    std::mutex text_mutex_;
};

} // namespace aero
