// app/api/ai_summary/route.ts
//
// GET /api/ai_summary?cord_uid=q49596
// Reads one post from the AeroAsk index and asks Gemini for a Markdown summary of it.
// cord_uid is "q" (question) or "a" (answer) followed by the Stack Exchange post id.

import { NextRequest, NextResponse } from 'next/server';
import {
  AIRouteError,
  TTLCache,
  fetchSearchApi,
  generateWithGemini,
  recordAIRequest,
} from '@/lib/server/gemini';

export const runtime = 'nodejs';
export const dynamic = 'force-dynamic';

const MIN_BODY_CHARS = 40;   // shorter posts have nothing worth summarising

interface DocumentApiResponse {
  cord_uid: string;
  type: 'question' | 'answer';
  title: string;
  body: string;
  truncated: boolean;
  votes: number;
  tags: string[];
}

interface SummaryPayload {
  cord_uid: string;
  summary: string;
  model: string;
}

const cache = new TTLCache<SummaryPayload>(500, 24 * 60 * 60 * 1000); // 500 posts, 24 hours

const SYSTEM_INSTRUCTION = `You summarise posts from Aviation Stack Exchange for the AeroAsk search engine.
Write a clear Markdown summary of the post you are given:
- Begin with a one or two sentence **TL;DR**.
- Then "### Key points" with 3-6 bullet points.
- For a question: say what is being asked and why. For an answer: give the main explanation and any figures, regulations or aircraft it mentions.
- Explain jargon briefly where it helps a non-pilot.
- Use only information from the post. Do not add outside facts.
- Keep it under 200 words.`;

export async function GET(request: NextRequest) {
  const id = (request.nextUrl.searchParams.get('cord_uid') ?? '').trim();
  if (!/^[qa]\d{1,10}$/.test(id)) {
    return NextResponse.json({ ok: false, error: 'missing or invalid cord_uid parameter' }, { status: 400 });
  }

  const cached = cache.get(id);
  recordAIRequest('summary', cached !== undefined);
  if (cached) return NextResponse.json({ ...cached, cached: true });

  try {
    const doc = await fetchSearchApi<DocumentApiResponse>(`/api/document?cord_uid=${encodeURIComponent(id)}`);
    const body = (doc.body ?? '').trim();
    if (body.length < MIN_BODY_CHARS) {
      // the web UI shows a friendly message for this exact error text
      return NextResponse.json({ ok: false, error: 'No abstract available for this post' }, { status: 422 });
    }

    const prompt =
      `Post type: ${doc.type}\n` +
      `Title: ${doc.title || '(untitled)'}\n` +
      (doc.tags?.length ? `Tags: ${doc.tags.join(', ')}\n` : '') +
      `Votes: ${doc.votes}\n` +
      (doc.truncated ? 'Note: the post is long and has been cut.\n' : '') +
      `\nPost text:\n${body}`;

    const ai = await generateWithGemini(SYSTEM_INSTRUCTION, prompt, { maxOutputTokens: 800 });
    const payload: SummaryPayload = { cord_uid: id, summary: ai.text, model: ai.model };
    cache.set(id, payload);
    return NextResponse.json({ ...payload, cached: false });
  } catch (err) {
    const status = err instanceof AIRouteError ? err.status : 500;
    const message = err instanceof Error ? err.message : 'AI summary failed';
    console.error('[ai_summary]', message);
    return NextResponse.json({ ok: false, error: message }, { status });
  }
}
