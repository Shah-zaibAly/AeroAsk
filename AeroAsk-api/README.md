# AeroAsk: Lexicon, Forward Index, Inverted Index and Barrels

CS-250 Data Structures and Algorithms, Semester Project, Deliverables 2 and 3
Class: BESE-2025

**Group members:** Shahzaib Ali | Syed Muhammad Usman Shah | Hassan Ghazi

This package contains the code that builds the **lexicon**, the **forward index** and the
**inverted index** for our search engine over the **Aviation Stack Exchange** data dump.
All index data is stored in plain binary files (no database). The inverted index is then
split into **barrels** so a query only loads the few barrels it needs.

## Dataset

- **Source:** Stack Exchange Data Dump (2025-12-31), site `aviation.stackexchange.com`
  (archive.org).
- **Items:** every question and every answer is one document, 77,883 in total
  (26,974 questions + 50,909 answers). Tag wikis and moderator posts are ignored.
- **Median length:** 119 words.
- **License:** CC BY-SA 3.0 and CC BY-SA 4.0 (set per post by the `ContentLicense` field).
  Content belongs to its authors and Stack Exchange; we keep the author name and license
  with every document so results can be attributed.

## What is in this package

| Path | Purpose |
|---|---|
| `include/aviation_parser.hpp` | Reads `Posts.xml` line by line, decodes XML/HTML, returns a `Post` (title, text, tags, score, views, dates, ...) |
| `src/ForwardIndex.cpp` | Builds the **lexicon** (`terms.bin`) and the **forward index** (`forward.bin`) plus metadata files |
| `src/InvertedIndex.cpp` | Builds the **inverted index** (`inverted.bin`, `termdir.bin`) from the forward index |
| `src/BarrelBuilder.cpp` | Splits the inverted index into barrels (three assignment rules) and compares their balance |
| `include/barrel_store.hpp` | Loads barrels on demand with an LRU cache and a hard memory cap |
| `include/indexio.hpp` | Binary read/write helpers |
| `include/textutil.hpp` | Tokenizer and stop-word list |
| `scripts/parse_check.cpp` | Tool: checks the parser (counts, median words, sample posts) |
| `scripts/inverted_lookup.cpp` | Tool: shows how one word is found: word -> id -> postings -> documents |
| `scripts/barrel_lookup.cpp` | Tool: shows which barrels a query loads (disk miss or cache hit) |
| `scripts/barrel_bench.cpp` | Tool: times 1 to 5 word queries and reports cache statistics |
| `build.bat`, `index.bat`, `lookup.bat`, `barrels.bat`, `blookup.bat`, `bench.bat` | Short commands that wrap the build, indexing and lookup steps |
| `sample/Posts_sample.xml` | Tiny test file (5 rows) in the real dump format |
| `sample/Posts_2000.xml` | First ~2,000 lines of the real dump, for a quick realistic test |

`indexio.hpp` and `textutil.hpp` come from a previous batch's project, used with permission.
The parser, both index builders and the tools were written for this project.

## Requirements

A C++17 compiler (we used g++ 16.2 from MSYS2 on Windows). No other libraries.

## Quick start on Windows

Run from the folder that contains `include/`, `src/` and `scripts/`:

```
.\build.bat
.\index.bat sample\Posts_2000.xml
.\lookup.bat stall
```

`index.bat` takes the path to any `Posts.xml` and an optional output folder
(default `data\segment`). `lookup.bat` takes a word and an optional number of results.

Expected: `build.bat` ends with BUILD OK; `index.bat` prints the number of documents and
distinct terms, then the inverted index summary; `lookup.bat` prints the word's id, its
document frequency and the top matching posts.

## The same steps without the batch files

```
g++ -std=c++17 -O2 -Iinclude src/ForwardIndex.cpp -o forwardindex
g++ -std=c++17 -O2 -Iinclude src/InvertedIndex.cpp -o invertedindex
g++ -std=c++17 -O2 -Iinclude scripts/inverted_lookup.cpp -o inverted_lookup

forwardindex sample/Posts_2000.xml data/segment
invertedindex data/segment
inverted_lookup data/segment stall
```

## Run on the full dataset

```
.\index.bat "path\to\Posts.xml"
```

Result on the full Aviation dump: **77,883 documents, 98,738 distinct terms**,
average weighted document length 125.

## Barrels (deliverable 3)

Run after `index.bat`:

```
.\barrels.bat report            compare the three barrel rules (writes nothing)
.\barrels.bat build balanced 64 write 64 barrels into data\segment\barrels
.\blookup.bat stall aircraft wing stall
.\bench.bat 8 200
```

**Why barrels.** The inverted index is large. If a query had to load all of it, RAM and
start-up time would grow with the dataset. Barrels split it into many smaller files, and a small
directory (kept in RAM) says which barrel holds each word, so a query reads only the barrels of
its own words.

**Which barrel does a word go to?** `barrelbuilder` supports three rules:

| Rule | How | Result |
|---|---|---|
| `range` | by word id (naive) | Word ids follow first appearance, so the most common words crowd the first barrels. Very unbalanced. |
| `hash` | FNV-1a hash of the word, modulo N | Even by word count, but one huge word still makes its barrel big. |
| `balanced` | largest list first, always into the currently smallest barrel | Barrels end up almost exactly the same size. **This is the rule we use.** |

Barrel sizes on the full Aviation dump (64 barrels): [fill in from `barrels.bat report`]

**Loading.** `BarrelStore` (`include/barrel_store.hpp`) reads a barrel from disk the first time
one of its words is needed (a *miss*) and keeps it in memory. The cache holds at most a fixed number
of barrels; when it is full the least recently used barrel is dropped (LRU), so memory use has a
hard upper limit. `blookup.bat` shows which words cause a disk load and which are cache hits.
`bench.bat` measures query time for 1 to 5 word queries with a cold and a warm cache.

**Files.** `barrels/barrel_000.bin ...` hold the posting lists; `barrels/barrel_dir.bin` holds, for
every word id, its barrel, byte offset and length (16 bytes per word).

## How it works

1. **Parsing.** `Posts.xml` has one post per line, so it is streamed line by line (constant
   memory). HTML tags are stripped, XML/HTML entities are decoded, tags and dates are parsed.
2. **Lexicon.** Each new word gets the next free integer id (in order of first appearance, so
   ids are identical on every run). Stored in `terms.bin`.
3. **Forward index.** For every document, a sorted list of (word id, weighted frequency).
   Words in the title and tags count 3x, words in the body 1x, so matches in important
   fields rank higher. Answers have no title or tags of their own, so they inherit their
   question's title, tags and view count as metadata (their own text is what gets indexed).
   Stored in `forward.bin`.
4. **Inverted index.** `InvertedIndex.cpp` flips the forward index with a two-pass counting
   sort: pass 1 counts the document frequency of every word, prefix sums give the start of
   each word's list, pass 2 drops each (document id, frequency) into its slot. Posting lists
   come out sorted by document id. `inverted.bin` holds all lists; `termdir.bin` gives, for
   every word id, the byte offset and length of its list, so a lookup is one seek.
5. **Metadata.** Score, views, answer count, comment count, creation date, owner, license and
   tags are stored in `postmeta.bin` for ranking and display; plain text for snippets is
   stored in `text.bin`.

## Output files (in `data/segment/`)

`terms.bin`, `forward.bin`, `stats.bin`, `docs.bin`, `postmeta.bin`, `text.bin`,
`inverted.bin`, `termdir.bin`, and `barrels/` (after `barrels.bat build`)
