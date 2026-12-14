/**
 * Deterministic 32-bit xorshift PRNG with keyed substreams.
 * Zero Math.random() or Date.now() usage in game logic.
 * Same seed + same canonical action sequence produces bit-identical outcomes
 * across browsers and the Node.js authoritative backend.
 */

export function hashStringToUint32(str) {
  let h = 2166136261 >>> 0;
  const s = String(str ?? '');
  for (let i = 0; i < s.length; i++) {
    h ^= s.charCodeAt(i);
    h = Math.imul(h, 16777619) >>> 0;
  }
  return (h === 0 ? 0x9e3779b9 : h) >>> 0;
}

export function normalizeSeed(seed) {
  if (typeof seed === 'number' && Number.isFinite(seed)) {
    const n = (Math.floor(seed) >>> 0);
    return n === 0 ? 0x6d2b79f5 : n;
  }
  if (typeof seed === 'string' && seed.trim().length > 0) {
    return hashStringToUint32(seed.trim());
  }
  return 0x6d2b79f5;
}

export class SeededRng {
  constructor(stateUint32) {
    this.state = normalizeSeed(stateUint32);
  }

  /** Advance internal state by 1 step and return uint32 in [1, 2^32 - 1] */
  nextUint32() {
    let x = this.state >>> 0;
    x ^= (x << 13) >>> 0;
    x ^= x >>> 17;
    x ^= (x << 5) >>> 0;
    this.state = (x === 0 ? 0x9e3779b9 : x) >>> 0;
    return this.state;
  }

  /** Float in [0, 1) quantized cleanly across runtimes */
  nextFloat() {
    return (this.nextUint32() >>> 0) / 4294967296;
  }

  /** Inclusive integer in [min, max] */
  nextInt(min, max) {
    if (max <= min) return min;
    const span = max - min + 1;
    return min + (this.nextUint32() % span);
  }

  /** Float in [min, max] */
  nextRange(min, max) {
    return min + this.nextFloat() * (max - min);
  }

  /** Deterministic stochastic rounding of a non-negative real count */
  roundStochastic(value) {
    if (!Number.isFinite(value) || value <= 0) return 0;
    const whole = Math.floor(value);
    const frac = value - whole;
    return whole + (this.nextFloat() < frac ? 1 : 0);
  }

  /** Create an isolated substream without mutating parent RNG state */
  fork(label) {
    const mixed = (this.state ^ hashStringToUint32(label)) >>> 0;
    const child = new SeededRng(mixed);
    child.nextUint32(); // warm-up mix
    return child;
  }
}

export function createSubstream(baseSeed, ...parts) {
  const key = parts.join('|');
  const combined = (normalizeSeed(baseSeed) ^ hashStringToUint32(key)) >>> 0;
  const rng = new SeededRng(combined);
  rng.nextUint32();
  return rng;
}
