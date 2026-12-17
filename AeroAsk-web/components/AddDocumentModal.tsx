// components/AddDocumentModal.tsx
'use client';

import { useMemo, useState, type FormEvent } from 'react';
import { addDocument } from '@/lib/api';
import { Modal, Button, Alert } from './ui';
import { formatFileSize } from '@/lib/utils';
import type { AddDocumentModalProps, AddDocumentRequest, AddDocumentResponse } from '@/lib/types';

type Mode = 'file' | 'manual';

const MAX_FILE_BYTES = 20 * 1024 * 1024; // the C++ API accepts request bodies up to 20 MB

/**
 * Adds documents to the running search engine (POST /api/add_document).
 * Two ways:
 *   - upload a .json / .jsonl file (Stack Exchange style keys such as Title, Body, Tags, or title/body/tags)
 *     or a .txt file (line 1 = title, optional "Tags: a, b" line, then the text)
 *   - type a title, text and tags by hand
 * The documents are searchable as soon as the request returns.
 */
export default function AddDocumentModal({ show, onClose }: AddDocumentModalProps) {
  const [mode, setMode] = useState<Mode>('file');
  const [file, setFile] = useState<File | null>(null);
  const [title, setTitle] = useState('');
  const [body, setBody] = useState('');
  const [tags, setTags] = useState('');
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [success, setSuccess] = useState<string | null>(null);

  const fileLabel = useMemo(
    () => (file ? `${file.name} (${formatFileSize(file.size)})` : 'No file chosen'),
    [file]
  );

  const canSubmit = mode === 'file' ? !!file : title.trim() !== '' || body.trim() !== '';

  const successMessage = (r: AddDocumentResponse) =>
    `Added ${r.added ?? 0} document${r.added === 1 ? '' : 's'} in ${(r.indexing_ms ?? 0).toFixed(2)} ms. ` +
    `The index now has ${r.total_documents?.toLocaleString() ?? '?'} documents. Search for them now.`;

  const buildRequest = async (): Promise<AddDocumentRequest> => {
    if (mode === 'manual') {
      return { format: 'manual', title: title.trim(), body: body.trim(), tags: tags.trim() };
    }
    if (!file) throw new Error('Please choose a .json, .jsonl or .txt file.');
    const name = file.name.toLowerCase();
    if (file.size > MAX_FILE_BYTES) throw new Error('The file is larger than 20 MB.');
    const content = await file.text();
    if (name.endsWith('.json') || name.endsWith('.jsonl')) return { format: 'json', content };
    if (name.endsWith('.txt') || name.endsWith('.md')) return { format: 'text', content };
    throw new Error('Unsupported file type. Use .json, .jsonl or .txt.');
  };

  const handleSubmit = async (e: FormEvent) => {
    e.preventDefault();
    setError(null);
    setSuccess(null);
    setLoading(true);
    try {
      const response = await addDocument(await buildRequest());
      setSuccess(successMessage(response));
      setFile(null);
      setTitle('');
      setBody('');
      setTags('');
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setLoading(false);
    }
  };

  const handleClose = () => {
    if (loading) return;
    setError(null);
    setSuccess(null);
    onClose();
  };

  const inputClass =
    'w-full px-4 py-2.5 text-sm bg-white/5 border border-white/20 rounded-lg text-gray-200 placeholder-gray-500 ' +
    'focus:outline-none focus:ring-2 focus:ring-green-500/50 focus:border-green-500 transition-all duration-300';

  return (
    <Modal show={show} onClose={handleClose} title="Add Documents" preventClose={loading}>
      <form onSubmit={handleSubmit}>
        <div className="flex gap-2 mb-4">
          <TabButton active={mode === 'file'} onClick={() => setMode('file')} disabled={loading}>
            Upload file
          </TabButton>
          <TabButton active={mode === 'manual'} onClick={() => setMode('manual')} disabled={loading}>
            Type a document
          </TabButton>
        </div>

        {mode === 'file' ? (
          <>
            <p className="mb-3 text-sm text-gray-300">
              A <b className="text-green-300">.json</b> or <b className="text-green-300">.jsonl</b> file (one object, an
              array, or one object per line, with keys like <code>Title</code>, <code>Body</code>, <code>Tags</code>,{' '}
              <code>Score</code>) or a <b className="text-green-300">.txt</b> file (first line is the title, an optional{' '}
              <code>Tags: a, b</code> line, then the text). Up to 1000 documents per file.
            </p>
            <input
              type="file"
              className={`${inputClass} file:mr-3 file:py-1 file:px-3 file:rounded-md file:border-0 file:text-sm file:bg-green-500/20 file:text-green-300 hover:file:bg-green-500/30`}
              accept=".json,.jsonl,.txt,.md,application/json,text/plain"
              onChange={(e) => setFile(e.target.files?.[0] ?? null)}
              disabled={loading}
            />
            <p className="mt-2 text-xs text-gray-400">{fileLabel}</p>
          </>
        ) : (
          <div className="flex flex-col gap-3">
            <input
              className={inputClass}
              placeholder="Title"
              value={title}
              onChange={(e) => setTitle(e.target.value)}
              disabled={loading}
              maxLength={1000}
            />
            <textarea
              className={`${inputClass} min-h-[140px]`}
              placeholder="Text of the question or answer"
              value={body}
              onChange={(e) => setBody(e.target.value)}
              disabled={loading}
            />
            <input
              className={inputClass}
              placeholder="Tags, separated by commas or spaces"
              value={tags}
              onChange={(e) => setTags(e.target.value)}
              disabled={loading}
            />
          </div>
        )}

        {error && (
          <Alert variant="error" className="mt-4">
            {error}
          </Alert>
        )}
        {success && (
          <Alert variant="success" className="mt-4">
            {success}
          </Alert>
        )}

        <div className="flex justify-end gap-3 mt-5">
          <Button variant="secondary" onClick={handleClose} disabled={loading}>
            Close
          </Button>
          <Button variant="primary" type="submit" loading={loading} disabled={!canSubmit}>
            {loading ? 'Indexing...' : 'Add & Index'}
          </Button>
        </div>
      </form>
    </Modal>
  );
}

function TabButton({
  active,
  onClick,
  disabled,
  children,
}: {
  active: boolean;
  onClick: () => void;
  disabled?: boolean;
  children: React.ReactNode;
}) {
  return (
    <button
      type="button"
      onClick={onClick}
      disabled={disabled}
      className={`px-3 py-1.5 text-sm rounded-md border transition-colors ${
        active
          ? 'bg-green-500/20 border-green-500 text-green-300'
          : 'bg-white/5 border-white/20 text-gray-300 hover:bg-white/10'
      }`}
    >
      {children}
    </button>
  );
}
