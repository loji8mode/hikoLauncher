/**
 * Dynamic Status Color & Readable Condition Classifier (v0.3.0 Section 1).
 *
 * Replaces arbitrary decorative HUD colors with meaningful semantic states:
 * - 'good'    (green)  — healthy / positive
 * - 'warn'    (amber)  — moderate / caution / neutral-zero change
 * - 'danger'  (red)    — critical / bad / negative
 * - 'neutral' (slate)  — purely informational (Week, Score, normal 0 AP spent)
 */

import { getCompanyActiveMembers } from './state.js';
import { computeFinancialBreakdown } from './finance.js';
import { computeDiagnostics } from './diagnostics.js';
import { computeRecurringCostBreakdown } from './simulation.js';

export function getUtilizationTone(pct) {
  const n = Number(pct) || 0;
  if (n >= 90) return 'danger';
  if (n >= 70) return 'warn';
  return 'good';
}

const TONE_RANK = { neutral: 0, good: 1, warn: 2, danger: 3 };

function maxTone(a, b) {
  if (!b) return a;
  if (!a) return b;
  return (TONE_RANK[b] || 0) > (TONE_RANK[a] || 0) ? b : a;
}

function severityToTone(sev) {
  if (sev === 'critical') return 'danger';
  if (sev === 'warn') return 'warn';
  return null;
}

function utilizationLabelKey(tone) {
  if (tone === 'danger') return 'hwStatus.overloaded';
  if (tone === 'warn') return 'hwStatus.moderateLoad';
  if (tone === 'good') return 'hwStatus.healthy';
  return 'hwStatus.notApplicable';
}

/**
 * Evaluates per-component hardware utilization & diagnostic status for a specific physical host.
 * Strictly reuses `computeDiagnostics(state)` and `getUtilizationTone(pct)` so warnings, colors,
 * and explanations match the main dashboard diagnostics 100%.
 *
 * Components without a meaningful server utilization percentage (GPU, UPS) never invent fake %
 * and instead report neutral or their existing diagnostic severity.
 */
export function evaluateHostHardwareStatuses(state, hostId, diagnostics = null) {
  const diag = diagnostics || computeDiagnostics(state);
  const hr = diag.hosts.find((h) => h.hostId === hostId) || diag.hosts[0];
  if (!hr) {
    return { hostId: null, diagnostics: diag, condition: null, parts: {} };
  }

  const hostIssues = diag.issues.filter((i) => i.hostId === hr.hostId);
  const hostServers = diag.servers.filter((s) => s.hostId === hr.hostId && s.status === 'running');
  const findTopIssue = (category) => hostIssues.find((i) => i.category === category) || null;

  // Hardware Condition (host-level wear / failure)
  const conditionIssue = findTopIssue('condition');
  const condTone = hr.status === 'failed' || hr.conditionPct < 50
    ? 'danger'
    : hr.conditionPct < 75
      ? 'warn'
      : 'good';
  const condLabelKey = hr.status === 'failed'
    ? 'hwStatus.failed'
    : hr.conditionPct < 50
      ? 'hwStatus.criticalWear'
      : hr.conditionPct < 75
        ? 'hwStatus.worn'
        : 'hwStatus.healthy';

  const condition = {
    hasUtilization: true,
    pct: hr.conditionPct,
    tone: condTone,
    icon: condTone === 'danger' ? '⚠' : condTone === 'warn' ? '!' : '✓',
    labelKey: condLabelKey,
    status: hr.status,
    reasonIssue: conditionIssue
  };

  // Helper to build a metered component status directly from diagnostics telemetry
  const buildMetered = (partId, pct, exactPct, category, detail) => {
    const issue = findTopIssue(category);
    const tone = maxTone(getUtilizationTone(pct), severityToTone(issue?.severity));
    const exact = Number.isFinite(Number(exactPct)) ? Number(exactPct) : Number(pct) || 0;
    return {
      partId,
      hasUtilization: true,
      utilizationPct: pct,
      barPct: Math.min(100, Math.max(0, exact)),
      tone,
      icon: tone === 'danger' ? '⚠' : tone === 'warn' ? '!' : '✓',
      labelKey: utilizationLabelKey(tone),
      detail,
      reasonIssue: issue
    };
  };

  // Host RAM card displays host used / host capacity, so its utilization % and progress bar
  // must match exact hr.ramPct / hr.ramExactPct (usedGb / capGb). Any per-world heap diagnostic
  // issue is still surfaced via reasonIssue & semantic tone without distorting host RAM %.
  const parts = {
    cpu: buildMetered('cpu', hr.cpuPct, hr.cpuExactPct, 'cpu', {
      type: 'cpu', tps: hr.minTps, mspt: hr.peakMspt, activeWorlds: hostServers.length
    }),
    ram: buildMetered('ram', hr.ramPct, hr.ramExactPct, 'ram', {
      type: 'ram', usedGb: hr.ramUsedGb, capGb: hr.ramCapGb
    }),
    storage: buildMetered('storage', hr.storagePct, hr.storageExactPct, 'storage', {
      type: 'storage', usedGb: hr.storageUsedGb, capGb: hr.storageCapGb
    }),
    network: buildMetered('network', hr.networkPct, hr.networkExactPct, 'network', {
      type: 'network', estMbps: hr.estMbps, capMbps: hr.netCapMbps, pingMs: hr.maxPingMs, activeWorlds: hostServers.length
    }),
    cooling: buildMetered('cooling', hr.coolingPct, hr.coolingExactPct, 'cooling', {
      type: 'cooling', drawW: hr.powerDrawW, capW: hr.coolingCapW
    }),
    power: buildMetered('power', hr.powerPct, hr.powerExactPct, 'power', {
      type: 'power', drawW: hr.powerDrawW, capW: hr.powerCapW
    }),
    // GPU does not affect ordinary Minecraft server TPS — no fabricated utilization percentage!
    gpu: {
      partId: 'gpu',
      hasUtilization: false,
      utilizationPct: null,
      barPct: null,
      tone: 'neutral',
      icon: '•',
      labelKey: 'hwStatus.notApplicable',
      detail: { type: 'none' },
      reasonIssue: null
    },
    // UPS protects against outages & hardware wear — reflects diagnostic condition severity without fake load %
    ups: {
      partId: 'ups',
      hasUtilization: false,
      utilizationPct: null,
      barPct: null,
      tone: conditionIssue ? severityToTone(conditionIssue.severity) : 'neutral',
      icon: conditionIssue ? (conditionIssue.severity === 'critical' ? '⚠' : '!') : '•',
      labelKey: conditionIssue
        ? (conditionIssue.severity === 'critical' ? 'hwStatus.criticalWear' : 'hwStatus.worn')
        : 'hwStatus.standby',
      detail: { type: 'none' },
      reasonIssue: conditionIssue
    }
  };

  return {
    hostId: hr.hostId,
    hostReport: hr,
    diagnostics: diag,
    condition,
    parts,
    activeIssueCount: hostIssues.length
  };
}

export function getPopularityStatus(popularity) {
  const p = Number(popularity) || 0;
  if (p >= 70) return { tone: 'good', icon: '▲', labelKey: 'status.good' };
  if (p >= 40) return { tone: 'warn', icon: '●', labelKey: 'status.moderate' };
  return { tone: 'danger', icon: '▼', labelKey: 'status.low' };
}

export function getStabilityStatus(stability) {
  const s = Number(stability) || 0;
  if (s >= 90) return { tone: 'good', icon: '✓', labelKey: 'status.stable' };
  if (s >= 70) return { tone: 'warn', icon: '!', labelKey: 'status.degraded' };
  return { tone: 'danger', icon: '⚠', labelKey: 'status.critical' };
}

export function getBurnoutStatus(burnout) {
  const b = Number(burnout) || 0;
  if (b <= 29) return { tone: 'good', icon: '✓', labelKey: 'status.fresh' };
  if (b <= 59) return { tone: 'warn', icon: '!', labelKey: 'status.tired' };
  return { tone: 'danger', icon: '⚠', labelKey: 'status.overworked' };
}

export function getBalanceChangeStatus(changeCents) {
  const c = Math.round(Number(changeCents) || 0);
  if (c > 0) return { tone: 'good', icon: '▲', labelKey: 'status.positive' };
  if (c === 0) return { tone: 'warn', icon: '•', labelKey: 'status.flat' };
  return { tone: 'danger', icon: '▼', labelKey: 'status.negative' };
}

/**
 * Financial health relative to upcoming mandatory weekly expenses, reserves & outstanding debt
 * (never arbitrary fixed cash constants across difficulties!).
 */
export function getCashHealthStatus(cashCents, upcomingRecurringCents, arrearsCents) {
  const cash = Number(cashCents) || 0;
  const expenses = Math.max(100, Number(upcomingRecurringCents) || 100);
  const debt = Number(arrearsCents) || 0;

  if (debt > 0) {
    return { tone: 'danger', icon: '⚠', labelKey: 'status.inDebt' };
  }
  if (cash < expenses) {
    return { tone: 'danger', icon: '⚠', labelKey: 'status.criticalReserve' };
  }
  if (cash < expenses * 2.5) {
    return { tone: 'warn', icon: '!', labelKey: 'status.tightReserve' };
  }
  return { tone: 'good', icon: '✓', labelKey: 'status.healthyReserve' };
}

/**
 * Player count health considers BOTH growth/activity AND whether servers are overloaded!
 * A high player count must NOT be marked green if it is overloading infrastructure.
 */
export function getPlayersStatus(state, diagnostics) {
  const active = getCompanyActiveMembers(state);
  const lastRep = state?.reports?.[state.reports.length - 1];
  const stability = state?.company?.stability ?? 95;
  const serverOverload = (diagnostics?.issues || []).some((i) =>
    ['cpu', 'ram', 'network', 'slots'].includes(i.category)
  );
  const serverCritical = (diagnostics?.issues || []).some((i) =>
    i.severity === 'critical' && ['cpu', 'ram', 'network', 'slots'].includes(i.category)
  );

  if (serverCritical || stability < 70) {
    return { tone: 'danger', icon: '⚠', labelKey: 'status.overloaded' };
  }
  if (serverOverload) {
    return { tone: 'warn', icon: '!', labelKey: 'status.strained' };
  }
  if (lastRep && lastRep.netMemberGrowth < 0) {
    return { tone: 'warn', icon: '▼', labelKey: 'status.shrinking' };
  }
  if (active > 0) {
    return { tone: 'good', icon: '▲', labelKey: 'status.growing' };
  }
  return { tone: 'neutral', icon: '•', labelKey: 'status.neutral' };
}

/**
 * Action points: zero remaining AP is normal after finishing weekly actions, NOT a critical error.
 */
export function getActionPointsStatus(remaining, max) {
  if ((remaining ?? 0) <= 0) {
    return { tone: 'neutral', icon: '✓', labelKey: 'status.apDone' };
  }
  if (remaining <= 1 && max >= 3) {
    return { tone: 'warn', icon: '•', labelKey: 'status.apLow' };
  }
  return { tone: 'good', icon: '⚡', labelKey: 'status.apReady' };
}

export function evaluateHudStatuses(state, actorId = 'admin_1') {
  const admin = state.admins?.find((a) => a.id === actorId) || state.admins?.[0] || { burnout: 0, actionPoints: 0, maxActionPoints: 5 };
  const recurring = computeRecurringCostBreakdown(state);
  const fin = computeFinancialBreakdown(state, recurring);
  const diag = computeDiagnostics(state);

  return {
    week: { tone: 'neutral', icon: '', labelKey: null },
    money: getCashHealthStatus(state.treasuryCents, recurring.totalCents, state.liabilities?.arrearsCents || 0),
    members: getPlayersStatus(state, diag),
    balanceChange: getBalanceChangeStatus(fin.actualBalanceChangeCents),
    popularity: getPopularityStatus(state.company?.popularity ?? 56),
    stability: getStabilityStatus(state.company?.stability ?? 95),
    burnout: getBurnoutStatus(admin.burnout ?? 0),
    ap: getActionPointsStatus(admin.actionPoints ?? 0, admin.maxActionPoints ?? 5),
    score: { tone: 'neutral', icon: '', labelKey: null },
    finance: fin,
    diagnostics: diag,
    recurring
  };
}
