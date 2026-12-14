/**
 * Lightweight SVG trend charts (with screen-reader accessible summaries) and
 * optional Canvas 2D pixel-tile world visualization (repaints only on state change).
 */

import { createSubstream } from '../shared/prng.js';

export function createSparklineSvg(points, {
  width = 300,
  height = 84,
  stroke = 'var(--green)',
  label = 'Trend',
  minVal = null,
  maxVal = null
} = {}) {
  const ns = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(ns, 'svg');
  svg.setAttribute('viewBox', `0 0 ${width} ${height}`);
  svg.setAttribute('width', '100%');
  svg.setAttribute('height', String(height));
  svg.setAttribute('role', 'img');
  svg.setAttribute('aria-label', `${label}: ${points.length} data points`);

  if (!points || points.length === 0) {
    const txt = document.createElementNS(ns, 'text');
    txt.setAttribute('x', '10');
    txt.setAttribute('y', String(height / 2));
    txt.setAttribute('fill', 'var(--muted)');
    txt.setAttribute('font-size', '12');
    txt.textContent = 'No data yet';
    svg.appendChild(txt);
    return svg;
  }

  const lo = minVal !== null ? minVal : Math.min(...points);
  const hi = maxVal !== null ? maxVal : Math.max(...points);
  const span = Math.max(1e-6, hi - lo);
  const pad = 8;

  const coords = points.map((v, i) => {
    const x = points.length === 1
      ? width / 2
      : pad + (i / (points.length - 1)) * (width - pad * 2);
    const y = height - pad - ((v - lo) / span) * (height - pad * 2);
    return `${x.toFixed(1)},${y.toFixed(1)}`;
  });

  const poly = document.createElementNS(ns, 'polyline');
  poly.setAttribute('fill', 'none');
  poly.setAttribute('stroke', stroke);
  poly.setAttribute('stroke-width', '2.5');
  poly.setAttribute('points', coords.join(' '));
  svg.appendChild(poly);

  return svg;
}

/**
 * Draw an optional illustrative 2D tile world preview on Canvas (no continuous animation loop!).
 * Capped at 32 player markers regardless of population size so idle CPU stays near zero.
 */
export function drawWorldCanvas(canvas, server, seed = 1337) {
  if (!canvas || !server) return;
  const ctx = canvas.getContext('2d');
  if (!ctx) return;

  const w = canvas.width;
  const h = canvas.height;
  const tile = 10;
  const cols = Math.floor(w / tile);
  const rows = Math.floor(h / tile);
  const cx = Math.floor(cols / 2);
  const cy = Math.floor(rows / 2);

  const exploredRadius = Math.min(Math.max(cx, cy), Math.max(3, Math.sqrt((server.world?.exploredChunks || 1200) / 80)));
  const pregenRadius = Math.min(Math.max(cx, cy), exploredRadius + Math.sqrt((server.world?.pregeneratedChunks || 0) / 140));

  const rng = createSubstream(seed, 'worldmap', server.id);

  ctx.clearRect(0, 0, w, h);
  for (let y = 0; y < rows; y++) {
    for (let x = 0; x < cols; x++) {
      const dist = Math.hypot(x - cx, y - cy);
      const n = rng.nextFloat();
      if (dist <= exploredRadius) {
        if (n < 0.16) ctx.fillStyle = '#3b82b8';       // water tile
        else if (n < 0.30) ctx.fillStyle = '#6c7a74';  // stone/mountain
        else if (n < 0.78) ctx.fillStyle = '#2fa377';  // grass biome
        else ctx.fillStyle = '#1f7051';                // forest biome
      } else if (dist <= pregenRadius) {
        ctx.fillStyle = '#2d453d'; // pre-generated frontier
      } else {
        ctx.fillStyle = '#141918'; // unexplored
      }
      ctx.fillRect(x * tile, y * tile, tile - 1, tile - 1);
    }
  }

  // Spawn hub marker
  ctx.fillStyle = '#efa8cf';
  ctx.fillRect(cx * tile - 2, cy * tile - 2, tile + 3, tile + 3);
  ctx.fillStyle = '#ffffff';
  ctx.fillRect(cx * tile + 2, cy * tile + 2, 5, 5);

  // Sampled player markers (strictly capped at 32!)
  const markerCount = Math.min(32, Math.max(0, Math.round(server.lastMetrics?.onlinePeak || 0)));
  const pRng = createSubstream(seed, 'markers', server.id, server.lastMetrics?.onlinePeak || 0);
  for (let i = 0; i < markerCount; i++) {
    const angle = pRng.nextFloat() * Math.PI * 2;
    const rad = pRng.nextFloat() * Math.max(2, exploredRadius - 0.5);
    const px = Math.round((cx + Math.cos(angle) * rad) * tile);
    const py = Math.round((cy + Math.sin(angle) * rad) * tile);
    ctx.fillStyle = '#ffdf70';
    ctx.fillRect(px, py, 5, 5);
  }
}
