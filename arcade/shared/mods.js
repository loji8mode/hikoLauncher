/**
 * Simplified v0.2.0 Mod System (Section 8):
 * - ONLY two player-facing categories: `content` and `optimization`.
 * - ZERO player-facing dependency trees, library installations, or conflict popups.
 * - Keeps genuine verified version & loader compatibility filtering silently.
 * - Rewards content variety (distinct tags) over blindly installing every mod.
 * - Prevents remove/reinstall novelty farming and applies diminishing optimization returns.
 */

import { SERVER_LOADERS, OPTIMIZATION_CAPS } from './config.js';
import { clampNum, quantize } from './state.js';

/**
 * Silently check whether a verified catalog entry supports the given server's version & loader.
 */
export function isModCompatibleWithServer(entry, server) {
  if (!entry || !server) return false;
  const loaderDef = SERVER_LOADERS[server.loader];
  if (!loaderDef || !loaderDef.acceptsMods) return false;
  if (entry.type === 'plugin') return false;
  if (entry.serverSide === 'unsupported') return false;
  if (!Array.isArray(entry.versions) || !entry.versions.includes(server.version)) return false;
  if (!Array.isArray(entry.loaders) || !entry.loaders.includes(server.loader)) return false;
  return true;
}

/**
 * Plan a clean batch install of 1..N selected mods for 1 AP (zero dependency friction!).
 */
export function planModBatchInstall({ server, modIds, catalogById }) {
  if (!server) return { ok: false, errors: ['Server not found.'], toInstall: [], totalCostCents: 0 };
  const loaderDef = SERVER_LOADERS[server.loader];
  if (!loaderDef || (!loaderDef.acceptsMods && !loaderDef.acceptsPlugins)) {
    return {
      ok: false,
      errors: ['Vanilla servers do not use mods — switch loader or create a modded world.'],
      toInstall: [],
      totalCostCents: 0
    };
  }

  const installedIds = new Set((server.mods || []).map((m) => m.id));
  const uniqueIds = [...new Set(modIds || [])].slice(0, 20);
  const toInstall = [];
  const errors = [];

  for (const id of uniqueIds) {
    if (installedIds.has(id)) continue;
    const entry = catalogById.get(id);
    if (!entry) {
      errors.push(`Mod "${id}" not found in verified catalog.`);
      continue;
    }
    if (!isModCompatibleWithServer(entry, server)) {
      errors.push(`"${entry.title}" is not compatible with ${server.version} (${server.loader}).`);
      continue;
    }
    toInstall.push(entry);
  }

  if (toInstall.length === 0) {
    return {
      ok: false,
      errors: errors.length > 0 ? errors : ['Select at least one compatible mod to install.'],
      toInstall: [],
      totalCostCents: 0
    };
  }

  // Batch discount: installing multiple mods together saves setup effort (10% off 3+ mods)
  const rawCost = toInstall.reduce((acc, e) => acc + (e.sim?.setupCostCents || 10000), 0);
  const totalCostCents = toInstall.length >= 3 ? Math.round((rawCost * 0.9) / 100) * 100 : rawCost;

  return {
    ok: errors.length === 0,
    errors,
    toInstall,
    totalCostCents,
    estCpuDelta: quantize(toInstall.reduce((a, e) => a + (e.sim?.cpuLoad || 0), 0), 1),
    estRamDeltaGb: quantize(toInstall.reduce((a, e) => a + (e.sim?.ramLoadGb || 0), 0), 2)
  };
}

/**
 * Multiplicatively stack optimization reductions for a single resource with
 * deterministic diminishing returns (order-independent: strongest mod first)
 * and a strict per-resource ceiling (default 35%).
 */
export function stackOptimizationReduction(values, cap = 0.35) {
  const maxSingle = OPTIMIZATION_CAPS.maxSingleModReduction ?? 0.08;
  const decay = OPTIMIZATION_CAPS.stackDecayFactor ?? 0.84;
  const sorted = (values || [])
    .map((v) => clampNum(Number(v) || 0, 0, maxSingle))
    .filter((v) => v > 0)
    .sort((a, b) => b - a);

  let keep = 1;
  for (let i = 0; i < sorted.length; i++) {
    const effective = sorted[i] * Math.pow(decay, i);
    keep *= (1 - effective);
  }
  return quantize(Math.min(cap, Math.max(0, 1 - keep)), 4);
}

/**
 * Normalize legacy pre-v0.3.4 installed optimization mod `sim` payloads stored inside older saves
 * so they honor v0.3.4's 1–8% range and single-resource specificity without breaking saves.
 */
function extractNormalizedOptReductions(sim) {
  const maxSingle = OPTIMIZATION_CAPS.maxSingleModReduction ?? 0.08;
  const raw = {
    cpu: Math.max(0, Number(sim?.cpuReduction) || 0),
    ram: Math.max(0, Number(sim?.ramReduction) || 0),
    network: Math.max(0, Number(sim?.networkReduction) || 0),
    storage: Math.max(0, Number(sim?.storageReduction) || 0),
    gen: Math.max(0, Number(sim?.genReduction) || 0),
    redstone: Math.max(0, Number(sim?.redstoneReduction) || 0)
  };

  if (sim?.rebalanceVersion === '0.3.4') {
    return {
      cpu: clampNum(raw.cpu, 0, maxSingle),
      ram: clampNum(raw.ram, 0, maxSingle),
      network: clampNum(raw.network, 0, maxSingle),
      storage: clampNum(raw.storage, 0, maxSingle),
      gen: clampNum(raw.gen, 0, maxSingle),
      redstone: clampNum(raw.redstone, 0, maxSingle)
    };
  }

  // Legacy save payload: keep only primary focus resource (or gen+storage pair) scaled into 1–8% range
  const pairs = [
    ['cpu', raw.cpu],
    ['ram', raw.ram],
    ['network', raw.network],
    ['gen', raw.gen],
    ['redstone', raw.redstone]
  ].filter(([, v]) => v > 0);

  if (pairs.length === 0) return raw;
  pairs.sort((a, b) => b[1] - a[1]);
  const [primaryKey, primaryVal] = pairs[0];
  const scaled = quantize(clampNum(primaryVal > maxSingle ? primaryVal * 0.35 : primaryVal, 0.01, maxSingle), 3);

  const out = { cpu: 0, ram: 0, network: 0, storage: 0, gen: 0, redstone: 0 };
  out[primaryKey] = scaled;
  if (primaryKey === 'gen') {
    out.storage = quantize(clampNum(scaled * 0.7, 0.01, 0.06), 3);
  }
  return out;
}

/**
 * Aggregate simulated mod effects:
 * - Content mods grant audience fit + decaying novelty + variety bonus for diverse tags
 *   (stacking 15 identical-tag mods yields diminishing returns + higher CPU/RAM cost!)
 * - Optimization mods are strictly resource-specific and stack multiplicatively with
 *   diminishing returns capped at OPTIMIZATION_CAPS (~35% max per resource).
 */
export function computeServerModEffects(server) {
  const mods = server?.mods || [];
  let cpuLoad = 0;
  let ramLoadGb = 0;
  let diskGb = 0;
  let networkLoadMbps = 0;
  let pregenBonus = 0;
  let noveltyTotal = 0;
  const cohortAppeal = {};

  const cpuValues = [];
  const ramValues = [];
  const netValues = [];
  const storageValues = [];
  const genValues = [];
  const redstoneValues = [];

  let contentCount = 0;
  const distinctTags = new Set();
  const tagCounts = {};

  for (const m of mods) {
    const sim = m.sim || {};
    const cat = sim.category || (sim.role === 'optimization' ? 'optimization' : 'content');

    cpuLoad += sim.cpuLoad || 0;
    ramLoadGb += sim.ramLoadGb || 0;
    diskGb += (sim.diskMb || 10) / 1024;
    networkLoadMbps += sim.networkLoadMbps || 0;
    pregenBonus = Math.min(0.45, pregenBonus + (sim.pregenBonus || 0));

    if (cat === 'optimization') {
      const opt = extractNormalizedOptReductions(sim);
      if (opt.cpu > 0) cpuValues.push(opt.cpu);
      if (opt.ram > 0) ramValues.push(opt.ram);
      if (opt.network > 0) netValues.push(opt.network);
      if (opt.storage > 0) storageValues.push(opt.storage);
      if (opt.gen > 0) genValues.push(opt.gen);
      if (opt.redstone > 0) redstoneValues.push(opt.redstone);
    }
    // Preserve realistic negative RAM offset if an older save stored negative ramReduction
    if ((sim.ramReduction || 0) < 0) ramLoadGb += Math.abs(sim.ramReduction) * 2.0;

    if (cat === 'content') {
      contentCount++;
      const primaryTag = (m.tags && m.tags[0]) || 'general';
      distinctTags.add(primaryTag);
      tagCounts[primaryTag] = (tagCounts[primaryTag] || 0) + 1;
      // Variety matters! Repeated same-tag mods diminish faster than distinct content categories
      const repeatPenalty = 1 / (1 + (tagCounts[primaryTag] - 1) * 0.45);
      const packDim = 1 / (1 + Math.max(0, contentCount - 2) * 0.14);
      const weight = repeatPenalty * packDim;

      for (const [cid, val] of Object.entries(sim.appeal || {})) {
        cohortAppeal[cid] = (cohortAppeal[cid] || 0) + val * weight;
      }
      noveltyTotal += (m.noveltyRemaining ?? 0) * weight;
    } else {
      for (const [cid, val] of Object.entries(sim.appeal || {})) {
        cohortAppeal[cid] = (cohortAppeal[cid] || 0) + val * 0.6;
      }
    }
  }

  // Content variety bonus rewards curating 2–6 distinct themes rather than spamming everything
  const varietyBonus = Math.min(18, distinctTags.size * 3.2);

  return {
    cpuLoad: quantize(cpuLoad, 2),
    ramLoadGb: quantize(ramLoadGb, 3),
    diskGb: quantize(diskGb, 3),
    networkLoadMbps: quantize(networkLoadMbps, 2),
    cpuReduction: stackOptimizationReduction(cpuValues, OPTIMIZATION_CAPS.maxCpuReduction),
    ramReduction: stackOptimizationReduction(ramValues, OPTIMIZATION_CAPS.maxRamReduction),
    networkReduction: stackOptimizationReduction(netValues, OPTIMIZATION_CAPS.maxNetworkReduction),
    storageReduction: stackOptimizationReduction(storageValues, OPTIMIZATION_CAPS.maxStorageReduction),
    genReduction: stackOptimizationReduction(genValues, OPTIMIZATION_CAPS.maxGenReduction),
    redstoneReduction: stackOptimizationReduction(redstoneValues, OPTIMIZATION_CAPS.maxRedstoneReduction),
    pregenBonus: quantize(pregenBonus, 2),
    cohortAppeal,
    varietyBonus: quantize(varietyBonus, 1),
    contentCount,
    distinctTagCount: distinctTags.size,
    noveltyContribution: quantize(Math.min(48, noveltyTotal), 2)
  };
}
