
// ForwardIndex.cpp  (Aviation Stack Exchange version)
//
// Usage:  forwardindex <Posts.xml> <SEGMENT_DIR>
// Next:   invertedindex <SEGMENT_DIR>   (builds the inverted index)
//
// What this tool does
//   1. PASS 1  - read every question once and remember its title, tags and view count.
//                (Answers have no title/tags/views of their own, so they inherit them.)
//   2. PASS 2  - for every question/answer ("document"):
//                  * tokenize title, tags and body
//                  * count term frequencies with FIELD WEIGHTS (title/tags > body)
//                  * give every new word the next free term id  -> LEXICON (terms.bin)
//                  * store (termId, weightedTf) pairs            -> FORWARD INDEX (forward.bin)
//                  * store metadata for ranking/display          -> docs.bin, postmeta.bin
//                  * store the plain text for snippets           -> text.bin
//
// Files written into SEGMENT_DIR
//   terms.bin    : u32 count, then count x string        (termId = position in this list)
//   forward.bin  : u32 numDocs, then per doc: u32 n, n x (u32 termId, u32 tf)
//   stats.bin    : u32 numDocs, f32 avgDocLen
//   docs.bin     : u32 numDocs, per doc: string uid("q123"/"a456"), string title, string "", u32 docLen
//   postmeta.bin : u32 numDocs, per doc:
//                    u32 postId, u32 type(1=Q,2=A), u32 parentId, u32 score(int32), u32 views,
//                    u32 answerCount, u32 commentCount, u32 createdDays(int32),
//                    u64 textOffset, u32 textLen, string owner, string license, string tags
//   text.bin     : the plain-text bodies, back to back (offset/len are in postmeta.bin)
 
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unordered_map>
#include <vector>
 
#include "aviation_parser.hpp"
#include "index_config.hpp"
#include "indexio.hpp"
#include "textutil.hpp"
 
namespace fs = std::filesystem;
 
// Field weights ("frequency AND position" ranking): a word in the title or tags counts 3x, a word in the body 1x.
// They live in index_config.hpp so that documents added later use exactly the same weights.
using aero::W_TITLE;
using aero::W_TAGS;
using aero::W_BODY;
 
// What an answer inherits from its question.
struct QuestionInfo {
    std::string title;
    std::string tags;      // space separated
    uint32_t views = 0;
    uint32_t answers = 0;
};
 
// Everything we remember about one indexed document.
struct DocRecord {
    uint32_t post_id = 0, type = 0, parent_id = 0;
    int32_t  score = 0;
    uint32_t views = 0, answers = 0, comments = 0;
    int32_t  created_days = 0;
    uint64_t text_off = 0;
    uint32_t text_len = 0, doc_len = 0;
    std::string title, tags, owner, license;
};
 
