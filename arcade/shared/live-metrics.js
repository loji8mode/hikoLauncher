/**
 * Immediate Live Metrics Recalculation (v0.3.1 — Requirement 2 & 9).
 *
 * Whenever the player purchases/sells hardware, repairs a host, optimizes a world,
 * installs/removes mods, or hires/upgrades/dismisses staff, this pure deterministic helper
 * immediately recalculates server TPS/MSPT, RAM/Disk/Network load, host thermal/power strain,
 * and company stability so overload warnings & diagnostics update IN THE SAME WEEK!
 */

import { HARDWARE_PARTS, SERVER_LOADERS, OPTIMIZATION_CAPS } from './config.js';
import { clampNum, quantize, getTotalServerMembers } from './state.js';
import { computeServerModEffects } from './mods.js';

function getHostRamCapGb(host) {
  return HARDWARE_PARTS.ram.tiers[host.parts?.ram || 0]?.gb || 2;
}

function getHostDiskCapGb(host, state) {
  const base = HARDWARE_PARTS.storage.tiers[host.parts?.storage || 0]?.gb || 20;
  const dimLvl = state?.research?.supertechLevels?.dimensional_storage || 0;
  const mult = dimLvl > 0 ? 1 + 4 * Math.log2(1 + dimLvl) : 1;
  return Math.round(base * mult);
}

function getHostPowerDrawW(host) {
  let w = 25;
  for (const partId of ['cpu', 'ram', 'gpu', 'storage', 'network', 'cooling']) {
    w += HARDWARE_PARTS[partId].tiers[host.parts?.[partId] || 0]?.watts || 0;
  }
  return w;
}

function getHostPowerCapW(host) {
  return HARDWARE_PARTS.power.tiers[host.parts?.power || 0]?.capacityWatts || 350;
}

/**
 * Deterministically recomputes live operational telemetry on `state` in place.
 * Called immediately inside `applyAction` on hardware/world/mod/staff mutations.
 */
export function recalculateLiveMetrics(state) {
  if (!state || !Array.isArray(state.hosts) || !Array.isArray(state.logicalServers)) return state;

  const stLvls = state.research?.supertechLevels || {};
  const quantumMainMult = stLvls.quantum_core > 0 ? 1 + 4.0 * Math.log2(1 + stLvls.quantum_core) : 1.0;
  const cryoThermalFactor = stLvls.cryo_cooling > 0 ? Math.max(0.15, 1 / (1 + 1.5 * Math.log2(1 + stLvls.cryo_cooling))) : 1.0;
  const photonNetMult = stLvls.photon_network > 0 ? 1 + 5.0 * Math.log2(1 + stLvls.photon_network) : 1.0;
  const dimStorageIoMult = stLvls.dimensional_storage > 0 ? 1 + 2.0 * Math.log2(1 + stLvls.dimensional_storage) : 1.0;

  const neuralLvl = stLvls.neural_admin || 0;
  const neuralMult = neuralLvl > 0 ? 1 + 0.28 * Math.log2(1 + neuralLvl) : 1.0;
  const tech = (state.staff || []).find((s) => s.role === 'technician');
  const techPower = tech ? (1 + (tech.level - 1) * 0.45) * neuralMult : 0;

  const activeServers = state.logicalServers.filter((s) => s.status !== 'archived');
  let stabilitySum = 0;
  let activeCount = 0;

  for (const host of state.hosts) {
    const hosted = activeServers.filter((s) => s.hostId === host.id);
    const running = hosted.filter((s) => s.status === 'running');

    const hostCpu = HARDWARE_PARTS.cpu.tiers[host.parts?.cpu || 0] || HARDWARE_PARTS.cpu.tiers[0];
    const hostRamGb = getHostRamCapGb(host);
    const hostDiskCapGb = getHostDiskCapGb(host, state);
    const hostStorage = HARDWARE_PARTS.storage.tiers[host.parts?.storage || 0] || HARDWARE_PARTS.storage.tiers[0];
    const hostNet = HARDWARE_PARTS.network.tiers[host.parts?.network || 0] || HARDWARE_PARTS.network.tiers[0];
    const coolCapW = HARDWARE_PARTS.cooling.tiers[host.parts?.cooling || 0]?.thermalWatts || 220;

    const drawW = getHostPowerDrawW(host);
    const powerCapW = getHostPowerCapW(host);
    const thermalRatio = (drawW / Math.max(50, coolCapW)) * cryoThermalFactor;
    const powerRatio = drawW / Math.max(100, powerCapW);
    let thermalPenaltyMs = 0;
    if (thermalRatio > 0.96) thermalPenaltyMs += quantize((thermalRatio - 0.96) * 16, 2);
    if (powerRatio > 1.0) thermalPenaltyMs += quantize((powerRatio - 1.0) * 22, 2);

    const effMainThread = hostCpu.mainThread * quantumMainMult;
    const effCores = hostCpu.cores * (stLvls.quantum_core > 0 ? 1 + 0.5 * stLvls.quantum_core : 1);
    const effNetMbps = hostNet.mbps * photonNetMult;
    const orbitalPing = host.site === 'orbital' ? 40 : 0;
    const ioSpeed = hostStorage.ioSpeed * dimStorageIoMult;

    let hostDiskUsed = 0;
    for (const s of hosted) {
      hostDiskUsed += (s.world?.sizeGb || 0.5) + (s.world?.backupSizeGb || 0);
    }

    const pre = {};
    let hostRamDemand = 0;
    let hostNetDemand = 0;
    let hostThreads = 0;

    for (const srv of running) {
      const modFx = computeServerModEffects(srv);
      const totalMembers = getTotalServerMembers(srv);
      const satNorm = clampNum((srv.satisfaction ?? 76) / 100, 0.2, 1.0);
      const activeMembers = Math.round(totalMembers * clampNum(0.38 + satNorm * 0.34, 0.38, 0.72));
      const concAvg = clampNum(0.14 + ((srv.noveltyScore ?? 24) / 100) * 0.12, 0.12, 0.30);
      const concPeak = clampNum(concAvg * 1.55, 0.20, 0.45);

      const rawPeak = Math.max(1, activeMembers * concPeak);
      const autoCap = Math.max(srv.settings?.maxPlayers || 24, Math.round(hostCpu.cores * 12 + hostRamGb * 4));
      const isUp = host.status === 'running';
      const admittedPeak = isUp ? Math.min(autoCap, Math.ceil(rawPeak)) : 0;
      const deniedJoins = isUp ? Math.max(0, Math.round(rawPeak - autoCap)) : Math.round(rawPeak);

      const vd = srv.settings?.viewDistance || 10;
      const sd = srv.settings?.simulationDistance || 8;
      const overlap = admittedPeak <= 1 ? 1.0 : Math.max(0.38, 1 - Math.log10(admittedPeak) * 0.26);
      const loadedChunks = Math.round(admittedPeak * Math.pow(2 * vd + 1, 2) * overlap * 0.24);
      const tickingChunks = Math.round(admittedPeak * Math.pow(2 * sd + 1, 2) * overlap * 0.21);

      const explorerShare = totalMembers > 0 ? (srv.cohorts?.explorers?.members || 0) / totalMembers : 0.15;
      const pregenRatio = clampNum((srv.world?.pregeneratedChunks || 0) / Math.max(2000, (srv.world?.exploredChunks || 1200) + 1500), 0, 0.82);
      const newChunksGen = Math.round(admittedPeak * 0.65 * (0.25 + explorerShare * 0.85) * 16 * (1 - pregenRatio));

      const loaderDef = SERVER_LOADERS[srv.loader] || SERVER_LOADERS.vanilla;
      const rawRamGb = 0.60 + loaderDef.baseRamOverheadGb + admittedPeak * 0.036 + loadedChunks * 0.00036 + modFx.ramLoadGb;
      const effRamGb = quantize(rawRamGb * (1 - modFx.ramReduction), 2);

      const rawNetMbps = admittedPeak * (0.35 + vd * 0.04) + newChunksGen * 0.014 + modFx.networkLoadMbps;
      const effNetMbpsDemand = quantize(rawNetMbps * (1 - modFx.networkReduction), 2);

      hostRamDemand += effRamGb;
      hostNetDemand += effNetMbpsDemand;
      hostThreads += 1.0 + (newChunksGen > 40 ? 0.4 : 0.12);

      pre[srv.id] = {
        modFx, totalMembers, activeMembers, admittedPeak, deniedJoins,
        tickingChunks, newChunksGen, effRamGb, effNetMbpsDemand, loaderDef
      };
    }

    const hostRamPressure = hostRamDemand / Math.max(0.5, hostRamGb);
    const hostDiskPressure = hostDiskUsed / Math.max(1, hostDiskCapGb);
    const hostNetCong = hostNetDemand / Math.max(1, effNetMbps);
    const mcContention = Math.max(0, (hostThreads / Math.max(1, effCores)) - 0.85);

    for (const srv of hosted) {
      activeCount++;
      if (srv.status !== 'running' || host.status !== 'running') {
        srv.lastMetrics = {
          ...(srv.lastMetrics || {}),
          tpsAvg: 0,
          msptAvg: 0,
          stabilityScore: 0,
          onlinePeak: 0,
          uptimeRatio: 0
        };
        continue;
      }

      const p = pre[srv.id];
      const entities = p.admittedPeak * 17;
      const redstoneWork = p.admittedPeak * 0.42 * (1 - p.modFx.redstoneReduction);
      const genWork = (p.newChunksGen * 0.052) * (1 - p.modFx.genReduction);

      const rawMainMs = 7.0 + p.loaderDef.baseCpuOverhead + p.admittedPeak * 0.80 +
        p.tickingChunks * 0.008 + entities * 0.02 + redstoneWork + genWork +
        p.modFx.cpuLoad * (0.35 + Math.min(1.1, p.admittedPeak / 20));

      const techCpuRed = Math.min(0.12, techPower * 0.035);
      const manualOptRed = (srv.optimizationBoostWeeks || 0) > 0 ? 0.05 : 0;
      const totalCpuEff = Math.min(
        OPTIMIZATION_CAPS.maxCombinedCpuReduction,
        1 - (1 - p.modFx.cpuReduction) * (1 - techCpuRed) * (1 - manualOptRed)
      );
      const scaledMainMs = (rawMainMs / Math.max(0.5, effMainThread)) * (1 - totalCpuEff);

      const effRamPress = Math.max(hostRamPressure, p.effRamGb / Math.max(0.5, srv.allocatedRamGb));
      const gcMs = effRamPress > 0.88 ? (effRamPress - 0.88) * 50 : 0;
      const oomOutage = effRamPress > 1.12 ? clampNum((effRamPress - 1.12) * 0.85, 0.14, 0.72) : 0;

      let ioMs = ((p.newChunksGen * 0.014) * (1 - (p.modFx.storageReduction || 0))) / Math.max(0.5, ioSpeed);
      if (hostDiskPressure > 0.95) ioMs += 16;

      const totalMspt = quantize(Math.max(2, scaledMainMs + mcContention * 15 + gcMs + ioMs + thermalPenaltyMs), 1);
      const tps = oomOutage >= 0.98 ? 0 : quantize(Math.min(20, 1000 / Math.max(1, totalMspt)), 1);

      const congMs = hostNetCong > 0.65 ? Math.min(420, Math.pow(hostNetCong - 0.65, 1.6) * 140) : hostNetCong * 12;
      const pingMs = Math.round(hostNet.basePingMs + orbitalPing + congMs);
      const uptimeRatio = quantize(clampNum(1 - oomOutage, 0, 1), 3);
      const stabilityScore = Math.round(
        clampNum((tps / 20) * 55 + clampNum(1 - Math.max(0, pingMs - 35) / 160, 0, 1) * 20 + uptimeRatio * 25, 0, 100)
      );

      srv.lastMetrics = {
        ...(srv.lastMetrics || {}),
        tpsAvg: tps,
        tpsMin: Math.min(tps, srv.lastMetrics?.tpsMin ?? tps),
        msptAvg: totalMspt,
        msptPeak: Math.max(totalMspt, srv.lastMetrics?.msptPeak ?? totalMspt),
        pingAvg: pingMs,
        ramPeakGb: p.effRamGb,
        diskUsedGb: quantize((srv.world?.sizeGb || 0.5) + (srv.world?.backupSizeGb || 0), 2),
        netMbps: p.effNetMbpsDemand,
        onlinePeak: p.admittedPeak,
        activeMembers: p.activeMembers,
        totalMembers: p.totalMembers,
        uptimeRatio,
        stabilityScore,
        deniedJoins: p.deniedJoins
      };
      stabilitySum += stabilityScore;
    }
  }

  if (state.company) {
    state.company.stability = activeCount > 0 ? Math.round(stabilitySum / activeCount) : 0;
  }
  return state;
}
