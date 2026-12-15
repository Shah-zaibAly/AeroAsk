# AeroAsk handover status

## Included and locally build-checked
- Existing Aviation Stack Exchange C++ indexing/search/barrel implementation.
- Existing Next.js frontend.
- Semantic word-vector loader from the AeroAsk source.
- Hybrid BM25 + embedding query expansion + Reciprocal Rank Fusion endpoint (`/api/semantic_search`).
- Semantic evaluation source and qrels template.
- Existing autocomplete, dynamic addition, feedback and statistics API routes.

## External inputs still required
1. Full Aviation Stack Exchange `Posts.xml` dataset / generated index (`data/segment`); not embedded in this source package.
2. A real compatible aviation word-vector text model at `AeroAsk-api/models/aviation.vec`; not embedded.
3. Human-judged qrels: edit `qrels_template.tsv` with actual internal AeroAsk docIds before treating benchmark scores as meaningful.
4. AI overview and per-result AI summary are present in the frontend UI/service contract, but this C++ API does not implement those routes. The seniors' NextSearch AI implementation is CORD-19-specific and cannot be copied as-is into AeroAsk without adapting its document schema and provider/configuration. Do not treat AI summaries as operational in this handover.

## Local build verification
The semantic-enabled C++ server source was compiled successfully in the packaging environment with g++ C++17 against the supplied AeroAsk headers and httplib. This verifies compilation only, not runtime behavior against your full local index/model or production deployment.

## Windows local setup
1. In `AeroAsk-api`, run `build.bat` (requires MSYS2/MinGW g++ and the Windows sockets library).
2. Generate your index using the existing `index.bat` and build barrels using `barrels.bat build balanced 64`.
3. Put a compatible model at `models\aviation.vec`.
4. Run `run_semantic.bat`.
5. Check `http://localhost:8080/api/health`.
6. Check `http://localhost:8080/api/semantic_search?q=stall%20warning`.

## Frontend
In `AeroAsk-web`, copy `.env.example` to `.env.local` and set:
`NEXT_PUBLIC_API_BASE=http://localhost:8080`
Then run `npm install` and `npm run dev`.

## Deployment gate
Do not deploy until the real index and model are present, the health/search endpoints pass, CORS is restricted to the deployed frontend origin, and frontend/backend URLs are configured. AI overview/summary endpoints must be implemented or removed/disabled in the frontend before claiming full feature parity.
