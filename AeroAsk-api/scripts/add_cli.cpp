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
