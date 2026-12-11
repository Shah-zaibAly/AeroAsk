#include <iostream>
#include <string>

#include "aero_engine.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: search_cli <SEGMENT_DIR> [--json] [--page N] [--size N] [words ...]\n";
        return 1;
    }

    std::string seg = argv[1];

    aero::Engine engine;
    std::string err;

    if (!engine.load(seg, 16, err)) {
        std::cerr << "Cannot load the index: " << err << "\n";
        return 1;
    }

    std::cout << "loaded " << engine.num_docs() << " documents, "
              << engine.num_terms() << " words\n";

    return 0;
}