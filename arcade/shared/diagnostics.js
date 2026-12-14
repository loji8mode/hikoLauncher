/**
 * Real Simulation Diagnostics & Resource Utilization Engine (v0.3.0).
 *
 * Replaces the passive "SERVER LOAD WARNING" text with real, simulation-backed telemetry
 * per physical host and logical Minecraft server — zero arbitrary or decorative percentages.
 */

import {
  DIFFICULTIES,
  HARDWARE_PARTS,
  MAX_PART_TIER,
  getPartUpgradeCostCents
} from './config.js';
import { clampNum, quantize } from './state.js';

function getHostRamCapGb(host) {
  return HARDWARE_PARTS.ram.tiers[host.parts?.ram || 0]?.gb || 2;
}

function getHostStorageCapGb(host, state) {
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

function getEffectiveCoolingCapW(host, state) {
  const baseW = HARDWARE_PARTS.cooling.tiers[host.parts?.cooling || 0]?.thermalWatts || 220;
  const cryoLvl = state?.research?.supertechLevels?.cryo_cooling || 0;
  const cryoFactor = cryoLvl > 0 ? Math.max(0.15, 1 / (1 + 1.5 * Math.log2(1 + cryoLvl))) : 1.0;
  return Math.round(baseW / cryoFactor);
}

function getEffectiveNetMbps(host, state) {
  const baseMbps = HARDWARE_PARTS.network.tiers[host.parts?.network || 0]?.mbps || 10;
  const photonLvl = state?.research?.supertechLevels?.photon_network || 0;
  const photonMult = photonLvl > 0 ? 1 + 5.0 * Math.log2(1 + photonLvl) : 1.0;
  return Math.round(baseMbps * photonMult);
}

function buildPartRecommendation(host, partId, diffCostFactor) {
  if (!host || !HARDWARE_PARTS[partId]) return null;
  const curTier = host.parts?.[partId] || 0;
  if (curTier >= MAX_PART_TIER) {
    return {
      targetPanel: 'upgrades',
      hostId: host.id,
      partId,
      canUpgrade: false,
      upgradePriceCents: 0,
      upgradeNextLabel: null
    };
  }
  const nextSpec = HARDWARE_PARTS[partId].tiers[curTier + 1];
  const priceCents = getPartUpgradeCostCents(partId, curTier + 1, diffCostFactor);
  return {
    targetPanel: 'upgrades',
    hostId: host.id,
    partId,
    canUpgrade: true,
    upgradePriceCents: priceCents,
    upgradeNextLabel: nextSpec?.label || `Tier ${curTier + 1}`
  };
}

function formatUtilPct(exactPct) {
  const v = Math.max(0, Number(exactPct) || 0);
  if (v === 0) return 0;
  if (v < 10) return quantize(v, 1);
  return Math.round(v);
}

/**
 * Compute authentic host & server resource utilization and actionable diagnostic issues.
 * Warnings disappear automatically as soon as the underlying simulation condition is resolved.
 */
export function computeDiagnostics(state) {
  const diff = DIFFICULTIES[state?.difficulty] || DIFFICULTIES.normal;
  const hosts = state?.hosts || [];
  const servers = (state?.logicalServers || []).filter((s) => s.status !== 'archived');
  const hostReports = [];
  const serverReports = [];
  const issues = [];

  for (const host of hosts) {
    const hostedServers = servers.filter((s) => s.hostId === host.id);
    const runningServers = hostedServers.filter((s) => s.status === 'running');

    // CPU utilization derived directly from simulated MSPT against the 50 ms Minecraft tick budget
    const peakMspt = runningServers.reduce((max, s) => Math.max(max, s.lastMetrics?.msptAvg ?? 11.5), 0);
    const minTps = runningServers.length > 0
      ? runningServers.reduce((min, s) => Math.min(min, s.lastMetrics?.tpsAvg ?? 20), 20)
      : 20;
    const cpuExactPct = runningServers.length > 0
      ? quantize(clampNum((peakMspt / 50) * 100, 1, 100), 2)
      : 0;
    const cpuPct = formatUtilPct(cpuExactPct);

    // RAM utilization MUST equal actual used memory divided by currently available host memory capacity
    const ramCapGb = getHostRamCapGb(host);
    const ramAllocatedGb = quantize(
      hostedServers.reduce((acc, s) => acc + (s.status === 'running' ? s.allocatedRamGb : s.allocatedRamGb * 0.15), 0),
      2
    );
    const ramPeakUsedGb = quantize(
      runningServers.reduce((acc, s) => acc + (s.lastMetrics?.ramPeakGb || 0), 0),
      2
    );
    const ramExactPct = quantize(clampNum((ramPeakUsedGb / Math.max(0.5, ramCapGb)) * 100, 0, 100), 2);
    const ramHostPct = formatUtilPct(ramExactPct);

    // Storage utilization derived from world + backup size vs host storage capacity
    const storageCapGb = getHostStorageCapGb(host, state);
    const storageUsedGb = quantize(
      hostedServers.reduce((acc, s) => acc + (s.world?.sizeGb || 0.5) + (s.world?.backupSizeGb || 0), 0),
      2
    );
    const storageExactPct = quantize(clampNum((storageUsedGb / Math.max(1, storageCapGb)) * 100, 0, 100), 2);
    const storagePct = formatUtilPct(storageExactPct);

    // Network utilization derived from actual simulated server bandwidth demand vs link capacity & ping
    const netCapMbps = getEffectiveNetMbps(host, state);
    const estMbps = quantize(
      runningServers.reduce((acc, s) => {
        if (typeof s.lastMetrics?.netMbps === 'number' && Number.isFinite(s.lastMetrics.netMbps)) {
          return acc + s.lastMetrics.netMbps;
        }
        return acc + (s.lastMetrics?.onlinePeak || 0) * 0.48 + 0.3;
      }, 0),
      2
    );
    const maxPingMs = runningServers.reduce((max, s) => Math.max(max, s.lastMetrics?.pingAvg || 0), 0);
    const bwExactPct = quantize(clampNum((estMbps / Math.max(1, netCapMbps)) * 100, 0, 100), 2);
    const pingPressurePct = maxPingMs > 55 ? quantize(clampNum(((maxPingMs - 40) / 110) * 100, 0, 100), 2) : 0;
    const networkExactPct = runningServers.length > 0 ? Math.max(bwExactPct, pingPressurePct) : 0;
    const networkPct = formatUtilPct(networkExactPct);

    // Power & Thermal (exact simulation ratios from simulation.js!)
    const powerDrawW = getHostPowerDrawW(host);
    const powerCapW = getHostPowerCapW(host);
    const powerExactPct = quantize(clampNum((powerDrawW / Math.max(100, powerCapW)) * 100, 0, 120), 2);
    const powerPct = Math.round(powerExactPct);

    const coolingCapW = getEffectiveCoolingCapW(host, state);
    const coolingExactPct = quantize(clampNum((powerDrawW / Math.max(50, coolingCapW)) * 100, 0, 120), 2);
    const coolingPct = Math.round(coolingExactPct);

    const conditionPct = Math.round(clampNum(host.condition ?? 100, 0, 100));

    hostReports.push({
      hostId: host.id,
      hostName: host.name,
      status: host.status,
      site: host.site,
      cpuPct,
      cpuExactPct,
      peakMspt: quantize(peakMspt, 1),
      minTps: quantize(minTps, 1),
      ramPct: ramHostPct,
      ramExactPct,
      ramUsedGb: ramPeakUsedGb,
      ramAllocatedGb,
      ramCapGb,
      storagePct,
      storageExactPct,
      storageUsedGb,
      storageCapGb,
      networkPct,
      networkExactPct,
      bwPct: formatUtilPct(bwExactPct),
      estMbps: quantize(estMbps, 1),
      netCapMbps,
      maxPingMs,
      powerPct,
      powerExactPct,
      powerDrawW,
      powerCapW,
      coolingPct,
      coolingExactPct,
      coolingCapW,
      conditionPct,
      serverIds: hostedServers.map((s) => s.id),
      serverNames: hostedServers.map((s) => s.name)
    });

    // Host-level diagnostic issues
    if (host.status === 'failed') {
      issues.push({
        id: `host_failed:${host.id}`,
        severity: 'critical',
        category: 'condition',
        hostId: host.id,
        hostName: host.name,
        metricPct: 100,
        metricText: '0%',
        titleKey: 'diag.issue.hostFailed.title',
        whyKey: 'diag.issue.hostFailed.why',
        impactKey: 'diag.issue.hostFailed.impact',
        fixKey: 'diag.issue.hostFailed.fix',
        vars: { host: host.name },
        recommendedAction: { targetPanel: 'upgrades', hostId: host.id, actionHint: 'repair' }
      });
    } else if (conditionPct < 75) {
      issues.push({
        id: `host_wear:${host.id}`,
        severity: conditionPct < 50 ? 'critical' : 'warn',
        category: 'condition',
        hostId: host.id,
        hostName: host.name,
        metricPct: 100 - conditionPct,
        metricText: `${conditionPct}%`,
        titleKey: 'diag.issue.wear.title',
        whyKey: 'diag.issue.wear.why',
        impactKey: 'diag.issue.wear.impact',
        fixKey: 'diag.issue.wear.fix',
        vars: { host: host.name, pct: conditionPct },
        recommendedAction: { targetPanel: 'upgrades', hostId: host.id, actionHint: 'repair' }
      });
    }

    if (powerPct >= 88) {
      issues.push({
        id: `host_power:${host.id}`,
        severity: powerPct >= 100 ? 'critical' : 'warn',
        category: 'power',
        hostId: host.id,
        hostName: host.name,
        metricPct: Math.min(100, powerPct),
        metricText: `${powerDrawW}W / ${powerCapW}W (${powerPct}%)`,
        titleKey: 'diag.issue.power.title',
        whyKey: 'diag.issue.power.why',
        impactKey: 'diag.issue.power.impact',
        fixKey: 'diag.issue.power.fix',
        vars: { host: host.name, draw: powerDrawW, cap: powerCapW, pct: powerPct },
        recommendedAction: buildPartRecommendation(host, 'power', diff.costFactor)
      });
    }

    if (coolingPct >= 85) {
      issues.push({
        id: `host_cooling:${host.id}`,
        severity: coolingPct >= 100 ? 'critical' : 'warn',
        category: 'cooling',
        hostId: host.id,
        hostName: host.name,
        metricPct: Math.min(100, coolingPct),
        metricText: `${powerDrawW}W / ${coolingCapW}W (${coolingPct}%)`,
        titleKey: 'diag.issue.cooling.title',
        whyKey: 'diag.issue.cooling.why',
        impactKey: 'diag.issue.cooling.impact',
        fixKey: 'diag.issue.cooling.fix',
        vars: { host: host.name, draw: powerDrawW, cap: coolingCapW, pct: coolingPct },
        recommendedAction: buildPartRecommendation(host, 'cooling', diff.costFactor)
      });
    }

    if (storagePct >= 75) {
      issues.push({
        id: `host_storage:${host.id}`,
        severity: storagePct >= 90 ? 'critical' : 'warn',
        category: 'storage',
        hostId: host.id,
        hostName: host.name,
        metricPct: storagePct,
        metricText: `${storageUsedGb} / ${storageCapGb} GB (${storagePct}%)`,
        titleKey: 'diag.issue.storage.title',
        whyKey: 'diag.issue.storage.why',
        impactKey: 'diag.issue.storage.impact',
        fixKey: 'diag.issue.storage.fix',
        vars: { host: host.name, used: storageUsedGb, cap: storageCapGb, pct: storagePct },
        recommendedAction: buildPartRecommendation(host, 'storage', diff.costFactor)
      });
    }

    // Per-server diagnostics (CPU TPS/MSPT, RAM pressure, Network ping, Slot cap)
    let hasServerRamIssue = false;
    for (const srv of hostedServers) {
      const m = srv.lastMetrics || {};
      const srvCpuExactPct = srv.status === 'running' ? quantize(clampNum(((m.msptAvg ?? 11.5) / 50) * 100, 1, 100), 2) : 0;
      const srvCpuPct = formatUtilPct(srvCpuExactPct);
      const srvRamExactPct = srv.status === 'running'
        ? quantize(clampNum(((m.ramPeakGb || 0) / Math.max(0.5, srv.allocatedRamGb || 1)) * 100, 0, 100), 2)
        : 0;
      const srvRamPct = formatUtilPct(srvRamExactPct);
      const srvPing = m.pingAvg ?? 40;
      const srvTps = m.tpsAvg ?? 20;
      const srvDenied = m.deniedJoins || 0;

      serverReports.push({
        serverId: srv.id,
        serverName: srv.name,
        hostId: host.id,
        hostName: host.name,
        status: srv.status,
        cpuPct: srvCpuPct,
        cpuExactPct: srvCpuExactPct,
        tpsAvg: srvTps,
        msptAvg: m.msptAvg ?? 11.5,
        ramPct: srvRamPct,
        ramExactPct: srvRamExactPct,
        ramPeakGb: m.ramPeakGb ?? 0.8,
        allocatedRamGb: srv.allocatedRamGb,
        pingAvg: srvPing,
        netMbps: quantize(m.netMbps ?? ((m.onlinePeak || 0) * 0.48 + 0.3), 1),
        stabilityScore: m.stabilityScore ?? 95,
        deniedJoins: srvDenied,
        onlinePeak: m.onlinePeak ?? 0,
        maxPlayers: srv.settings?.maxPlayers ?? 24
      });

      if (srv.status !== 'running') continue;

      if (srvCpuPct >= 70 || srvTps < 18.5) {
        issues.push({
          id: `srv_cpu:${srv.id}`,
          severity: (srvCpuPct >= 90 || srvTps < 16.5) ? 'critical' : 'warn',
          category: 'cpu',
          hostId: host.id,
          hostName: host.name,
          serverId: srv.id,
          serverName: srv.name,
          metricPct: srvCpuPct,
          metricText: `${srvTps} TPS · ${m.msptAvg ?? 11.5} ms (${srvCpuPct}%)`,
          titleKey: 'diag.issue.cpu.title',
          whyKey: 'diag.issue.cpu.why',
          impactKey: 'diag.issue.cpu.impact',
          fixKey: 'diag.issue.cpu.fix',
          vars: { server: srv.name, host: host.name, tps: srvTps, mspt: m.msptAvg ?? 11.5, pct: srvCpuPct },
          recommendedAction: buildPartRecommendation(host, 'cpu', diff.costFactor),
          secondaryAction: { targetPanel: 'minecraft', serverId: srv.id, sub: 'worlds' }
        });
      }

      if (srvRamPct >= 75) {
        hasServerRamIssue = true;
        issues.push({
          id: `srv_ram:${srv.id}`,
          severity: srvRamPct >= 90 ? 'critical' : 'warn',
          category: 'ram',
          hostId: host.id,
          hostName: host.name,
          serverId: srv.id,
          serverName: srv.name,
          metricPct: srvRamPct,
          metricText: `${m.ramPeakGb ?? 0.8} / ${srv.allocatedRamGb} GB (${srvRamPct}%)`,
          titleKey: 'diag.issue.ram.title',
          whyKey: 'diag.issue.ram.why',
          impactKey: 'diag.issue.ram.impact',
          fixKey: 'diag.issue.ram.fix',
          vars: { server: srv.name, host: host.name, used: m.ramPeakGb ?? 0.8, alloc: srv.allocatedRamGb, pct: srvRamPct },
          recommendedAction: buildPartRecommendation(host, 'ram', diff.costFactor),
          secondaryAction: { targetPanel: 'minecraft', serverId: srv.id, sub: 'mods' }
        });
      }

      if (srvPing >= 85 || networkPct >= 75) {
        issues.push({
          id: `srv_net:${srv.id}`,
          severity: (srvPing >= 120 || networkPct >= 90) ? 'critical' : 'warn',
          category: 'network',
          hostId: host.id,
          hostName: host.name,
          serverId: srv.id,
          serverName: srv.name,
          metricPct: Math.max(networkPct, Math.min(100, Math.round((srvPing / 150) * 100))),
          metricText: `${srvPing} ms · ${quantize(estMbps, 1)}/${netCapMbps} Mbps`,
          titleKey: 'diag.issue.network.title',
          whyKey: 'diag.issue.network.why',
          impactKey: 'diag.issue.network.impact',
          fixKey: 'diag.issue.network.fix',
          vars: { server: srv.name, host: host.name, ping: srvPing, mbps: netCapMbps },
          recommendedAction: buildPartRecommendation(host, 'network', diff.costFactor)
        });
      }

      if (srvDenied > 0) {
        issues.push({
          id: `srv_slots:${srv.id}`,
          severity: srvDenied >= 10 ? 'critical' : 'warn',
          category: 'slots',
          hostId: host.id,
          hostName: host.name,
          serverId: srv.id,
          serverName: srv.name,
          metricPct: 100,
          metricText: `${srvDenied} denied`,
          titleKey: 'diag.issue.slots.title',
          whyKey: 'diag.issue.slots.why',
          impactKey: 'diag.issue.slots.impact',
          fixKey: 'diag.issue.slots.fix',
          vars: { server: srv.name, denied: srvDenied, max: srv.settings?.maxPlayers ?? 24 },
          recommendedAction: { targetPanel: 'minecraft', serverId: srv.id, sub: 'worlds' }
        });
      }
    }

    // Host-level physical RAM pressure (e.g., multiple running worlds sharing host RAM)
    if (!hasServerRamIssue && ramHostPct >= 75 && runningServers.length > 0) {
      issues.push({
        id: `host_ram:${host.id}`,
        severity: ramHostPct >= 90 ? 'critical' : 'warn',
        category: 'ram',
        hostId: host.id,
        hostName: host.name,
        serverId: runningServers[0]?.id,
        serverName: runningServers[0]?.name || host.name,
        metricPct: ramHostPct,
        metricText: `${ramPeakUsedGb} / ${ramCapGb} GB (${ramHostPct}%)`,
        titleKey: 'diag.issue.ram.title',
        whyKey: 'diag.issue.ram.why',
        impactKey: 'diag.issue.ram.impact',
        fixKey: 'diag.issue.ram.fix',
        vars: { server: host.name, host: host.name, used: ramPeakUsedGb, alloc: ramCapGb, pct: ramHostPct },
        recommendedAction: buildPartRecommendation(host, 'ram', diff.costFactor)
      });
    }
  }

  // Debt / Arrears diagnostic alert
  const arrears = state?.liabilities?.arrearsCents || 0;
  if (arrears > 0) {
    issues.push({
      id: 'finance_arrears',
      severity: 'critical',
      category: 'debt',
      metricPct: 100,
      metricText: `$${(arrears / 100).toFixed(0)}`,
      titleKey: 'diag.issue.debt.title',
      whyKey: 'diag.issue.debt.why',
      impactKey: 'diag.issue.debt.impact',
      fixKey: 'diag.issue.debt.fix',
      vars: { amount: (arrears / 100).toFixed(0) },
      recommendedAction: { targetPanel: 'finance' }
    });
  }

  // Sort: critical first, then highest utilization/pressure first
  issues.sort((a, b) => {
    const sevDiff = (b.severity === 'critical' ? 2 : 1) - (a.severity === 'critical' ? 2 : 1);
    if (sevDiff !== 0) return sevDiff;
    return (b.metricPct || 0) - (a.metricPct || 0);
  });

  return {
    hosts: hostReports,
    servers: serverReports,
    issues,
    hasCritical: issues.some((i) => i.severity === 'critical'),
    hasIssues: issues.length > 0,
    topIssue: issues[0] || null
  };
}
