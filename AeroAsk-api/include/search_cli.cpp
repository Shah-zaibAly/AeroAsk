// search_cli.cpp -- try the search engine from the command line.

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

#include "aero_engine.hpp"

static void print_human(aero::Engine& e, const aero::SearchResult& r) {
    std::cout << "\nfound " << r.found << " (matched: " << r.matched
              << ") in " << r.search_ms << " ms";

    if (!r.unknown.empty()) {
        std::cout << "   not in the index:";
        for (auto& u : r.unknown) std::cout << " " << u;
    }

    std::cout << "\n\n";

    size_t rank = (size_t)(r.page - 1) * r.size;

    for (const aero::Hit& h : r.hits) {
        const aero::DocMeta& m = e.meta(h.doc);
        std::string snip = e.snippet(h.doc, r.terms);

        if (snip.size() > 130)
            snip = snip.substr(0, 130) + "...";

        std::cout << "#" << ++rank
                  << " [" << (m.type == 1 ? "Q" : "A") << "] score " << h.score
                  << "  votes " << m.votes
                  << "  views " << m.views
                  << "  " << aero::Engine::days_to_date(m.created_days) << "\n"
                  << "    " << e.title(h.doc) << "\n"
                  << "    " << aero::Engine::url_of(m) << "\n"
                  << "    " << snip << "\n\n";
    }
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: search_cli <SEGMENT_DIR> [--page N] [--size N] [words ...]\n";
        return 1;
    }

    std::string seg = argv[1];

    uint32_t page = 1, size = 10;
    std::string query;

    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];

        if (a == "--page" && i + 1 < argc)
            page = (uint32_t)std::atoi(argv[++i]);

        else if (a == "--size" && i + 1 < argc)
            size = (uint32_t)std::atoi(argv[++i]);

        else {
            if (!query.empty()) query += " ";
            query += a;
        }
    }

    aero::Engine engine;
    std::string err;

    auto t0 = std::chrono::steady_clock::now();

    if (!engine.load(seg, 16, err)) {
        std::cerr << "Cannot load the index: " << err << "\n";
        return 1;
    }

    double load_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0
    ).count();

    std::cerr << "loaded " << engine.num_docs()
              << " documents, " << engine.num_terms()
              << " words in " << load_ms << " ms\n";

    auto run = [&](const std::string& q) {
        aero::SearchResult r = engine.search(q, page, size);
        print_human(engine, r);
    };

    if (!query.empty()) {
        run(query);
    }
    else {
        std::string line;

        std::cerr << "type a query (empty line to quit)\n> ";

        while (std::getline(std::cin, line) && !line.empty()) {
            run(line);
            std::cerr << "> ";
        }
    }

    return 0;
}