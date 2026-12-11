
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "barrel_store.hpp"
#include "indexio.hpp"
#include "textutil.hpp"

namespace aero {

namespace fs = std::filesystem;
using barrels::Posting;

// What we remember about each document (loaded from postmeta.bin).
struct DocMeta {
    uint32_t post_id = 0;
    uint32_t type = 0;
    uint32_t parent_id = 0;
    int32_t votes = 0;
    uint32_t views = 0;
    uint32_t answers = 0;
    uint32_t comments = 0;
    int32_t created_days = 0;
    uint64_t text_off = 0;
    uint32_t text_len = 0;
    std::string owner, license, tags;
};

// All the numbers that decide the ranking.
struct RankWeights {
    double k1 = 1.2;
    double b = 0.75;
    double votes = 0.15;
    double views = 0.05;
    double recency = 0.10;
};

struct Hit {
    uint32_t doc = 0;
    double score = 0;
    double bm25 = 0;
};

struct SearchResult {
    std::string query;
    std::vector<std::string> terms;
    std::vector<std::string> unknown;
    std::string matched = "none";
    uint64_t found = 0;
    uint32_t page = 1, size = 10;
    double search_ms = 0;
    std::vector<Hit> hits;
};

class Engine {
public:
    RankWeights weights;

    // ------------------------------ COMMIT 2: LOAD INDEX

    bool load(const fs::path& seg, size_t cache_barrels, std::string& err) {
        seg_ = seg;
        {
            std::ifstream in(seg / "terms.bin", std::ios::binary);
            if (!in) { err = "Cannot open terms.bin"; return false; }
            uint32_t n = read_u32(in);
            lexicon_.reserve((size_t)n * 2);
            for (uint32_t id = 0; id < n; id++)
                lexicon_.emplace(read_string(in), id);
        }
        {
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
        {
            std::ifstream in(seg / "stats.bin", std::ios::binary);
            if (!in) { err = "Cannot open stats.bin"; return false; }
            read_u32(in);
            avgdl_ = read_f32(in);
            if (avgdl_ <= 0) avgdl_ = 1;
        }
        {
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

        if (meta_.size() != titles_.size()) {
            err = "docs.bin and postmeta.bin disagree";
            return false;
        }

        min_days_ = 1 << 30;
        max_days_ = 0;

        for (const DocMeta& m : meta_) {
            if (m.created_days <= 0) continue;
            min_days_ = std::min(min_days_, m.created_days);
            max_days_ = std::max(max_days_, m.created_days);
        }

        if (max_days_ <= min_days_) {
            min_days_ = 0;
            max_days_ = 1;
        }

        if (!store_.open(seg / "barrels", cache_barrels)) {
            err = "Cannot open barrels (run barrels.bat build first)";
            return false;
        }

        text_.open(seg / "text.bin", std::ios::binary);
        if (!text_) {
            err = "Cannot open text.bin";
            return false;
        }

        return true;
    }

    uint32_t num_docs() const { return (uint32_t)titles_.size(); }
    uint32_t num_terms() const { return (uint32_t)lexicon_.size(); }
    barrels::BarrelStore& store() { return store_; }

    // ------------------------------ COMMIT 3: SEARCH

    SearchResult search(const std::string& query,
                        uint32_t page = 1,
                        uint32_t size = 10) {

        auto t0 = std::chrono::steady_clock::now();

        SearchResult r;
        r.query = query;
        r.page = page < 1 ? 1 : page;
        r.size = size < 1 ? 1 : (size > 100 ? 100 : size);

        // 1-2. Convert query words into word IDs
        std::vector<TermList> lists;
        std::unordered_set<std::string> seen;

        for (const std::string& w : tokenize(query)) {
            if (w.size() < 2 || is_stopword(w)) continue;
            if (!seen.insert(w).second) continue;

            auto it = lexicon_.find(w);

            if (it == lexicon_.end()) {
                r.unknown.push_back(w);
                continue;
            }

            TermList tl;
            tl.id = it->second;
            tl.df = store_.df(tl.id);

            tl.idf = std::log(
                1.0 + (double(num_docs()) - tl.df + 0.5) / (tl.df + 0.5)
            );

            store_.get(tl.id, tl.postings);

            r.terms.push_back(w);
            lists.push_back(std::move(tl));
        }

        // 3-4. AND matching first, OR as fallback
        std::vector<Hit> hits;

        if (!lists.empty() && r.unknown.empty())
            hits = intersect_and_score(lists);

        if (!hits.empty()) {
            r.matched = "all";
        }
        else if (!lists.empty()) {
            hits = union_and_score(lists);

            if (!hits.empty())
                r.matched = "any";
        }

        // 5. Pagination and sorting
        r.found = hits.size();

        size_t begin = (size_t)(r.page - 1) * r.size;

        if (begin < hits.size()) {
            size_t end = std::min(hits.size(), begin + r.size);

            std::partial_sort(
                hits.begin(),
                hits.begin() + (std::ptrdiff_t)end,
                hits.end(),
                [](const Hit& a, const Hit& b) {
                    return a.score != b.score
                        ? a.score > b.score
                        : a.doc < b.doc;
                }
            );

            r.hits.assign(
                hits.begin() + (std::ptrdiff_t)begin,
                hits.begin() + (std::ptrdiff_t)end
            );
        }

        r.search_ms =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - t0
            ).count();

        return r;
    }

private:

    // Stores the posting list and scoring information for one query word.
    struct TermList {
        uint32_t id = 0;
        uint32_t df = 0;
        double idf = 0;
        std::vector<Posting> postings;
    };

    // BM25 contribution of one word in one document.
    double term_score(const TermList& tl, uint32_t tf, uint32_t doc) const {
        double dl = doc_len_[doc];

        double denom = tf + weights.k1 *
            (1.0 - weights.b + weights.b * dl / avgdl_);

        return tl.idf * (double(tf) * (weights.k1 + 1.0)) / denom;
    }

    // Metadata boost using votes, views and date.
    double boost(uint32_t doc) const {
        const DocMeta& m = meta_[doc];

        double v = 1.0 + weights.votes *
            std::log1p((double)std::max(0, m.votes));

        double w = 1.0 + weights.views *
            std::log1p((double)m.views);

        double rec = 1.0 + weights.recency *
            std::min(1.0, std::max(0.0,
                double(m.created_days - min_days_) /
                double(max_days_ - min_days_)));

        return v * w * rec;
    }

    // Documents that contain EVERY word.
    std::vector<Hit> intersect_and_score(std::vector<TermList>& lists) const {
        std::vector<size_t> order(lists.size());

        for (size_t i = 0; i < order.size(); i++)
            order[i] = i;

        std::sort(order.begin(), order.end(),
            [&](size_t a, size_t b) {
                return lists[a].postings.size() <
                       lists[b].postings.size();
            });

        const TermList& first = lists[order[0]];

        std::vector<size_t> pos(order.size(), 0);
        std::vector<Hit> hits;

        for (const Posting& p : first.postings) {
            bool ok = true, exhausted = false;

            double bm = term_score(first, p.tf, p.doc);

            for (size_t k = 1; k < order.size(); k++) {
                const std::vector<Posting>& L =
                    lists[order[k]].postings;

                pos[k] = (size_t)(
                    std::lower_bound(
                        L.begin() + (std::ptrdiff_t)pos[k],
                        L.end(),
                        p.doc,
                        [](const Posting& a, uint32_t d) {
                            return a.doc < d;
                        }
                    ) - L.begin()
                );

                if (pos[k] == L.size()) {
                    exhausted = true;
                    ok = false;
                    break;
                }

                if (L[pos[k]].doc != p.doc) {
                    ok = false;
                    break;
                }

                bm += term_score(lists[order[k]], L[pos[k]].tf, p.doc);
            }

            if (exhausted) break;

            if (ok)
                hits.push_back(Hit{p.doc, bm * boost(p.doc), bm});
        }

        return hits;
    }

    // Documents that contain AT LEAST ONE word.
    std::vector<Hit> union_and_score(
        const std::vector<TermList>& lists
    ) const {

        std::vector<double> acc(num_docs(), 0.0);
        std::vector<uint32_t> touched;

        for (const TermList& tl : lists) {
            for (const Posting& p : tl.postings) {
                if (acc[p.doc] == 0.0)
                    touched.push_back(p.doc);

                acc[p.doc] += term_score(tl, p.tf, p.doc);
            }
        }

        std::vector<Hit> hits;
        hits.reserve(touched.size());

        for (uint32_t d : touched)
            hits.push_back(Hit{d, acc[d] * boost(d), acc[d]});

        return hits;
    }

    // ------------------------------ DATA MEMBERS

    fs::path seg_;

    std::unordered_map<std::string, uint32_t> lexicon_;
    std::vector<std::string> titles_;
    std::vector<uint32_t> doc_len_;
    std::vector<DocMeta> meta_;

    double avgdl_ = 1;
    int32_t min_days_ = 0, max_days_ = 1;

    barrels::BarrelStore store_;
    std::ifstream text_;
};

} // namespace aero
