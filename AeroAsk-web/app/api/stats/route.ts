// app/api/stats/route.ts
//
// GET /api/stats  (used by the analytics dashboard at /stats)
// Search and feedback numbers come from the C++ API's /api/stats. The AI numbers are counted
// here, because the AI overview and AI summary routes run in this Next.js app, not in the C++ API.

import { NextResponse } from 'next/server';
import { fetchSearchApi, getAIStats } from '@/lib/server/gemini';

export const runtime = 'nodejs';
export const dynamic = 'force-dynamic';

const EMPTY_BACKEND_STATS = {
  total_searches: 0,
  search_cache_hits: 0,
  search_cache_hit_rate: 0,
  total_feedback_count: 0,
  last_10_feedback: [],
};

export async function GET() {
  let backend: Record<string, unknown> = EMPTY_BACKEND_STATS;
  let backend_error: string | undefined;
  try {
    backend = await fetchSearchApi<Record<string, unknown>>('/api/stats');
  } catch (err) {
    // still show the AI numbers when the search API is down
    backend_error = err instanceof Error ? err.message : 'search API unavailable';
  }
  return NextResponse.json({ ...backend, ...getAIStats(), ...(backend_error ? { backend_error } : {}) });
}
