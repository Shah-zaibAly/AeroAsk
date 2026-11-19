// parse_check.cpp  --  quick health check for the Aviation parser.
// Usage: parse_check <path/to/Posts.xml>
// Prints counts, median words, and one sample question + answer.

#include <algorithm>
#include <chrono>
#include <iostream>
#include <sstream>

#include "aviation_parser.hpp"

static size_t word_count(const std::string& s) {
    std::istringstream ss(s);
    std::string w;
    size_t n = 0;
    while (ss >> w) ++n;
    return n;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "Usage: parse_check <Posts.xml>\n"; return 1; }

    auto t0 = std::chrono::steady_clock::now();
    size_t questions = 0, answers = 0;
    std::vector<size_t> words;
    aviation::Post first_q, first_a;
    bool have_q = false, have_a = false;

    size_t total = aviation::for_each_post(argv[1], [&](const aviation::Post& p) {
        words.push_back(word_count(p.title + " " + p.body));
        if (p.type == 1) { ++questions; if (!have_q) { first_q = p; have_q = true; } }
        else             { ++answers;   if (!have_a) { first_a = p; have_a = true; } }
    });

    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (total == 0) { std::cerr << "No posts parsed. Is the path right?\n"; return 1; }

    std::nth_element(words.begin(), words.begin() + words.size() / 2, words.end());
    std::cout << "Questions: " << questions << "\nAnswers:   " << answers
              << "\nTotal:     " << total
              << "\nMedian words: " << words[words.size() / 2]
              << "\nParse time: " << secs << " s\n\n";

    auto show = [](const char* label, const aviation::Post& p) {
        std::cout << "--- " << label << " ---\n"
                  << "id=" << p.id << " parent=" << p.parent_id << " score=" << p.score
                  << " views=" << p.views << " created=" << p.created
                  << " (days=" << p.created_days << ") license=" << p.license << "\n"
                  << "title: " << p.title << "\ntags:";
        for (auto& t : p.tags) std::cout << " [" << t << "]";
        std::cout << "\nbody: " << p.body.substr(0, 200) << "...\n\n";
    };
    if (have_q) show("first question", first_q);
    if (have_a) show("first answer", first_a);
    return 0;
}
