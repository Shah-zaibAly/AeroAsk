#pragma once
// index_config.hpp -- numbers that the INDEXER and the "add a document later" code must share.
//
// A word in the title or in the tags counts 3x, a word in the body 1x. ForwardIndex.cpp uses these when it
// builds the index; aero_engine.hpp uses the same ones when a document is added afterwards. If they ever
// differed, an added document would rank differently from an indexed one.

#include <cstdint>

namespace aero {
constexpr uint32_t W_TITLE = 3;
constexpr uint32_t W_TAGS  = 3;
constexpr uint32_t W_BODY  = 1;
}