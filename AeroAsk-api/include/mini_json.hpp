
#pragma once
// mini_json.hpp -- a small JSON reader (no external library needed).
// Handles objects, arrays, strings (with \n \" \uXXXX escapes), numbers, true/false/null.
// Used to read documents that are added as JSON files and to replay the log of added documents.
 
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
 
namespace aero {
 
struct JsonValue {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<JsonValue> arr;
    std::vector<std::pair<std::string, JsonValue>> obj;
 
    // Look up a key of an object, ignoring upper/lower case ("Title" finds "title").
    const JsonValue* get(const std::string& key) const {
        for (const auto& kv : obj)
            if (iequals(kv.first, key)) return &kv.second;
        return nullptr;
    }
 
private:
    static bool iequals(const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++) {
            char x = a[i], y = b[i];
            if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
            if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
            if (x != y) return false;
        }
        return true;
    }
};


class JsonParser {
public:
    // Parses ONE complete JSON value. Returns false (and sets err) on any problem or trailing text.
    static bool parse(const std::string& text, JsonValue& out, std::string& err) {
        JsonParser p(text);
        p.skip_ws();
        if (!p.value(out, 0)) { err = p.err_.empty() ? "invalid JSON" : p.err_; return false; }
        p.skip_ws();
        if (p.pos_ != text.size()) { err = "unexpected text after the JSON value"; return false; }
        return true;
    }

private:
    explicit JsonParser(const std::string& s) : s_(s) {}

    const std::string& s_;
    size_t pos_ = 0;
    std::string err_;

    bool fail(const char* m) { if (err_.empty()) err_ = std::string(m) + " at position " + std::to_string(pos_); return false; }
    void skip_ws() { while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\n' || s_[pos_] == '\r' || s_[pos_] == '\t')) pos_++; }

    bool value(JsonValue& v, int depth) {
        if (depth > 32) return fail("JSON nested too deeply");
        if (pos_ >= s_.size()) return fail("unexpected end");
        char c = s_[pos_];
        if (c == '{') return object(v, depth);
        if (c == '[') return array(v, depth);
        if (c == '"') { v.type = JsonValue::String; return string(v.str); }
        if (s_.compare(pos_, 4, "true") == 0) { v.type = JsonValue::Bool; v.b = true; pos_ += 4; return true; }
        if (s_.compare(pos_, 5, "false") == 0) { v.type = JsonValue::Bool; v.b = false; pos_ += 5; return true; }
        if (s_.compare(pos_, 4, "null") == 0) { v.type = JsonValue::Null; pos_ += 4; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const char* start = s_.c_str() + pos_;
            char* end = nullptr;
            double d = std::strtod(start, &end);
            if (end == start) return fail("bad number");
            v.type = JsonValue::Number; v.num = d; pos_ += (size_t)(end - start);
            return true;
        }
        return fail("unexpected character");
    }

     bool object(JsonValue& v, int depth) {
        v.type = JsonValue::Object;
        pos_++;                                           // {
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') { pos_++; return true; }
        while (true) {
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected a key");
            std::string key;
            if (!string(key)) return false;
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ':') return fail("expected ':'");
            pos_++;
            skip_ws();
            JsonValue child;
            if (!value(child, depth + 1)) return false;
            v.obj.emplace_back(std::move(key), std::move(child));
            skip_ws();
            if (pos_ < s_.size() && s_[pos_] == ',') { pos_++; continue; }
            if (pos_ < s_.size() && s_[pos_] == '}') { pos_++; return true; }
            return fail("expected ',' or '}'");
        }
    }

    bool array(JsonValue& v, int depth) {
        v.type = JsonValue::Array;
        pos_++;                                           // [
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ']') { pos_++; return true; }
        while (true) {
            skip_ws();
            JsonValue child;
            if (!value(child, depth + 1)) return false;
            v.arr.push_back(std::move(child));
            skip_ws();
            if (pos_ < s_.size() && s_[pos_] == ',') { pos_++; continue; }
            if (pos_ < s_.size() && s_[pos_] == ']') { pos_++; return true; }
            return fail("expected ',' or ']'");
        }
    }

    static void put_utf8(std::string& s, uint32_t cp) {
        if (cp < 0x80) s.push_back((char)cp);
        else if (cp < 0x800) { s.push_back((char)(0xC0 | (cp >> 6))); s.push_back((char)(0x80 | (cp & 0x3F))); }
        else if (cp < 0x10000) { s.push_back((char)(0xE0 | (cp >> 12))); s.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); s.push_back((char)(0x80 | (cp & 0x3F))); }
        else { s.push_back((char)(0xF0 | (cp >> 18))); s.push_back((char)(0x80 | ((cp >> 12) & 0x3F))); s.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); s.push_back((char)(0x80 | (cp & 0x3F))); }
    }

    bool hex4(uint32_t& out) {
        if (pos_ + 4 > s_.size()) return fail("bad \\u escape");
        out = 0;
        for (int i = 0; i < 4; i++) {
            char c = s_[pos_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') out |= (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= (uint32_t)(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }
 bool string(std::string& out) {
        pos_++;                                           // opening "
        out.clear();
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c != '\\') { out.push_back(c); continue; }
            if (pos_ >= s_.size()) break;
            char e = s_[pos_++];
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00 && pos_ + 6 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                        pos_ += 2;                        // surrogate pair
                        uint32_t lo = 0;
                        if (!hex4(lo)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    put_utf8(out, cp);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }
};

} // namespace aero
