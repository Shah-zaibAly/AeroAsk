// search_cli.cpp -- try the search engine from the command line.

#include <chrono>
#include <iostream>
#include <string>

#include "aero_engine.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: search_cli <SEGMENT_DIR>\n";
        return 1;
    }

    std::string seg = argv[1];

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

    return 0;
}