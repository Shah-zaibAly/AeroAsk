// lib/server/gemini.ts
//
// Server-only helpers for the AI routes (app/api/ai_overview, app/api/ai_summary).
// The Gemini API key is read from the server environment (AeroAsk-web/.env.local) and is
// never sent to the browser. Do NOT import this file from client components.

const GEMINI_ENDPOINT = 'https://generativelanguage.googleapis.com/v1beta/models';

/** Model used when GEMINI_MODEL is not set. */
// (gemini-2.5-flash is no longer offered to new API keys; Google points to this model instead.)
export const DEFAULT_GEMINI_MODEL = 'gemini-3.5-flash-lite';

/** Where the C++ search API runs (server-side view). */
export const SEARCH_API_BASE =
  process.env.AEROASK_API_BASE || process.env.NEXT_PUBLIC_API_BASE || 'http://localhost:8080';

export interface GeminiUsage {
  prompt_tokens: number;
  completion_tokens: number;
  total_tokens: number;
}

export interface GeminiResult {
  text: string;
  model: string;
  usage: GeminiUsage;
}

/** An error with an HTTP status the route should answer with. */
export class AIRouteError extends Error {
  constructor(message: string, public status: number) {
    super(message);
    this.name = 'AIRouteError';
  }
}

interface GeminiResponse {
  candidates?: {
    content?: { parts?: { text?: string }[] };
    finishReason?: string;
  }[];
  promptFeedback?: { blockReason?: string };
  usageMetadata?: {
    promptTokenCount?: number;
    candidatesTokenCount?: number;
    totalTokenCount?: number;
  };
  error?: { message?: string; status?: string };
}

/**
 * Sends one prompt to Gemini and returns the generated text.
 * Throws AIRouteError with a status the route can pass on to the browser.
 */
export async function generateWithGemini(
  systemInstruction: string,
  prompt: string,
  options: { maxOutputTokens?: number; temperature?: number; signal?: AbortSignal } = {}
): Promise<GeminiResult> {
  const apiKey = process.env.GEMINI_API_KEY;
  if (!apiKey) {
    throw new AIRouteError(
      'GEMINI_API_KEY is not set. Add it to AeroAsk-web/.env.local and restart "npm run dev".',
      500
    );
  }
  const model = process.env.GEMINI_MODEL || DEFAULT_GEMINI_MODEL;

  let res: Response;
  try {
    res = await fetch(`${GEMINI_ENDPOINT}/${encodeURIComponent(model)}:generateContent`, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        'x-goog-api-key': apiKey,
      },
      body: JSON.stringify({
        systemInstruction: { parts: [{ text: systemInstruction }] },
        contents: [{ role: 'user', parts: [{ text: prompt }] }],
        generationConfig: {
          temperature: options.temperature ?? 0.3,
          maxOutputTokens: options.maxOutputTokens ?? 1024,
        },
      }),
      signal: options.signal ?? AbortSignal.timeout(60_000),
      cache: 'no-store',
    });
  } catch (err) {
    throw new AIRouteError(
      `Could not reach the Gemini API: ${err instanceof Error ? err.message : String(err)}`,
      502
    );
  }

  const data = (await res.json().catch(() => ({}))) as GeminiResponse;

  if (!res.ok) {
    const detail = data.error?.message || `HTTP ${res.status}`;
    if (res.status === 400 && /api key/i.test(detail)) {
      throw new AIRouteError('The Gemini API key is invalid. Check GEMINI_API_KEY in .env.local.', 401);
    }
    if (res.status === 429) {
      throw new AIRouteError('Gemini rate limit or quota reached. Please wait a moment and try again.', 429);
    }
    if (res.status === 404) {
      throw new AIRouteError(
        `Gemini model "${model}" is not available: ${detail} (set GEMINI_MODEL in .env.local to change it)`,
        502
      );
    }
    throw new AIRouteError(`Gemini API error: ${detail}`, 502);
  }

  if (data.promptFeedback?.blockReason) {
    throw new AIRouteError(`Gemini blocked this request (${data.promptFeedback.blockReason}).`, 422);
  }

  const text = (data.candidates?.[0]?.content?.parts ?? [])
    .map((p) => p.text ?? '')
    .join('')
    .trim();
  if (!text) {
    const reason = data.candidates?.[0]?.finishReason ?? 'no text returned';
    throw new AIRouteError(`Gemini returned an empty answer (${reason}).`, 502);
  }

  const u = data.usageMetadata ?? {};
  return {
    text,
    model,
    usage: {
      prompt_tokens: u.promptTokenCount ?? 0,
      completion_tokens: u.candidatesTokenCount ?? 0,
      total_tokens: u.totalTokenCount ?? 0,
    },
  };
}

/**
 * Small in-memory cache with a time limit, so repeating a query does not spend API quota.
 * It lives as long as the Next.js server process.
 */
export class TTLCache<T> {
  private map = new Map<string, { value: T; expires: number }>();
  constructor(private maxEntries: number, private ttlMs: number) {}

  get(key: string): T | undefined {
    const hit = this.map.get(key);
    if (!hit) return undefined;
    if (hit.expires < Date.now()) {
      this.map.delete(key);
      return undefined;
    }
    // refresh position (most recently used goes last)
    this.map.delete(key);
    this.map.set(key, hit);
    return hit.value;
  }

  set(key: string, value: T): void {
    this.map.delete(key);
    this.map.set(key, { value, expires: Date.now() + this.ttlMs });
    while (this.map.size > this.maxEntries) {
      const oldest = this.map.keys().next().value;
      if (oldest === undefined) break;
      this.map.delete(oldest);
    }
  }
}

/** Fetches JSON from the C++ search API, turning failures into AIRouteError. */
export async function fetchSearchApi<T>(path: string): Promise<T> {
  let res: Response;
  try {
    res = await fetch(`${SEARCH_API_BASE}${path}`, {
      cache: 'no-store',
      signal: AbortSignal.timeout(15_000),
    });
  } catch {
    throw new AIRouteError(
      `Cannot reach the AeroAsk search API at ${SEARCH_API_BASE}. Is the backend (serve.bat) running?`,
      503
    );
  }
  const data = (await res.json().catch(() => null)) as (T & { error?: string }) | null;
  if (!res.ok || data === null) {
    const msg = data?.error ?? `HTTP ${res.status}`;
    throw new AIRouteError(`Search API error: ${msg}`, res.status === 404 ? 404 : 502);
  }
  return data;
}
