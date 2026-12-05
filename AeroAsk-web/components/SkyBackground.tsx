// components/SkyBackground.tsx
//
// Fixed full-screen night sky: stars, drifting clouds, a dotted flight path
// and two planes with contrails. Pure markup + CSS animation (see globals.css,
// ".sky-bg"), so it is a server component and costs no client JS.

/** Small seeded PRNG so the star field is identical on every render. */
function mulberry32(seed: number) {
  return () => {
    seed |= 0;
    seed = (seed + 0x6d2b79f5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const rand = mulberry32(2026);
const STARS = Array.from({ length: 80 }, () => ({
  x: +(rand() * 100).toFixed(2),
  y: +(rand() * 72).toFixed(2), // keep stars in the upper sky
  r: +(0.5 + rand() * 1.1).toFixed(2),
  delay: +(rand() * 6).toFixed(2),
}));

interface CloudSpec {
  top: string;
  width: number;
  opacity: number;
  blur: number;
  duration: number;
  delay: number;
}

const CLOUDS: CloudSpec[] = [
  { top: '8%',  width: 360, opacity: 0.1, blur: 3, duration: 190, delay: -40 },
  { top: '24%', width: 240, opacity: 0.12, blur: 2, duration: 140, delay: -95 },
  { top: '42%', width: 460, opacity: 0.09, blur: 4, duration: 230, delay: -150 },
  { top: '60%', width: 300, opacity: 0.13, blur: 2, duration: 170, delay: -20 },
  { top: '74%', width: 520, opacity: 0.11, blur: 4, duration: 260, delay: -210 },
  { top: '88%', width: 340, opacity: 0.12, blur: 3, duration: 200, delay: -120 },
];

function CloudShape({ spec }: { spec: CloudSpec }) {
  return (
    <svg
      className="cloud"
      viewBox="0 0 240 100"
      width={spec.width}
      style={
        {
          top: spec.top,
          '--cloud-opacity': spec.opacity,
          '--cloud-blur': `${spec.blur}px`,
          '--cloud-duration': `${spec.duration}s`,
          '--cloud-delay': `${spec.delay}s`,
        } as React.CSSProperties
      }
    >
      <g fill="currentColor">
        <circle cx="62" cy="62" r="28" />
        <circle cx="104" cy="44" r="36" />
        <circle cx="150" cy="56" r="30" />
        <circle cx="188" cy="66" r="22" />
        <rect x="40" y="62" width="170" height="26" rx="13" />
      </g>
    </svg>
  );
}

/** Airliner silhouette (Lucide "plane" outline, filled). Points north-east. */
function PlaneIcon() {
  return (
    <svg className="plane-icon" viewBox="0 0 24 24" fill="currentColor" stroke="currentColor" strokeWidth="1" strokeLinejoin="round">
      <path d="M17.8 19.2 16 11l3.5-3.5C21 6 21.5 4 21 3c-1-.5-3 0-4.5 1.5L13 8 4.8 6.2c-.5-.1-.9.1-1.1.5l-.3.5c-.2.5-.1 1 .3 1.3L9 12l-2 3H4l-1 1 3 2 2 3 1-1v-3l3-2 3.5 5.3c.3.4.8.5 1.3.3l.5-.2c.4-.3.6-.7.5-1.2z" />
    </svg>
  );
}

export default function SkyBackground() {
  return (
    <div className="sky-bg" aria-hidden="true">
      <div className="sky-horizon" />

      <svg className="sky-stars" xmlns="http://www.w3.org/2000/svg">
        {STARS.map((s, i) => (
          <circle
            key={i}
            className="star"
            cx={`${s.x}%`}
            cy={`${s.y}%`}
            r={s.r}
            style={{ animationDelay: `${s.delay}s` }}
          />
        ))}
      </svg>

      <svg className="sky-path" viewBox="0 0 1440 800" preserveAspectRatio="none">
        <path className="flight-path" d="M-60 640 C 360 180, 980 760, 1500 120" />
      </svg>

      {CLOUDS.map((c, i) => (
        <CloudShape key={i} spec={c} />
      ))}

      <div className="plane plane-west">
        <div className="contrail" />
        <PlaneIcon />
      </div>

      <div className="plane plane-east">
        <div className="contrail" />
        <PlaneIcon />
      </div>
    </div>
  );
}
