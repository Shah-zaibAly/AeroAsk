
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