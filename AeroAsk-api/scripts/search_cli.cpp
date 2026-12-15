// search_cli.cpp -- try the search engine from the command line (no server needed).
//
// Usage: search_cli <SEGMENT_DIR> [--json] [--suggest] [--page N] [--size N] [words ...]
//   with words    : runs that one query and prints the results
//   without words : interactive mode, type a query and press Enter (empty line or Ctrl+Z to quit)
// Examples:
//   search_cli data\segment stall warning
//   search_cli data\segment --page 2 --size 5 angle of attack
//   search_cli data\segment --json stall
//   search_cli data\segment --suggest angle of att      (autocomplete for what has been typed so far)

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include "aero_engine.hpp"

static void print_human(aero::Engine& e, const aero::SearchResult& r) {
    std::cout << "\nfound " << r.found << " (matched: " << r.matched << ") in " << r.search_ms << " ms";
    if (!r.unknown.empty()) {
        std::cout << "   not in the index:";
        for (auto& u : r.unknown) std::cout << " " << u;
    }
    std::cout << "\n\n";
    size_t rank = (size_t)(r.page - 1) * r.size;
    for (const aero::Hit& h : r.hits) {
        const aero::DocMeta& m = e.meta(h.doc);
        std::string snip = e.snippet(h.doc, r.terms);
        if (snip.size() > 130) snip = snip.substr(0, 130) + "...";
        std::cout << "#" << ++rank << " [" << (m.type == 1 ? "Q" : "A") << "] score " << h.score
                  << "  votes " << m.votes << "  views " << m.views << "  " << aero::Engine::days_to_date(m.created_days) << "\n"
                  << "    " << e.title(h.doc) << "\n"
                  << "    " << aero::Engine::url_of(m) << "\n"
                  << "    " << snip << "\n\n";
    }
}

static long rss_kb() {                     // memory in use (Linux only; skipped elsewhere)
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("VmRSS:", 0) == 0) return std::atol(line.c_str() + 6);
    return -1;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "Usage: search_cli <SEGMENT_DIR> [--json] [--page N] [--size N] [words ...]\n"; return 1; }
    std::string seg = argv[1];
    bool json = false, suggest = false;
    uint32_t page = 1, size = 10;
    std::string query;
    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--json") json = true;
        else if (a == "--suggest") suggest = true;
        else if (a == "--page" && i + 1 < argc) page = (uint32_t)std::atoi(argv[++i]);
        else if (a == "--size" && i + 1 < argc) size = (uint32_t)std::atoi(argv[++i]);
        else { if (!query.empty()) query += " "; query += a; }
    }

    aero::Engine engine;
    std::string err;
    auto t0 = std::chrono::steady_clock::now();
    if (!engine.load(seg, 16, err)) { std::cerr << "Cannot load the index: " << err << "\n"; return 1; }
    double load_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!json) std::cerr << "loaded " << engine.num_docs() << " documents, " << engine.num_terms()
                         << " words in " << load_ms << " ms\n";

    auto run = [&](const std::string& q) {
        if (suggest) {
            auto s0 = std::chrono::steady_clock::now();
            std::vector<std::string> sug = engine.suggest(q, 5);
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s0).count();
            if (json) std::cout << engine.suggest_json(q, 5) << "\n";
            else {
                std::cout << "\nsuggestions for \"" << q << "\" (" << ms << " ms):\n";
                for (const auto& x : sug) std::cout << "  " << x << "\n";
                if (sug.empty()) std::cout << "  (none)\n";
            }
            return;
        }
        aero::SearchResult r = engine.search(q, page, size);
        if (json) std::cout << engine.to_json(r) << "\n";
        else print_human(engine, r);
    };

    if (!query.empty()) run(query);
    else {
        std::string line;
        std::cerr << "type a query (empty line to quit)\n> ";
        while (std::getline(std::cin, line) && !line.empty()) { run(line); std::cerr << "> "; }
    }
    long rss = rss_kb();
    if (!json && rss > 0) std::cerr << "memory in use: " << rss / 1024 << " MB (barrels cached: "
                                    << engine.store().cached_barrels() << ")\n";
    return 0;
}
