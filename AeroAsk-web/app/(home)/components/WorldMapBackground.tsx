'use client';



import { useEffect, useRef } from 'react';
import {
  geoNaturalEarth1,
  geoPath,
  geoGraticule10,
  geoInterpolate,
  geoDistance,
} from 'd3-geo';
import { feature, mesh } from 'topojson-client';

type LonLat = [number, number];

/* Airports (lon, lat) */
const AIRPORTS: Record<string, LonLat> = {
  JFK: [-73.78, 40.64], LAX: [-118.41, 33.94], ORD: [-87.9, 41.98],
  ATL: [-84.43, 33.64], DFW: [-97.04, 32.9], SFO: [-122.38, 37.62],
  SEA: [-122.31, 47.45], YYZ: [-79.63, 43.68], YVR: [-123.18, 49.19],
  MEX: [-99.07, 19.44], MIA: [-80.29, 25.79], BOG: [-74.15, 4.7],
  GRU: [-46.47, -23.43], EZE: [-58.54, -34.82], SCL: [-70.79, -33.39],
  LIM: [-77.11, -12.02], HNL: [-157.92, 21.32], ANC: [-149.99, 61.17],
  KEF: [-22.62, 63.99],
  LHR: [-0.46, 51.47], CDG: [2.55, 49.01], FRA: [8.57, 50.03],
  AMS: [4.76, 52.31], MAD: [-3.57, 40.49], IST: [28.75, 41.26],
  SVO: [37.41, 55.97],
  CAI: [31.41, 30.11], DXB: [55.36, 25.25], DOH: [51.61, 25.27],
  JNB: [28.24, -26.14], CPT: [18.6, -33.97], NBO: [36.93, -1.32],
  LOS: [3.32, 6.58], ADD: [38.8, 8.98],
  ISB: [72.83, 33.55], DEL: [77.1, 28.56], BOM: [72.87, 19.09],
  SIN: [103.99, 1.36], BKK: [100.75, 13.69], HKG: [113.92, 22.31],
  PEK: [116.6, 40.08], PVG: [121.81, 31.14], ICN: [126.45, 37.46],
  HND: [139.78, 35.55],
  SYD: [151.18, -33.94], MEL: [144.84, -37.67], AKL: [174.79, -37.01],
  PER: [115.97, -31.94],
};

const HUBS = new Set(['JFK', 'LAX', 'LHR', 'FRA', 'DXB', 'SIN', 'HND', 'HKG', 'PEK', 'ATL', 'IST']);

const ROUTE_PAIRS: [string, string][] = [
  // North Atlantic
  ['JFK', 'LHR'], ['JFK', 'CDG'], ['JFK', 'FRA'], ['ORD', 'LHR'], ['ATL', 'AMS'],
  ['YYZ', 'LHR'], ['MIA', 'MAD'], ['JFK', 'KEF'], ['KEF', 'LHR'],
  ['YYZ', 'FRA'], ['DFW', 'LHR'],
  // North America
  ['JFK', 'LAX'], ['JFK', 'SFO'], ['ORD', 'LAX'], ['ATL', 'DFW'], ['SEA', 'ORD'],
  ['YVR', 'YYZ'], ['LAX', 'MEX'], ['MIA', 'MEX'], ['SEA', 'ANC'], ['ATL', 'MIA'],
  ['DFW', 'SFO'],
  // Pacific
  ['LAX', 'HND'], ['SFO', 'HKG'], ['SEA', 'ICN'], ['LAX', 'SYD'], ['LAX', 'HNL'],
  ['HNL', 'HND'], ['SFO', 'PVG'], ['YVR', 'PEK'], ['LAX', 'AKL'], ['HNL', 'SYD'],
  ['ANC', 'HND'],
  // South America
  ['MIA', 'BOG'], ['BOG', 'GRU'], ['GRU', 'EZE'], ['EZE', 'SCL'], ['LIM', 'SCL'],
  ['MIA', 'GRU'], ['GRU', 'LHR'], ['GRU', 'MAD'], ['GRU', 'JNB'], ['LIM', 'BOG'],
  ['MEX', 'BOG'], ['JFK', 'GRU'],
  // Europe
  ['LHR', 'FRA'], ['CDG', 'MAD'], ['AMS', 'IST'], ['FRA', 'SVO'], ['LHR', 'IST'],
  ['CDG', 'SVO'], ['FRA', 'IST'],
  // Europe ↔ Middle East / Africa
  ['LHR', 'DXB'], ['FRA', 'DXB'], ['IST', 'DXB'], ['CDG', 'CAI'], ['IST', 'CAI'],
  ['LHR', 'JNB'], ['AMS', 'NBO'], ['CDG', 'LOS'], ['FRA', 'ADD'], ['LHR', 'CPT'],
  ['MAD', 'LOS'],
  // Middle East / Africa / South Asia
  ['DXB', 'DEL'], ['DXB', 'BOM'], ['DOH', 'ISB'], ['DXB', 'ISB'], ['DOH', 'JNB'],
  ['ADD', 'NBO'], ['JNB', 'NBO'], ['CAI', 'ADD'], ['ISB', 'DEL'], ['DOH', 'SIN'],
  ['DXB', 'NBO'], ['LOS', 'JNB'], ['DOH', 'LHR'],
  // Asia
  ['DEL', 'SIN'], ['BOM', 'SIN'], ['SIN', 'HKG'], ['HKG', 'PEK'], ['PEK', 'HND'],
  ['PVG', 'ICN'], ['ICN', 'HND'], ['BKK', 'HKG'], ['SIN', 'BKK'], ['PEK', 'DEL'],
  ['PVG', 'HKG'], ['SVO', 'PEK'], ['DEL', 'BKK'],
  // Europe ↔ Asia
  ['LHR', 'SIN'], ['FRA', 'PEK'], ['CDG', 'HND'], ['SVO', 'HND'], ['IST', 'HKG'],
  ['AMS', 'DEL'], ['FRA', 'BOM'],
  // Oceania
  ['SYD', 'MEL'], ['SYD', 'AKL'], ['SIN', 'SYD'], ['PER', 'SIN'], ['PER', 'MEL'],
  ['HKG', 'SYD'], ['DXB', 'SYD'], ['MEL', 'AKL'], ['JNB', 'PER'], ['DOH', 'MEL'],
].filter(([a, b]) => a in AIRPORTS && b in AIRPORTS) as [string, string][];

/* ── Material "flight" glyph (24×24, nose points up) ─────────────────────── */
const PLANE_PATH = 'M21 16v-2l-8-5V3.5c0-.83-.67-1.5-1.5-1.5S10 2.67 10 3.5V9l-8 5v2l8-2.5V19l-2 1.5V22l3.5-1 3.5 1v-1.5L13 19v-5.5l8 2.5z';

const SAMPLES = 220; // points per route
const TRAIL = 26; // contrail length in samples

interface Route {
  a: LonLat;
  b: LonLat;
  dist: number; // radians
  interp: (t: number) => LonLat;
  xs: Float32Array;
  ys: Float32Array;
  gap: Uint8Array; // 1 if segment i→i+1 wraps the antimeridian / is invalid
}

interface Plane {
  route: number;
  dir: 1 | -1;
  t: number;
  v: number; // angular speed (rad/s)
  scale: number;
}

const rand = (a: number, b: number) => a + Math.random() * (b - a);
const clamp = (v: number, lo: number, hi: number) => Math.max(lo, Math.min(hi, v));

export default function WorldMapBackground() {
  const wrapRef = useRef<HTMLDivElement>(null);
  const canvasRef = useRef<HTMLCanvasElement>(null);

  useEffect(() => {
    const canvas = canvasRef.current;
    const wrap = wrapRef.current;
    if (!canvas || !wrap) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;

    const reduceMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    const planePath = new Path2D(PLANE_PATH);

    let cancelled = false;
    let raf = 0;
    let resizeTimer: ReturnType<typeof setTimeout> | undefined;
    let last = 0;
    let W = 0;
    let H = 0;
    let dpr = 1;

    // eslint-disable-next-line @typescript-eslint/no-explicit-any
    let world: any = null;
    const staticCanvas = document.createElement('canvas');
    let routes: Route[] = [];
    let airportXY: { x: number; y: number; hub: boolean; phase: number }[] = [];
    const planes: Plane[] = [];

    /* ── Plane lifecycle ─────────────────────────────────────────────────── */
    const spawn = (initial: boolean): Plane => {
      const route = Math.floor(Math.random() * routes.length);
      const dist = routes[route]?.dist ?? 1;
      const v = rand(0.028, 0.05);
      return {
        route,
        dir: Math.random() < 0.5 ? 1 : -1,
        t: initial ? Math.random() : -rand(0, 0.15) * (v / dist) * 10, // small random delay
        v,
        scale: rand(0.75, 1.25),
      };
    };

    /* ── Layout: projection, static layer, route geometry ────────────────── */
    const layout = () => {
      W = window.innerWidth;
      H = window.innerHeight;
      dpr = Math.min(window.devicePixelRatio || 1, 2);

      for (const c of [canvas, staticCanvas]) {
        c.width = Math.round(W * dpr);
        c.height = Math.round(H * dpr);
      }
      canvas.style.width = `${W}px`;
      canvas.style.height = `${H}px`;
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);

      const proj = geoNaturalEarth1().precision(0.5);
      const sphere = { type: 'Sphere' } as const;
      proj.fitWidth(W, sphere);
      const sw = proj.scale();
      proj.fitHeight(H, sphere);
      const sh = proj.scale();
      // "cover" the viewport, but don't zoom absurdly on tall phone screens
      proj.scale(Math.max(sw, Math.min(sh, sw * 1.6)) * 1.06).translate([W / 2, H / 2]);
      // Anchor the map by its visible land (around 10° N) instead of the equator,
     // so the continents sit lower and fill the screen.
      const anchor = proj([0, 10]);
      if (anchor) proj.translate([W / 2, H * 0.54 + (H / 2 - anchor[1])]);

      /* Route geometry (projected once per resize) */
      routes = ROUTE_PAIRS.map(([ca, cb]) => {
        const a = AIRPORTS[ca];
        const b = AIRPORTS[cb];
        const interp = geoInterpolate(a, b) as (t: number) => LonLat;
        const xs = new Float32Array(SAMPLES);
        const ys = new Float32Array(SAMPLES);
        const gap = new Uint8Array(SAMPLES);
        for (let i = 0; i < SAMPLES; i++) {
          const p = proj(interp(i / (SAMPLES - 1)));
          xs[i] = p ? p[0] : NaN;
          ys[i] = p ? p[1] : NaN;
        }
        for (let i = 0; i < SAMPLES - 1; i++) {
          const dx = Math.abs(xs[i + 1] - xs[i]);
          gap[i] = Number.isNaN(dx) || dx > W * 0.4 ? 1 : 0;
        }
        return { a, b, dist: geoDistance(a, b), interp, xs, ys, gap };
      });

      airportXY = Object.entries(AIRPORTS).map(([code, ll]) => {
        const p = proj(ll) ?? [-100, -100];
        return { x: p[0], y: p[1], hub: HUBS.has(code), phase: Math.random() };
      });

      /* Keep the plane population in step with the screen size */
      const target = Math.round(clamp(W / 45, 14, 36));
      while (planes.length < target) planes.push(spawn(true));
      planes.length = Math.min(planes.length, target);
      for (const p of planes) if (p.route >= routes.length) p.route = 0;

      /* ── Static layer ──────────────────────────────────────────────────── */
      const sctx = staticCanvas.getContext('2d');
      if (!sctx) return;
      sctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      sctx.clearRect(0, 0, W, H);
      const path = geoPath(proj, sctx);

      // soft concentric rings behind the map (radar / globe feel)
      sctx.lineWidth = 1;
      sctx.strokeStyle = 'rgba(56, 189, 248, 0.05)';
      for (const r of [0.22, 0.34, 0.5]) {
        sctx.beginPath();
        sctx.arc(W / 2, H * 0.5, Math.min(W, H * 1.8) * r, 0, Math.PI * 2);
        sctx.stroke();
      }

      // graticule grid
      sctx.beginPath();
      path(geoGraticule10());
      sctx.strokeStyle = 'rgba(56, 189, 248, 0.05)';
      sctx.lineWidth = 0.6;
      sctx.stroke();

      if (world) {
        // land
        sctx.beginPath();
        path(feature(world, world.objects.land));
        sctx.fillStyle = 'rgba(20, 44, 86, 0.62)';
        sctx.fill();
        sctx.strokeStyle = 'rgba(125, 190, 255, 0.34)';
        sctx.lineWidth = 0.8;
        sctx.stroke();

        // country borders
        sctx.beginPath();
        path(mesh(world, world.objects.countries, (a: unknown, b: unknown) => a !== b));
        sctx.strokeStyle = 'rgba(125, 190, 255, 0.13)';
        sctx.lineWidth = 0.5;
        sctx.stroke();
      }

      // route network
      sctx.lineCap = 'round';
      routes.forEach((r, idx) => {
        const warm = idx % 11 === 0;
        sctx.beginPath();
        let pen = false;
        for (let i = 0; i < SAMPLES; i++) {
          if (Number.isNaN(r.xs[i])) { pen = false; continue; }
          if (!pen) { sctx.moveTo(r.xs[i], r.ys[i]); pen = true; }
          else if (r.gap[i - 1]) sctx.moveTo(r.xs[i], r.ys[i]);
          else sctx.lineTo(r.xs[i], r.ys[i]);
        }
        sctx.strokeStyle = warm
          ? 'rgba(251, 191, 36, 0.20)'
          : idx % 2
            ? 'rgba(56, 189, 248, 0.20)'
            : 'rgba(103, 232, 249, 0.17)';
        sctx.lineWidth = 0.9;
        sctx.stroke();
      });
    };

    /* ── Frame ───────────────────────────────────────────────────────────── */
    const drawFrame = (dt: number, time: number) => {
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      ctx.clearRect(0, 0, W, H);
      ctx.drawImage(staticCanvas, 0, 0, W, H);

      // airports
      for (const n of airportXY) {
        const ph = (time * 0.00035 + n.phase) % 1;
        if (n.hub) {
          ctx.beginPath();
          ctx.arc(n.x, n.y, 3 + ph * 11, 0, Math.PI * 2);
          ctx.strokeStyle = `rgba(103, 232, 249, ${(1 - ph) * 0.35})`;
          ctx.lineWidth = 1;
          ctx.stroke();
        }
        ctx.beginPath();
        ctx.arc(n.x, n.y, n.hub ? 2.6 : 1.8, 0, Math.PI * 2);
        ctx.fillStyle = n.hub ? 'rgba(110, 231, 183, 0.95)' : 'rgba(125, 211, 252, 0.85)';
        ctx.shadowColor = n.hub ? 'rgba(52, 211, 153, 0.9)' : 'rgba(56, 189, 248, 0.8)';
        ctx.shadowBlur = n.hub ? 10 : 6;
        ctx.fill();
        ctx.shadowBlur = 0;
      }

      // planes
      const baseSize = clamp(W / 60, 13, 22);
      for (const p of planes) {
        const r = routes[p.route];
        if (!r) continue;
        p.t += (p.v / Math.max(r.dist, 0.2)) * dt;
        if (p.t >= 1) Object.assign(p, spawn(false));
        if (p.t < 0) continue;

        const s = p.dir > 0 ? p.t : 1 - p.t;
        const f = s * (SAMPLES - 1);
        let i = Math.floor(f);
        let k = f - i;
        if (i >= SAMPLES - 1) { i = SAMPLES - 2; k = 1; }
        if (r.gap[i] || Number.isNaN(r.xs[i]) || Number.isNaN(r.xs[i + 1])) continue;

        const x = r.xs[i] + (r.xs[i + 1] - r.xs[i]) * k;
        const y = r.ys[i] + (r.ys[i + 1] - r.ys[i]) * k;
        const ang = Math.atan2((r.ys[i + 1] - r.ys[i]) * p.dir, (r.xs[i + 1] - r.xs[i]) * p.dir);
        const fade = Math.min(1, p.t / 0.05, (1 - p.t) / 0.05);

        // contrail
        // `head` = last sample the plane has already passed; walk backwards from it
        const head = p.dir > 0 ? i : i + 1;
        let j = head;
        for (let n = 0; n < TRAIL; n++) {
          const nj = j - p.dir;
          if (nj < 0 || nj >= SAMPLES) break;
          if (r.gap[Math.min(nj, j)] || Number.isNaN(r.xs[nj])) break;
          j = nj;
        }
        if (j !== head) {
          const tx = r.xs[j];
          const ty = r.ys[j];
          const g = ctx.createLinearGradient(tx, ty, x, y);
          g.addColorStop(0, 'rgba(224, 242, 254, 0)');
          g.addColorStop(1, `rgba(224, 242, 254, ${0.6 * fade})`);
          ctx.beginPath();
          ctx.moveTo(tx, ty);
          for (let q = j; q !== head; q += p.dir) ctx.lineTo(r.xs[q], r.ys[q]);
          ctx.lineTo(r.xs[head], r.ys[head]);
          ctx.lineTo(x, y);
          ctx.strokeStyle = g;
          ctx.lineWidth = 1.6;
          ctx.stroke();
        }

        // plane glyph
        const size = baseSize * p.scale;
        ctx.save();
        ctx.translate(x, y);
        ctx.rotate(ang + Math.PI / 2);
        ctx.scale(size / 24, size / 24);
        ctx.translate(-12, -12);
        ctx.globalAlpha = fade;
        ctx.shadowColor = 'rgba(125, 211, 252, 0.9)';
        ctx.shadowBlur = 12;
        ctx.fillStyle = '#e0f2fe';
        ctx.fill(planePath);
        ctx.restore();
      }
    };

    const loop = (now: number) => {
      const dt = Math.min(0.05, (now - last) / 1000 || 0);
      last = now;
      drawFrame(dt, now);
      raf = requestAnimationFrame(loop);
    };

    const start = () => {
      if (reduceMotion || raf) return;
      last = performance.now();
      raf = requestAnimationFrame(loop);
    };
    const stop = () => {
      cancelAnimationFrame(raf);
      raf = 0;
    };

    const onResize = () => {
      clearTimeout(resizeTimer);
      resizeTimer = setTimeout(() => {
        layout();
        if (reduceMotion) drawFrame(0, 0);
      }, 150);
    };
    const onVisibility = () => (document.hidden ? stop() : start());

    /* ── Boot: load map data lazily so it stays out of the initial bundle ── */
    layout(); // draws grid + routes immediately
    import('world-atlas/countries-110m.json').then((mod) => {
      if (cancelled) return;
      world = (mod as { default?: unknown }).default ?? mod;
      layout();
      if (reduceMotion) drawFrame(0, 0);
      else start();
    });

    window.addEventListener('resize', onResize);
    document.addEventListener('visibilitychange', onVisibility);

    return () => {
      cancelled = true;
      stop();
      clearTimeout(resizeTimer);
      window.removeEventListener('resize', onResize);
      document.removeEventListener('visibilitychange', onVisibility);
    };
  }, []);

  return (
    <div ref={wrapRef} className="world-bg" aria-hidden="true">
      <canvas ref={canvasRef} className="world-bg-canvas" />
      <div className="world-bg-vignette" />
    </div>
  );
}