// components/Logo.tsx
import { Plane } from 'lucide-react';
import { cn } from '@/lib/utils';

interface LogoMarkProps {
  /** Pixel size of the square badge */
  size?: number;
  className?: string;
}

/** Plane-in-a-badge mark used in the navbar, hero and About page. */
export function LogoMark({ size = 36, className }: LogoMarkProps) {
  return (
    <span
      className={cn(
        'relative inline-flex items-center justify-center rounded-xl',
        'bg-linear-to-br from-sky-400 to-blue-700 shadow-lg shadow-sky-500/30',
        className
      )}
      style={{ width: size, height: size }}
      aria-hidden="true"
    >
      <Plane
        size={Math.round(size * 0.58)}
        className="text-white -rotate-12"
        strokeWidth={2.2}
        fill="currentColor"
      />
      {/* runway-light beacon */}
      <span className="absolute -top-0.5 -right-0.5 h-2 w-2 rounded-full bg-runway shadow-[0_0_8px_2px_rgba(251,191,36,0.7)]" />
    </span>
  );
}
