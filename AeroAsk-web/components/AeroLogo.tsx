import { useId } from 'react';

/**
 * AeroAsk emblem – compass ring with a plane. Scales to any size
 * (≈36px in the navbar, ≈96–128px in the hero).
 *
 *   <AeroLogo size={36} />
 *   <AeroLogo size={112} className="drop-shadow-[0_0_24px_rgba(56,189,248,0.45)]" />
 */
export default function AeroLogo({
  size = 40,
  className,
}: {
  size?: number;
  className?: string;
}) {
  const uid = useId().replace(/:/g, '');
  const id = (n: string) => `${n}-${uid}`;

  return (
    <svg
      xmlns="http://www.w3.org/2000/svg"
      viewBox="0 0 128 128"
      width={size}
      height={size}
      role="img"
      aria-label="AeroAsk"
      className={className}
    >
      <defs>
        <linearGradient id={id('ring')} x1="14" y1="10" x2="114" y2="118" gradientUnits="userSpaceOnUse">
          <stop offset="0" stopColor="#bae6fd" />
          <stop offset="0.5" stopColor="#38bdf8" />
          <stop offset="1" stopColor="#0891b2" />
        </linearGradient>
        <linearGradient id={id('plane')} x1="0" y1="0" x2="1" y2="1">
          <stop offset="0" stopColor="#ffffff" />
          <stop offset="1" stopColor="#bae6fd" />
        </linearGradient>
        <linearGradient id={id('trail')} x1="32" y1="96" x2="54" y2="74" gradientUnits="userSpaceOnUse">
          <stop offset="0" stopColor="#7dd3fc" stopOpacity="0" />
          <stop offset="1" stopColor="#e0f2fe" stopOpacity="0.9" />
        </linearGradient>
        <radialGradient id={id('disc')} cx="50%" cy="42%" r="62%">
          <stop offset="0" stopColor="#0f3260" />
          <stop offset="1" stopColor="#050b1a" />
        </radialGradient>
        <filter id={id('glow')} x="-30%" y="-30%" width="160%" height="160%">
          <feGaussianBlur stdDeviation="2.4" result="b" />
          <feMerge>
            <feMergeNode in="b" />
            <feMergeNode in="SourceGraphic" />
          </feMerge>
        </filter>
      </defs>

      <circle cx="64" cy="64" r="57" fill={`url(#${id('disc')})`} />
      <circle cx="64" cy="64" r="57" fill="none" stroke={`url(#${id('ring')})`} strokeWidth="3.5" />

      <circle
        cx="64" cy="64" r="49" fill="none" stroke="#bae6fd" strokeOpacity="0.5"
        strokeWidth="4" strokeDasharray="1.4 7.3" transform="rotate(-90 64 64)"
      />
      <g stroke="#7dd3fc" strokeWidth="2.2" strokeLinecap="round" strokeOpacity="0.9">
        <line x1="64" y1="12" x2="64" y2="20" />
        <line x1="64" y1="108" x2="64" y2="116" />
        <line x1="12" y1="64" x2="20" y2="64" />
        <line x1="108" y1="64" x2="116" y2="64" />
      </g>

      <g stroke="#38bdf8" strokeOpacity="0.18" strokeWidth="1">
        <line x1="64" y1="24" x2="64" y2="104" />
        <line x1="24" y1="64" x2="104" y2="64" />
      </g>
      <circle cx="64" cy="64" r="33" fill="none" stroke="#38bdf8" strokeOpacity="0.22" strokeWidth="1" />

      <polygon points="64,3.5 69.5,14 58.5,14" fill="#fbbf24" />

      <line x1="32" y1="96" x2="54" y2="74" stroke={`url(#${id('trail')})`} strokeWidth="3" strokeLinecap="round" />
      <g filter={`url(#${id('glow')})`}>
        <path
          fill={`url(#${id('plane')})`}
          transform="rotate(45 64 64) translate(33 33) scale(2.6)"
          d="M21 16v-2l-8-5V3.5c0-.83-.67-1.5-1.5-1.5S10 2.67 10 3.5V9l-8 5v2l8-2.5V19l-2 1.5V22l3.5-1 3.5 1v-1.5L13 19v-5.5l8 2.5z"
        />
      </g>
    </svg>
  );
}
