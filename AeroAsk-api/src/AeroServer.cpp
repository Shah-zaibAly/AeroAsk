// AeroServer.cpp -- the HTTP API of AeroAsk. Connects the web app to the search engine core.
//
// Usage: aeroserver <SEGMENT_DIR> [port=8080] [cache_barrels=16] [embeddings.vec]
//
// Routes (the API contract in docs/PLAN.md):
//   GET  /api/health                        -> { ok, segments, documents, added }
//   GET  /api/search?q=..&page=1&size=10    -> results (see PLAN.md)
//   GET  /api/suggest?q=..&k=5              -> { query, limit, suggestions }
//   POST /api/add_document                  -> { format: "json"|"text"|"manual", ... }
//   POST /api/feedback                      -> { message, email, type, timestamp }  (saved to feedback.jsonl)
//   GET  /api/stats                         -> counters (same field names as the web stats page)
//
// All the real work is in aero_engine.hpp. This file only turns HTTP requests into engine calls.
// Needs third_party/httplib.h (one header, MIT license; run get_httplib.bat to download it).

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>

#include <filesystem>

#include "httplib.h"

#include "aero_engine.hpp"
#include "semantic_search.hpp"

static const size_t MAX_BODY = 20 * 1024 * 1024;        // largest accepted upload: 20 MB

static std::string json_error(const std::string& msg) {
    std::string o = "{\"ok\":false,\"error\":\"";
    for (char c : msg) {
        if (c == '"' || c == '\\') o.push_back('\\');
        if ((unsigned char)c >= 0x20) o.push_back(c);
    }
    return o + "\"}";
}

static std::string json_quote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back((char)c); }
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (c < 0x20) {}
        else o.push_back((char)c);
    }
    return o + "\"";
}

static const char* json_string_field(const aero::JsonValue& v, const char* key, std::string& out) {
    const aero::JsonValue* f = v.get(key);
    if (f && f->type == aero::JsonValue::String) { out = f->str; return key; }
    return nullptr;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "Usage: aeroserver <SEGMENT_DIR> [port=8080] [cache_barrels=16] [embeddings.vec]\n"; return 1; }
    int port = argc > 2 ? std::atoi(argv[2]) : 8080;
    size_t cache = argc > 3 ? (size_t)std::atoi(argv[3]) : 16;

    aero::Engine engine;
    std::string err;
    auto t0 = std::chrono::steady_clock::now();
    if (!engine.load(argv[1], cache, err)) { std::cerr << "Cannot load the index: " << err << "\n"; return 1; }
    double load_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "AeroAsk engine loaded: " << engine.num_docs() << " documents (" << engine.num_added() << " added), "
              << engine.num_terms() << " words in " << load_s << " s\n";

    // Optional semantic model. BM25 remains available if no model is supplied.
    aero::SemanticSearch semantic_search;
    bool semantic_ready = false;
    if (argc > 4) {
        std::string semantic_error;
        auto semantic_t0 = std::chrono::steady_clock::now();
        semantic_ready = semantic_search.load(argv[1], argv[4], semantic_error);
        double semantic_load_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - semantic_t0).count();
        if (semantic_ready) {
            std::cout << "Semantic vectors loaded: " << semantic_search.loaded_vectors()
                      << " (" << semantic_search.dimensions() << " dimensions) in "
                      << semantic_load_ms << " ms\n";
        } else {
            std::cerr << "Semantic search disabled: " << semantic_error << "\n";
        }
    } else {
        std::cout << "No embedding file supplied; semantic endpoint will return 503.\n";
    }

    // feedback: one JSON object per line in feedback.jsonl; the last 10 are kept in memory for /api/stats
    std::string feedback_path = (std::filesystem::path(argv[1]) / "feedback.jsonl").string();
    std::mutex feedback_mutex;
    std::vector<std::string> last_feedback;
    uint64_t feedback_count = 0;
    {
        std::ifstream in(feedback_path);
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            feedback_count++;
            last_feedback.push_back(line);
            if (last_feedback.size() > 10) last_feedback.erase(last_feedback.begin());
        }
    }

    std::atomic<uint64_t> searches{0}, suggests{0}, adds{0};
    std::atomic<uint64_t> search_us_total{0};

    httplib::Server svr;
    svr.set_payload_max_length(MAX_BODY);

    // every answer is JSON and may be read by the web app running on another port (CORS)
    svr.set_default_headers({{"Access-Control-Allow-Origin", "*"},
                             {"Access-Control-Allow-Headers", "Content-Type"},
                             {"Access-Control-Allow-Methods", "GET, POST, OPTIONS"}});
    svr.Options(R"(/api/.*)", [](const httplib::Request&, httplib::Response& res) { res.status = 204; });

    svr.Get("/api/health", [&](const httplib::Request&, httplib::Response& res) {
        res.set_content("{\"ok\":true,\"segments\":1,\"documents\":" + std::to_string(engine.num_docs()) +
                        ",\"added\":" + std::to_string(engine.num_added()) + "}", "application/json; charset=utf-8");
    });

    svr.Get("/api/search", [&](const httplib::Request& req, httplib::Response& res) {
        std::string q = req.get_param_value("q");
        if (q.empty() || q.size() > 500) {
            res.status = 400;
            res.set_content(json_error("missing or too long q parameter"), "application/json; charset=utf-8");
            return;
        }
        int page = req.has_param("page") ? std::atoi(req.get_param_value("page").c_str()) : 1;
        std::string sz = req.has_param("size") ? req.get_param_value("size") : (req.has_param("k") ? req.get_param_value("k") : "10");
        int size = std::atoi(sz.c_str());
        aero::SearchResult r = engine.search(q, page < 1 ? 1 : (uint32_t)page, size < 1 ? 10 : (uint32_t)size);
        searches++;
        search_us_total += (uint64_t)(r.search_ms * 1000);
        res.set_content(engine.to_json(r), "application/json; charset=utf-8");
    });

    // Hybrid BM25 + embedding query expansion endpoint.
    svr.Get("/api/semantic_search", [&](const httplib::Request& req, httplib::Response& res) {
        std::string q = req.get_param_value("q");
        if (q.empty() || q.size() > 500) {
            res.status = 400;
            res.set_content(json_error("missing or too long q parameter"), "application/json; charset=utf-8");
            return;
        }
        if (!semantic_ready) {
            res.status = 503;
            res.set_content(json_error("semantic model is not loaded; pass an embeddings .vec file as the fourth server argument"),
                            "application/json; charset=utf-8");
            return;
        }
        int page = req.has_param("page") ? std::atoi(req.get_param_value("page").c_str()) : 1;
        std::string sz = req.has_param("size") ? req.get_param_value("size") : "10";
        int size = std::atoi(sz.c_str());
        auto result = semantic_search.search(engine, q,
            page < 1 ? 1u : static_cast<uint32_t>(page),
            size < 1 ? 10u : static_cast<uint32_t>(size));
        searches++;
        search_us_total += static_cast<uint64_t>(result.search_ms * 1000);
        res.set_content(engine.to_json(result), "application/json; charset=utf-8");
    });

    // Full text of one post, e.g. /api/document?cord_uid=q49596 (used by the AI summary in the web app).
    svr.Get("/api/document", [&](const httplib::Request& req, httplib::Response& res) {
        std::string id = req.get_param_value("cord_uid");
        if (id.empty() || id.size() > 20) {
            res.status = 400;
            res.set_content(json_error("missing or invalid cord_uid parameter"), "application/json; charset=utf-8");
            return;
        }
        std::string doc = engine.document_json(id);
        if (doc.empty()) {
            res.status = 404;
            res.set_content(json_error("document not found"), "application/json; charset=utf-8");
            return;
        }
        res.set_content(doc, "application/json; charset=utf-8");
    });

    svr.Get("/api/suggest", [&](const httplib::Request& req, httplib::Response& res) {
        std::string q = req.get_param_value("q");
        int k = req.has_param("k") ? std::atoi(req.get_param_value("k").c_str()) : 5;
        if (k < 1) k = 5;
        if (k > 10) k = 10;
        if (q.size() > 200) q.resize(200);
        suggests++;
        res.set_content(engine.suggest_json(q, (size_t)k), "application/json; charset=utf-8");
    });

    svr.Post("/api/add_document", [&](const httplib::Request& req, httplib::Response& res) {
        aero::JsonValue v;
        std::string e;
        if (!aero::JsonParser::parse(req.body, v, e) || v.type != aero::JsonValue::Object) {
            res.status = 400;
            res.set_content(json_error("the request body must be a JSON object"), "application/json; charset=utf-8");
            return;
        }
        std::string format, content, title, body, tags;
        json_string_field(v, "format", format);
        json_string_field(v, "content", content);
        json_string_field(v, "title", title);
        json_string_field(v, "body", body);
        const aero::JsonValue* tg = v.get("tags");
        if (tg && tg->type == aero::JsonValue::String) tags = tg->str;
        if (tg && tg->type == aero::JsonValue::Array)
            for (const aero::JsonValue& t : tg->arr) if (t.type == aero::JsonValue::String) tags += t.str + " ";

        aero::AddResult r;
        if (format == "json") r = engine.add_json(content);
        else if (format == "text") r = engine.add_text(content);
        else if (format == "manual") r = engine.add_manual(title, body, tags);
        else r.error = "format must be json, text or manual";
        if (r.ok) adds += r.added;
        else res.status = 400;
        res.set_content(aero::Engine::add_result_json(r), "application/json; charset=utf-8");
    });

    svr.Post("/api/feedback", [&](const httplib::Request& req, httplib::Response& res) {
        aero::JsonValue v;
        std::string e;
        if (!aero::JsonParser::parse(req.body, v, e) || v.type != aero::JsonValue::Object) {
            res.status = 400;
            res.set_content("{\"message\":\"the request body must be a JSON object\"}", "application/json; charset=utf-8");
            return;
        }
        std::string type = "anonymous", email, message, timestamp;
        json_string_field(v, "type", type);
        json_string_field(v, "email", email);
        json_string_field(v, "message", message);
        json_string_field(v, "timestamp", timestamp);
        if (message.empty() || message.size() > 5000) {
            res.status = 400;
            res.set_content("{\"message\":\"a message of 1 to 5000 characters is required\"}", "application/json; charset=utf-8");
            return;
        }
        std::string line = "{\"type\":" + json_quote(type) + ",\"email\":" + (email.empty() ? std::string("null") : json_quote(email)) +
                           ",\"message\":" + json_quote(message) + ",\"timestamp\":" + json_quote(timestamp) + "}";
        {
            std::lock_guard<std::mutex> lock(feedback_mutex);
            std::ofstream out(feedback_path, std::ios::app | std::ios::binary);
            out << line << "\n";
            feedback_count++;
            last_feedback.push_back(line);
            if (last_feedback.size() > 10) last_feedback.erase(last_feedback.begin());
        }
        res.set_content("{\"ok\":true,\"message\":\"Feedback sent successfully\"}", "application/json; charset=utf-8");
    });

    svr.Get("/api/stats", [&](const httplib::Request&, httplib::Response& res) {
        uint64_t n = searches.load();
        double avg_ms = n ? (double)search_us_total.load() / 1000.0 / (double)n : 0.0;
        std::string fb;
        uint64_t fb_count;
        {
            std::lock_guard<std::mutex> lock(feedback_mutex);
            fb_count = feedback_count;
            for (size_t i = 0; i < last_feedback.size(); i++) { if (i) fb += ","; fb += last_feedback[i]; }
        }
        // the first group of names is what the web stats page already reads; the AI counters are always 0 (no AI features)
        res.set_content("{\"total_searches\":" + std::to_string(n) + ",\"search_cache_hits\":0,\"search_cache_hit_rate\":0"
                        ",\"ai_overview_calls\":0,\"ai_overview_cache_hits\":0,\"ai_overview_cache_hit_rate\":0"
                        ",\"ai_summary_calls\":0,\"ai_summary_cache_hits\":0,\"ai_summary_cache_hit_rate\":0"
                        ",\"ai_api_calls_remaining\":0,\"ai_api_calls_used\":0"
                        ",\"total_feedback_count\":" + std::to_string(fb_count) + ",\"last_10_feedback\":[" + fb + "]"
                        ",\"documents\":" + std::to_string(engine.num_docs()) + ",\"added\":" + std::to_string(engine.num_added()) +
                        ",\"words\":" + std::to_string(engine.num_terms()) + ",\"suggests\":" + std::to_string(suggests.load()) +
                        ",\"avg_search_ms\":" + std::to_string(avg_ms) + "}", "application/json; charset=utf-8");
    });

    svr.set_error_handler([](const httplib::Request&, httplib::Response& res) {
        if (res.body.empty()) res.set_content(json_error("not found"), "application/json; charset=utf-8");
    });

    std::cout << "Listening on http://localhost:" << port << "  (Ctrl+C to stop)\n";
    if (!svr.listen("0.0.0.0", port)) { std::cerr << "Cannot listen on port " << port << " (is it already in use?)\n"; return 1; }
    return 0;
}