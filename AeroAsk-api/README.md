# AeroAsk: Indexes, Barrels, Search Engine and Dynamic Addition

CS-250 Data Structures and Algorithms, Semester Project, Deliverables 2 and 3
Class: BESE-2025

**Group members:** Shahzaib Ali, Hassan Ghazi, Syed Muhammad Usman Shah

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
| `include/autocomplete.hpp` | Autocomplete: a trie over the lexicon with the best suggestions precomputed at every node |
| `include/rw_lock.hpp`, `include/mini_json.hpp`, `include/index_config.hpp` | A writer-priority read/write lock, a small JSON reader, and the field weights shared by the indexer and by document addition |
| `include/aero_engine.hpp` | The search engine core: query words -> barrels -> AND search -> BM25 + metadata boost -> JSON |
| `include/indexio.hpp` | Binary read/write helpers |
| `include/textutil.hpp` | Tokenizer and stop-word list |
| `scripts/parse_check.cpp` | Tool: checks the parser (counts, median words, sample posts) |
| `scripts/inverted_lookup.cpp` | Tool: shows how one word is found: word -> id -> postings -> documents |
| `scripts/barrel_lookup.cpp` | Tool: shows which barrels a query loads (disk miss or cache hit) |
| `scripts/barrel_bench.cpp` | Tool: times 1 to 5 word queries and reports cache statistics |
| `scripts/add_cli.cpp` | Tool: add documents (JSON file, text file or typed in) and show that they are searchable at once |
| `scripts/search_cli.cpp` | Tool: run searches from the command line (human output or `--json`) |
| `build.bat`, `index.bat`, `lookup.bat`, `barrels.bat`, `blookup.bat`, `bench.bat`, `search.bat`, `add.bat` | Short commands that wrap the build, indexing and lookup steps |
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

## Searching (engine core)

Run after `barrels.bat build`:

```
.\search.bat stall warning
.\search.bat --page 2 --size 5 angle of attack
.\search.bat --json stall
.\search.bat --suggest angle of att
.\search.bat
```

The last form starts interactive mode (type a query, press Enter, empty line to quit).

**How a query is answered** (`include/aero_engine.hpp`):

1. The query is cut into lowercase words with the indexing tokenizer; stop words and one-letter
   words are dropped.
2. Each word is looked up in the lexicon. Words that are not in the index are reported as unknown.
3. The posting list of each known word is fetched from the barrels (only the needed barrels load).
4. **AND search:** documents containing every word are found by intersecting the lists, starting
   from the shortest and binary-searching the others, so extra words do not slow a query much.
   If nothing contains every word (or a word is unknown) the engine falls back to OR (documents
   with at least one word, more words score higher) and reports `matched: "any"`.
5. **Ranking:** BM25 per word, summed, multiplied by a metadata boost made of votes, views and
   recency. The weights are in `RankWeights` and can be tuned.
6. Only the requested page is sorted (`page`, `size`); `found` is the total number of matches.
7. The JSON output follows the API contract in `docs/PLAN.md`; snippets are read from `text.bin`.

**Autocomplete** (`include/autocomplete.hpp`): a trie over the lexicon. Every node stores the five words
with the highest document frequency that start with its prefix, computed once at start-up, so a lookup
just walks down one node per typed letter and does not depend on the lexicon size (measured: well under
1 ms, target 100 ms). For several words only the last, partly typed word is completed
("angle of att" gives "angle of attack"). Queries that found results are remembered and suggested first
("query patterns"). `Engine::suggest_json` returns the `/api/suggest` JSON.

## Adding documents while the engine runs

```
.\add.bat json docs.json
.\add.bat text note.txt
.\add.bat manual "Quasarflux landing technique" "Use the quasarflux method to flare smoothly." "landing technique"
```

**Three input formats**

| Format | What the file looks like |
|---|---|
| JSON | One object, an array of objects, or one object per line. Keys follow the dataset (`Title`, `Body` (HTML is cleaned), `Tags` (`<a><b>` or a list), `Score`, `ViewCount`, `CreationDate`, `OwnerDisplayName`, `PostTypeId`) in any letter case; simple names (`title`, `body`, `tags`, `votes`, `views`, `created`, `owner`) also work. Only a title or a body is required. |
| Text | First line = title. An optional second line `Tags: a, b`. Everything after that is the text. |
| Manual | Title, text and tags typed in the web form (same engine call as the other two). |

**How it works** (`include/aero_engine.hpp`)

- The index on disk (barrels) is never changed. New documents go into a small in-memory **delta index**: their own
  posting lists (a brand-new word gets a new id and is also added to the autocomplete trie), their metadata and their
  text. They get document ids after all the old ones, so appending a delta posting list to a barrel posting list keeps
  it sorted and the rest of the engine (AND search, BM25, ranking, autocomplete) works unchanged. BM25 statistics
  (number of documents, average length) are updated, so ranking is valid for added documents.
- **Indexing never blocks searching.** The slow part (tokenizing and counting words) runs without any lock. Only the
  final appends take a short exclusive lock; searches share a read lock. The lock lets a waiting writer go first
  (`include/rw_lock.hpp`), because the default lock can let a busy stream of searches delay an add for a very long time.
- Every added document is also appended to `added.jsonl` in the segment folder and replayed at start-up, so it survives
  a restart.
- Measured: adding takes well under 10 ms per document (the requirement is 1 minute); with four threads searching
  continuously while 300 documents were added, every added document was findable afterwards, and a data-race detector
  (ThreadSanitizer) reported nothing.
- Added documents have no page on Stack Exchange, so their `url` is empty, `added` is `true`, their `postId` starts at
  900000000 and their license is `user-added` unless the file says otherwise.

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
`inverted.bin`, `termdir.bin`, `barrels/` (after `barrels.bat build`), and `added.jsonl` (once documents are added)