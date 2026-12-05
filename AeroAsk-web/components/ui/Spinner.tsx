// components/ui/Spinner.tsx
'use client';

import { cn } from '@/lib/utils';

interface SpinnerProps {
  /** Size of the spinner */
  size?: 'sm' | 'md' | 'lg';
  /** Color variant of the spinner */
  color?: 'green' | 'white';
  /** Additional CSS classes */
  className?: string;
}

const sizeClasses = {
  sm: 'w-5 h-5',
  md: 'w-7 h-7',
  lg: 'w-10 h-10',
} as const;

// `green` is kept as the prop value for backwards compatibility;
// it now renders in the AeroAsk sky-blue accent.
const colorClasses = {
  green: 'text-sky-400',
  white: 'text-white',
} as const;

/**
 * A propeller loading spinner (replaces the original ring spinner).
 */
export function Spinner({ size = 'md', color = 'green', className }: SpinnerProps) {
  return (
    <svg
      viewBox="0 0 32 32"
      className={cn(sizeClasses[size], colorClasses[color], className)}
      role="status"
      aria-label="Loading"
    >
      <g className="prop-spin" fill="currentColor">
        <ellipse cx="16" cy="7" rx="3.2" ry="6.5" />
        <ellipse cx="16" cy="25" rx="3.2" ry="6.5" opacity="0.55" />
        <ellipse cx="7" cy="16" rx="6.5" ry="3.2" opacity="0.75" />
        <ellipse cx="25" cy="16" rx="6.5" ry="3.2" opacity="0.35" />
      </g>
      <circle cx="16" cy="16" r="3" fill="#fbbf24" />
    </svg>
  );
}
