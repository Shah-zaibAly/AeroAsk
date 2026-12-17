// lib/types/document.ts

/**
 * Document management type definitions
 */

/** What the add document form sends to POST /api/add_document on the C++ API. */
export type AddDocumentRequest =
  | { format: 'json'; content: string }
  | { format: 'text'; content: string }
  | { format: 'manual'; title: string; body: string; tags: string };

/**
 * Response from the add_document API endpoint (C++ Engine::add_result_json)
 */
export interface AddDocumentResponse {
  /** true when the documents were indexed */
  ok: boolean;
  /** reason when ok is false */
  error?: string;
  /** how many documents were added */
  added?: number;
  /** internal document ids given to the new documents */
  docIds?: number[];
  /** time the engine needed to index them */
  indexing_ms?: number;
  /** documents in the index after adding */
  total_documents?: number;
}
