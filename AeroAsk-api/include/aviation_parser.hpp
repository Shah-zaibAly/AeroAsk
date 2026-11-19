#pragma once
// aviation_parser.hpp
// Streams Stack Exchange "Posts.xml" and turns each question/answer into a Post.
//
// Why a hand-written parser? In the dump every post is ONE line:
//   <row Id="1" PostTypeId="1" Score="4" ... Body="&lt;p&gt;text..." />
// so we can read the file line by line (constant memory, even for 128 MB)
// instead of loading a whole XML tree.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace aviation {

namespace fs = std::filesystem;

// One searchable item (a question OR an answer).
struct Post {
    uint32_t id = 0;
    uint8_t  type = 0;            // 1 = question, 2 = answer
    uint32_t parent_id = 0;       // answers: the question they belong to
    uint32_t accepted_id = 0;     // questions: id of the accepted answer (0 = none)
    std::string title;            // questions only
    std::string body;             // plain text (HTML removed)
    std::vector<std::string> tags;// questions only
    int32_t  score = 0;
    uint32_t views = 0;           // questions only
    uint32_t answers = 0;         // questions only
    uint32_t comments = 0;
    std::string created;          // e.g. "2014-07-22T16:16:03.733"
    int32_t  created_days = 0;    // days since 1970-01-01 (for recency ranking)
    std::string owner;            // display name (needed for CC BY-SA attribution)
    std::string license;          // "CC BY-SA 3.0" or "CC BY-SA 4.0"
};

// ---------- small helpers ----------

// Append a Unicode code point to s as UTF-8.
inline void append_utf8(std::string& s, uint32_t cp) {
    if (cp < 0x80) {
        s.push_back((char)cp);
    } else if (cp < 0x800) {
        s.push_back((char)(0xC0 | (cp >> 6)));
        s.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        s.push_back((char)(0xE0 | (cp >> 12)));
        s.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        s.push_back((char)(0xF0 | (cp >> 18)));
        s.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        s.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

// Replace &amp; &lt; &gt; &quot; &apos; &nbsp; and numeric &#NN; / &#xHH; with real characters.
inline std::string decode_entities(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') { out.push_back(s[i]); continue; }

        size_t semi = s.find(';', i + 1);
        if (semi == std::string::npos || semi - i > 10) {   // not an entity
            out.push_back('&');
            continue;
        }
        std::string name = s.substr(i + 1, semi - i - 1);

        if      (name == "amp")  out.push_back('&');
        else if (name == "lt")   out.push_back('<');
        else if (name == "gt")   out.push_back('>');
        else if (name == "quot") out.push_back('"');
        else if (name == "apos") out.push_back('\'');
        else if (name == "nbsp") out.push_back(' ');
        else if (name.size() > 1 && name[0] == '#') {
            bool hex = (name[1] == 'x' || name[1] == 'X');
            uint32_t cp = (uint32_t)std::strtoul(name.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10);
            append_utf8(out, cp);
        } else {
            out.append(s, i, semi - i + 1);                  // unknown entity: keep as is
        }
        i = semi;                                            // skip past ';'
    }
    return out;
}

// Remove HTML tags, decode entities, squeeze whitespace.
// Order matters: the XML attribute was already decoded once, so the text is real HTML now.
// Tags are removed FIRST (so "&lt;" inside code snippets survives as a literal '<').
inline std::string html_to_text(const std::string& html) {
    std::string no_tags;
    no_tags.reserve(html.size());
    for (size_t i = 0; i < html.size(); i++) {
        if (html[i] == '<') {
            size_t gt = html.find('>', i + 1);
            if (gt != std::string::npos) {
                no_tags.push_back(' ');                      // tag boundary = word boundary
                i = gt;
                continue;
            }
        }
        no_tags.push_back(html[i]);
    }

    std::string text = decode_entities(no_tags);

    std::string out;                                         // collapse whitespace
    out.reserve(text.size());
    bool pending_space = false;
    for (unsigned char c : text) {
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') { pending_space = true; continue; }
        if (pending_space && !out.empty()) out.push_back(' ');
        pending_space = false;
        out.push_back((char)c);
    }
    return out;
}

// "<flight-planning><airspeed>" -> {"flight-planning", "airspeed"}
inline std::vector<std::string> parse_tags(const std::string& s) {
    std::vector<std::string> tags;
    size_t i = 0;
    while ((i = s.find('<', i)) != std::string::npos) {
        size_t j = s.find('>', i + 1);
        if (j == std::string::npos) break;
        if (j > i + 1) tags.push_back(s.substr(i + 1, j - i - 1));
        i = j + 1;
    }
    return tags;
}

// Days since 1970-01-01 for a calendar date (Howard Hinnant's algorithm).
inline int32_t days_from_civil(int y, unsigned m, unsigned d) {
    y -= (m <= 2);
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int)doe - 719468;
}

// "2014-07-22T16:16:03.733" -> days since epoch (0 if malformed)
inline int32_t date_to_days(const std::string& s) {
    if (s.size() < 10 || s[4] != '-' || s[7] != '-') return 0;
    int y = std::atoi(s.substr(0, 4).c_str());
    int m = std::atoi(s.substr(5, 2).c_str());
    int d = std::atoi(s.substr(8, 2).c_str());
    if (m < 1 || m > 12 || d < 1 || d > 31) return 0;
    return days_from_civil(y, (unsigned)m, (unsigned)d);
}

// Read the raw (still XML-encoded) value of attribute `name` from one <row .../> line.
// We search for ' name="' WITH the leading space, so "Id" does not match inside "ParentId".
// A raw '"' can never appear inside a value (it is written as &quot;), so the next '"' ends it.
inline bool get_attr(const std::string& line, const char* name, std::string& out) {
    std::string key = std::string(" ") + name + "=\"";
    size_t p = line.find(key);
    if (p == std::string::npos) return false;
    size_t start = p + key.size();
    size_t end = line.find('"', start);
    if (end == std::string::npos) return false;
    out.assign(line, start, end - start);
    return true;
}

inline uint32_t to_u32(const std::string& s) { return (uint32_t)std::strtoul(s.c_str(), nullptr, 10); }
inline int32_t  to_i32(const std::string& s) { return (int32_t)std::strtol(s.c_str(), nullptr, 10); }

// ---------- main entry points ----------

// Parse ONE line of Posts.xml. Returns false for anything that is not a question/answer
// (tag wikis, moderator nominations, header/footer lines ...).
inline bool parse_row(const std::string& line, Post& p) {
    if (line.find("<row ") == std::string::npos) return false;

    std::string v;
    if (!get_attr(line, "PostTypeId", v)) return false;
    uint32_t type = to_u32(v);
    if (type != 1 && type != 2) return false;                // only questions and answers

    p = Post{};
    p.type = (uint8_t)type;
    if (get_attr(line, "Id", v))            p.id = to_u32(v);
    if (get_attr(line, "ParentId", v))      p.parent_id = to_u32(v);
    if (get_attr(line, "AcceptedAnswerId", v)) p.accepted_id = to_u32(v);
    if (get_attr(line, "Score", v))         p.score = to_i32(v);
    if (get_attr(line, "ViewCount", v))     p.views = to_u32(v);
    if (get_attr(line, "AnswerCount", v))   p.answers = to_u32(v);
    if (get_attr(line, "CommentCount", v))  p.comments = to_u32(v);
    if (get_attr(line, "CreationDate", v))  { p.created = v; p.created_days = date_to_days(v); }
    if (get_attr(line, "ContentLicense", v)) p.license = decode_entities(v);
    if (get_attr(line, "OwnerDisplayName", v)) p.owner = decode_entities(v);
    if (get_attr(line, "Title", v))         p.title = html_to_text(decode_entities(v));
    if (get_attr(line, "Tags", v))          p.tags = parse_tags(decode_entities(v));
    if (get_attr(line, "Body", v))          p.body = html_to_text(decode_entities(v));

    return p.id != 0;
}

// Stream the whole file; call cb(post) for every question/answer. Returns how many were found.
template <class Callback>
size_t for_each_post(const fs::path& xml_path, Callback&& cb) {
    std::ifstream in(xml_path, std::ios::binary);
    if (!in) return 0;

    size_t count = 0;
    std::string line;
    Post p;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (parse_row(line, p)) { cb(p); ++count; }
    }
    return count;
}

} // namespace aviation
