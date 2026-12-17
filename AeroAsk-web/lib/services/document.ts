// lib/services/document.ts

/**
 * Document management service functions
 */

import { API_CONFIG } from '../constants';
import { ApiError } from '../types';
import type { AddDocumentRequest, AddDocumentResponse } from '../types';
import { buildUrl, isNetworkError } from './utils';

/**
 * Add documents to the running search engine (POST /api/add_document).
 * They are searchable as soon as this returns.
 *
 * @param request - a JSON file's text, a text file's text, or a typed title/body/tags
 * @param signal - Optional AbortSignal for cancellation
 * @throws ApiError on failure
 */
export async function addDocument(
  request: AddDocumentRequest,
  signal?: AbortSignal
): Promise<AddDocumentResponse> {
  const url = buildUrl(API_CONFIG.ENDPOINTS.ADD_DOCUMENT);

  let res: Response;
  try {
    res = await fetch(url, {
      method: 'POST',
      headers: { Accept: 'application/json', 'Content-Type': 'application/json' },
      body: JSON.stringify(request),
      signal,
    });
  } catch (err) {
    if (isNetworkError(err)) {
      throw new ApiError(
        `Cannot reach the search API at ${API_CONFIG.BASE_URL}. Is the backend running?`,
        undefined,
        API_CONFIG.ENDPOINTS.ADD_DOCUMENT
      );
    }
    throw err;
  }

  const data = (await res.json().catch(() => null)) as AddDocumentResponse | null;
  if (!res.ok || !data || !data.ok) {
    throw new ApiError(
      data?.error || `Add document failed (${res.status})`,
      res.status,
      API_CONFIG.ENDPOINTS.ADD_DOCUMENT
    );
  }
  return data;
}
