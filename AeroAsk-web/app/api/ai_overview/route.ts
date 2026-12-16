// app/api/ai_overview/route.ts
//
// GET /api/ai_overview?q=<query>
// Searches the AeroAsk index, reads the top posts, and asks Gemini for an overview
// that answers the query from those posts only (with [n] citations).

import { NextRequest, NextResponse } from 'next/server';
import {
  AIRouteError,
  TTLCache,
  fetchSearchApi,
  generateWithGemini,
  recordAIRequest,
  type GeminiUsage,
} from '@/lib/server/gemini';

export const runtime = 'nodejs';
export const dynamic = 'force-dynamic';

const TOP_RESULTS = 6;           // posts given to the model
const MAX_CHARS_PER_POST = 2500; // keeps the prompt small and cheap

interface SearchHit {
  title: string;
  snippet: string;
  url: string;
  type: string;
  votes: number;
  cord_uid: string;
}

interface SearchApiResponse {
  found: number;
  results: SearchHit[];
}

interface DocumentApiResponse {
  title: string;
  body: string;
}

interface OverviewPayload {
  query: string;
  overview: string;
  model: string;
  usage: GeminiUsage;
  sources: { n: number; title: string; url: string }[];
}

const cache = new TTLCache<OverviewPayload>(200, 60 * 60 * 1000); // 200 queries, 1 hour

const SYSTEM_INSTRUCTION = `You are AeroAsk, an assistant for an aviation question-and-answer search engine built on Aviation Stack Exchange posts.
Answer the user's search query using ONLY the numbered source posts provided.
Rules:
- Start with a direct answer of 2-4 sentences.
- Then write a line containing only "---", followed by more detail as short Markdown bullet points or short paragraphs.
- Cite sources inline as [1], [2] etc., matching the source numbers.
- If the sources do not answer the query, say so briefly and summarise what they do cover.
- Do not invent facts, numbers, regulations or aircraft details that are not in the sources.
- Keep the whole answer under 250 words. Use Markdown, no top-level heading.`;

function clip(text: string, max: number): string {
  if (text.length <= max) return text;
  const cut = text.lastIndexOf(' ', max);
  return text.slice(0, cut > max * 0.6 ? cut : max) + ' ...';
}

export async function GET(request: NextRequest) {
  const query = (request.nextUrl.searchParams.get('q') ?? '').trim();
  if (!query || query.length > 500) {
    return NextResponse.json({ ok: false, error: 'missing or too long q parameter' }, { status: 400 });
  }

  const key = query.toLowerCase().replace(/\s+/g, ' ');
  const cached = cache.get(key);
  recordAIRequest('overview', cached !== undefined);
  if (cached) return NextResponse.json({ ...cached, cached: true });

  try {
    const search = await fetchSearchApi<SearchApiResponse>(
      `/api/search?q=${encodeURIComponent(query)}&size=${TOP_RESULTS}`
    );
    const hits = search.results ?? [];
    if (hits.length === 0) {
      return NextResponse.json(
        { ok: false, error: 'No matching posts were found, so there is nothing to summarise.' },
        { status: 404 }
      );
    }

    // Full text of each post (fall back to the snippet if a lookup fails).
    const bodies = await Promise.all(
      hits.map((h) =>
        fetchSearchApi<DocumentApiResponse>(`/api/document?cord_uid=${encodeURIComponent(h.cord_uid)}`)
          .then((d) => d.body)
          .catch(() => h.snippet)
      )
    );

    const sources = hits.map((h, i) => ({ n: i + 1, title: h.title || '(untitled)', url: h.url }));
    const context = hits
      .map(
        (h, i) =>
          `[${i + 1}] ${h.type === 'answer' ? 'Answer to' : 'Question'}: ${h.title || '(untitled)'} (votes: ${h.votes})\n` +
          clip(bodies[i] || h.snippet || '', MAX_CHARS_PER_POST)
      )
      .join('\n\n');

    const prompt = `Search query: "${query}"\n\nSource posts:\n\n${context}`;
    const ai = await generateWithGemini(SYSTEM_INSTRUCTION, prompt, { maxOutputTokens: 1024 });

    const payload: OverviewPayload = {
      query,
      overview: ai.text,
      model: ai.model,
      usage: ai.usage,
      sources,
    };
    cache.set(key, payload);
    return NextResponse.json({ ...payload, cached: false });
  } catch (err) {
    const status = err instanceof AIRouteError ? err.status : 500;
    const message = err instanceof Error ? err.message : 'AI overview failed';
    console.error('[ai_overview]', message);
    return NextResponse.json({ ok: false, error: message }, { status });
  }
}
