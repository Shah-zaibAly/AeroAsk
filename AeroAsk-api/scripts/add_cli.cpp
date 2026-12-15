// add_cli.cpp -- add documents to the search engine from the command line.
//
// Usage:
//   add_cli <SEGMENT_DIR> json   <file.json>             one object, an array, or one object per line
//   add_cli <SEGMENT_DIR> text   <file.txt>              line 1 = title, optional "Tags: a, b" line, then the text
//   add_cli <SEGMENT_DIR> manual "<title>" "<text>" ["tag1 tag2"]
//
// The documents are indexed, saved to <SEGMENT_DIR>/added.jsonl (so they survive a restart), and the tool
// then searches for the title of the first added document to show it is already findable.

#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "aero_engine.hpp"

static bool read_file(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    if (out.size() >= 3 && (unsigned char)out[0] == 0xEF && (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF)
        out.erase(0, 3);                                        // skip a UTF-8 byte-order mark (PowerShell adds one)
    return true;
}
int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "Usage:\n  add_cli <SEGMENT_DIR> json <file.json>\n  add_cli <SEGMENT_DIR> text <file.txt>\n"
                     "  add_cli <SEGMENT_DIR> manual \"<title>\" \"<text>\" [\"tags\"]\n";
        return 1;
    }
    aero::Engine engine;
    std::string err;
    if (!engine.load(argv[1], 16, err)) { std::cerr << "Cannot load the index: " << err << "\n"; return 1; }
    uint32_t before = engine.num_docs();

    std::string mode = argv[2];
    aero::AddResult res;
    if (mode == "json" || mode == "text") {
        std::string content;
        if (!read_file(argv[3], content)) { std::cerr << "Cannot read " << argv[3] << "\n"; return 1; }
        res = (mode == "json") ? engine.add_json(content) : engine.add_text(content);
    } else if (mode == "manual") {
        if (argc < 5) { std::cerr << "manual needs a title and a text\n"; return 1; }
        res = engine.add_manual(argv[3], argv[4], argc > 5 ? argv[5] : "");
    } else { std::cerr << "unknown mode: " << mode << "\n"; return 1; }

    if (!res.ok) { std::cerr << "NOT ADDED: " << res.error << "\n"; return 2; }
    std::cout << "added " << res.added << " document(s) in " << res.ms << " ms   (documents: " << before
              << " -> " << res.total_documents << ")\n";

    uint32_t id = res.doc_ids[0];
    std::string title = engine.title(id);
    aero::SearchResult sr = engine.search(title, 1, 10);
    int rank = 0;
    for (size_t i = 0; i < sr.hits.size(); i++) if (sr.hits[i].doc == id) rank = (int)i + 1;
    std::cout << "searching for its title \"" << title << "\": found " << sr.found << " results, the new document is "
              << (rank ? "result #" + std::to_string(rank) : std::string("not in the first 10")) << "\n";
    return 0;
}