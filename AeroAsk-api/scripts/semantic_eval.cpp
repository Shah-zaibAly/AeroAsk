// Evaluate AeroAsk BM25 vs hybrid semantic retrieval.
// qrels TSV format: one query per line, then TAB, then comma-separated relevant docIds.
// Example: stall warning<TAB>12,45,91
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>
#include "aero_engine.hpp"
#include "semantic_search.hpp"

struct QueryCase {
    std::string query;
    std::unordered_set<uint32_t> relevant;
};

static std::vector<QueryCase> load_qrels(const std::string& path) {
    std::ifstream in(path);
    std::vector<QueryCase> cases;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        QueryCase c;
        c.query = line.substr(0, tab);
        std::stringstream ids(line.substr(tab + 1));
        std::string id;
        while (std::getline(ids, id, ',')) {
            try { c.relevant.insert(static_cast<uint32_t>(std::stoul(id))); }
            catch (...) {}
        }
        if (!c.query.empty() && !c.relevant.empty()) cases.push_back(std::move(c));
    }
    return cases;
}

struct Metrics { double p10=0, recall10=0, mrr10=0, ndcg10=0; };

static Metrics score(const std::vector<aero::Hit>& hits,
                     const std::unordered_set<uint32_t>& relevant) {
    Metrics m;
    int found_rel = 0;
    double dcg = 0.0, ideal = 0.0;
    for (size_t i = 0; i < 10; ++i) {
        bool rel = i < hits.size() && relevant.count(hits[i].doc);
        if (rel) {
            ++found_rel;
            if (m.mrr10 == 0.0) m.mrr10 = 1.0 / double(i + 1);
            dcg += 1.0 / std::log2(double(i) + 2.0);
        }
        if (i < relevant.size()) ideal += 1.0 / std::log2(double(i) + 2.0);
    }
    m.p10 = found_rel / 10.0;
    m.recall10 = relevant.empty() ? 0.0 : double(found_rel) / relevant.size();
    m.ndcg10 = ideal > 0.0 ? dcg / ideal : 0.0;
    return m;
}

static void add(Metrics& a, const Metrics& b) {
    a.p10 += b.p10; a.recall10 += b.recall10;
    a.mrr10 += b.mrr10; a.ndcg10 += b.ndcg10;
}
static void print(const char* name, Metrics m, size_t n) {
    double d = n ? double(n) : 1.0;
    std::cout << name << "  P@10=" << m.p10/d
              << "  Recall@10=" << m.recall10/d
              << "  MRR@10=" << m.mrr10/d
              << "  nDCG@10=" << m.ndcg10/d << "\n";
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: semantic_eval <SEGMENT_DIR> <EMBEDDINGS.vec> <qrels.tsv>\n";
        return 1;
    }
    aero::Engine engine;
    std::string error;
    if (!engine.load(argv[1], 16, error)) {
        std::cerr << "Index load failed: " << error << "\n"; return 1;
    }
    aero::SemanticSearch semantic;
    if (!semantic.load(argv[1], argv[2], error)) {
        std::cerr << "Embedding load failed: " << error << "\n"; return 1;
    }
    auto cases = load_qrels(argv[3]);
    if (cases.empty()) {
        std::cerr << "No valid qrels. Each line must be query<TAB>docId,docId,...\n";
        return 1;
    }

    Metrics bm25, hybrid;
    for (const auto& c : cases) {
        auto b = engine.search(c.query, 1, 10);
        auto h = semantic.search(engine, c.query, 1, 10);
        add(bm25, score(b.hits, c.relevant));
        add(hybrid, score(h.hits, c.relevant));
    }
    std::cout << "Evaluated " << cases.size() << " queries\n";
    print("BM25 ", bm25, cases.size());
    print("Hybrid", hybrid, cases.size());
    return 0;
}
