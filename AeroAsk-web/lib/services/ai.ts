// lib/services/ai.ts

/**
 * AI-related service functions
 */

import { API_CONFIG } from '../constants';
import { ApiError } from '../types';
import type { AIOverviewResponse, ResultSummaryResponse } from '../types';
import { isNetworkError } from './utils';

/**
 * AI routes live in this Next.js app (app/api/ai_overview, app/api/ai_summary), which keeps the
 * Gemini API key on the server. So they are called on the page's own origin, not on the C++ API.
 */
function buildAIUrl(endpoint: string, params: Record<string, string>): string {
  const origin = typeof window !== 'undefined' ? window.location.origin : 'http://localhost:3000';
  const url = new URL(endpoint, origin);
  Object.entries(params).forEach(([key, value]) => url.searchParams.set(key, value));
  return url.toString();
}

/** Pulls the "error" field out of a JSON error body, falling back to the raw text. */
function errorText(text: string): string {
  try {
    const data = JSON.parse(text);
    if (data && typeof data.error === 'string') return data.error;
  } catch {
    // not JSON
  }
  return text;
}

/**
 * Get an AI-generated overview for a search query
 *
 * @param query - Search query string
 * @param signal - Optional AbortSignal for cancellation
 * @returns AI overview response with generated summary
 * @throws ApiError on failure
 */
export async function getAIOverview(
  query: string,
  signal?: AbortSignal
): Promise<AIOverviewResponse> {
  const url = buildAIUrl(API_CONFIG.ENDPOINTS.AI_OVERVIEW, {
    q: query,
  });

  const headers: HeadersInit = { Accept: 'application/json' };

  try {
    const res = await fetch(url, {
      method: 'GET',
      headers,
      signal,
    });

    if (!res.ok) {
      const text = await res.text().catch(() => '');
      throw new ApiError(
        errorText(text) || `AI overview failed (${res.status})`,
        res.status,
        API_CONFIG.ENDPOINTS.AI_OVERVIEW
      );
    }

    return (await res.json()) as AIOverviewResponse;
  } catch (err) {
    if (err instanceof Error && err.name === 'AbortError') {
      throw err;
    }
    if (isNetworkError(err)) {
      throw new ApiError(
        'Failed to connect to the backend for AI overview.',
        undefined,
        API_CONFIG.ENDPOINTS.AI_OVERVIEW
      );
    }
    throw err;
  }
}

/**
 * Get an AI-generated summary for a specific search result
 *
 * @param cordUid - AeroAsk post id: "q" or "a" followed by the Stack Exchange post id (e.g. "q49596")
 * @param signal - Optional AbortSignal for cancellation
 * @returns Result summary response with generated summary
 * @throws ApiError on failure
 */
export async function getResultSummary(
  cordUid: string,
  signal?: AbortSignal
): Promise<ResultSummaryResponse> {
  const url = buildAIUrl(API_CONFIG.ENDPOINTS.AI_SUMMARY, {
    cord_uid: cordUid,
  });

  const headers: HeadersInit = { Accept: 'application/json' };

  try {
    const res = await fetch(url, {
      method: 'GET',
      headers,
      signal,
    });

    if (!res.ok) {
      const text = await res.text().catch(() => '');
      
      // Try to parse the error as JSON to check for specific error messages
      let errorMessage = errorText(text) || `AI summary failed (${res.status})`;
      
      try {
        const errorData = JSON.parse(text);
        if (errorData.error && errorData.error.includes('No abstract available')) {
          errorMessage = 'NO_ABSTRACT_AVAILABLE';
        }
      } catch (parseError) {
        // If parsing fails, use the original error message
      }
      
      throw new ApiError(
        errorMessage,
        res.status,
        API_CONFIG.ENDPOINTS.AI_SUMMARY
      );
    }

    return (await res.json()) as ResultSummaryResponse;
  } catch (err) {
    if (err instanceof Error && err.name === 'AbortError') {
      throw err;
    }
    if (isNetworkError(err)) {
      throw new ApiError(
        'Failed to connect to the backend for AI summary.',
        undefined,
        API_CONFIG.ENDPOINTS.AI_SUMMARY
      );
    }
    throw err;
  }
}
