// app/(home)/components/PreSearchView.tsx
'use client';

import { useEffect, useState } from 'react';
import { PlaneTakeoff, PlaneLanding, Compass, CloudSun, Scale, Cog } from 'lucide-react';
import { SearchBar } from '@/components';
import AeroLogo from '@/components/AeroLogo';
import { Footer } from '@/components';

interface PreSearchViewProps {
  query: string;
  k: number;
  loading: boolean;
  recentSearches: string[];
  onChangeQuery: (q: string) => void;
  onChangeK: (k: number) => void;
  onSubmit: (q?: string) => void;
  onDeleteSuggestion?: (query: string) => void;
}

const TAGLINES = [
  'Ask the skies - search Aviation Stack Exchange',
  'Answers from pilots, engineers and aviation enthusiasts',
  'From crosswind landings to jet engines, find it fast',
];

/** One-click starter topics shown under the search bar */
const TOPICS = [
  { label: 'Aircraft systems', query: 'aircraft systems', Icon: Cog },
  { label: 'Regulations', query: 'FAA regulations', Icon: Scale },
  { label: 'Navigation', query: 'instrument navigation', Icon: Compass },
  { label: 'Weather', query: 'weather and turbulence', Icon: CloudSun },
  { label: 'Takeoff', query: 'takeoff performance', Icon: PlaneTakeoff },
  { label: 'Landing', query: 'landing technique', Icon: PlaneLanding },
] as const;

/**
 * Centered hero view shown before first search
 */
export function PreSearchView({
  query,
  k,
  loading,
  recentSearches,
  onChangeQuery,
  onChangeK,
  onSubmit,
  onDeleteSuggestion,
}: PreSearchViewProps) {
  const [taglineIndex, setTaglineIndex] = useState(0);
  const [isTransitioning, setIsTransitioning] = useState(false);

  // Rotate taglines
  useEffect(() => {
    const interval = setInterval(() => {
      setIsTransitioning(true);
      setTimeout(() => {
        setTaglineIndex((prev) => (prev + 1) % TAGLINES.length);
        setIsTransitioning(false);
      }, 500);
    }, 4000);

    return () => clearInterval(interval);
  }, []);

  return (
    <div className="flex items-center justify-center min-h-screen">
      <div className="max-w-250 mx-auto px-4 sm:px-6 w-full mb-16 sm:mb-0">
        <div className="text-center mb-6 sm:mb-8">
          <div className="flex justify-center mb-4 relative top-3 animate-fade-in-down opacity-0" style={{ animationDelay: '50ms' }}>
            <AeroLogo size={88} className="drop-shadow-[0_0_24px_rgba(56,189,248,0.45)]" />
          </div>
          <h1 className="text-5xl sm:text-6xl md:text-7xl font-bold mb-3 sm:mb-4 gradient-text tracking-tight animate-fade-in-down opacity-0" style={{ animationDelay: '100ms' }}>
            AeroAsk
          </h1>
          <div
            className="tagline-container text-sky-100/80 text-sm sm:text-lg animate-fade-in-down opacity-0"
            style={{ animationDelay: '300ms' }}
          >
            <div
              className={`tagline-text ${isTransitioning ? 'exit' : 'active'}`}
            >
              {TAGLINES[taglineIndex]}
            </div>
          </div>
        </div>

        <div className="animate-slide-up-fade opacity-0 relative z-50" style={{ animationDelay: '500ms' }}>
          <SearchBar
            query={query}
            k={k}
            loading={loading}
            recentSearches={recentSearches}
            onChangeQuery={onChangeQuery}
            onChangeK={onChangeK}
            onSubmit={onSubmit}
            onDeleteSuggestion={onDeleteSuggestion}
          />
        </div>

        {/* Quick topics */}
        <div
          className="mt-6 flex flex-wrap justify-center gap-2 animate-fade-in-up opacity-0"
          style={{ animationDelay: '800ms' }}
        >
          {TOPICS.map(({ label, query: topic, Icon }) => (
            <button
              key={label}
              type="button"
              className="topic-chip"
              onClick={() => {
                onChangeQuery(topic);
                onSubmit(topic);
              }}
            >
              <Icon size={14} className="text-sky-300" />
              {label}
            </button>
          ))}
        </div>

        {/* Footer - shown in pre-search */}
        <div className="fixed bottom-0 left-0 right-0 max-w-270 mx-auto px-3 z-0">
          <Footer showScrollToTop={false} />
        </div>
      </div>
    </div>
  );
}
