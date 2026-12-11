// components/Logo.tsx
import AeroLogo from './AeroLogo';
import { cn } from '@/lib/utils';

interface LogoMarkProps {
  /** Pixel size of the emblem */
  size?: number;
  className?: string;
}

/** AeroAsk emblem used in the navbar, hero and About page. */
export function LogoMark({ size = 36, className }: LogoMarkProps) {
  return (
    <AeroLogo
      size={size}
      className={cn(
        // soft glow only on the big hero version
        size >= 64 && 'drop-shadow-[0_0_24px_rgba(56,189,248,0.45)]',
        className
      )}
    />
  );
}