/**
 * Hiko Server Tycoon v0.3.0 — Permanent Pure Planning Actions, AP System,
 * Automatic 0-AP Media Team Delegation + Weekly Capacity, Depreciated Hardware Resale,
 * Random Event Decisions, Simplified 3-Role Team, Batch Mods, Exact Ledger & Co-op Sync.
 */

import {
  DIFFICULTIES,
  ACTION_POINTS,
  HARDWARE_PARTS,
  HARDWARE_DEPRECIATION,
  REQUIRED_PART_IDS,
  MAX_PART_TIER,
  getPartUpgradeCostCents,
  getNewHostCostCents,
  getMediaTeamWeeklyCapacity,
  SUPERTECHS,
  GAME_VERSIONS,
  SERVER_LOADERS,
  SERVER_STYLES,
  PROMOTION_OPTIONS,
  STAFF_ROLES,
  EVENT_CATEGORIES,
  EVENT_COOLDOWN_DAYS,
  BURNOUT_THRESHOLDS,
  MAX_HOSTS_FOR_SUPERTECH_GATE,
  HISTORY_LIMITS
} from './config.js';
import {
  cloneState,
  clampMoneyCents,
  clampNum,
  sanitizeDisplayName,
  createHostEntity,
  createLogicalServerEntity,
  isHostMaxed,
  getAvailableCashCents,
  allocateNextId
} from './state.js';
import { recordLedgerDelta } from './finance.js';
import { recalculateLiveMetrics } from './live-metrics.js';
import { createSubstream } from './prng.js';
import { evaluateCustomEvent, evaluateMediaIdea } from './heuristic.js';
import { planModBatchInstall, isModCompatibleWithServer } from './mods.js';
import { RANDOM_EVENTS_BY_ID } from './events-catalog.js';

export function getHostRamCapacityGb(host) {
  return HARDWARE_PARTS.ram.tiers[host.parts.ram]?.gb || 2;
}

export function getHostStorageCapacityGb(host, state) {
  const base = HARDWARE_PARTS.storage.tiers[host.parts.storage]?.gb || 20;
  const dimLvl = state?.research?.supertechLevels?.dimensional_storage || 0;
  const mult = dimLvl > 0 ? 1 + 4 * Math.log2(1 + dimLvl) : 1;
  return Math.round(base * mult);
}

export function getHostPowerDrawWatts(host) {
  let w = 25;
  for (const partId of ['cpu', 'ram', 'gpu', 'storage', 'network', 'cooling']) {
    w += HARDWARE_PARTS[partId].tiers[host.parts[partId] || 0]?.watts || 0;
  }
  return w;
}

export function getHostPowerCapacityWatts(host) {
  return HARDWARE_PARTS.power.tiers[host.parts.power]?.capacityWatts || 350;
}

export function getHostAllocatedRamGb(state, hostId, excludeServerId = null) {
  return (state.logicalServers || [])
    .filter((s) => s.hostId === hostId && s.status !== 'archived' && s.id !== excludeServerId)
    .reduce((acc, s) => acc + (s.status === 'running' ? s.allocatedRamGb : s.allocatedRamGb * 0.15), 0);
}

export function getHostUsedDiskGb(state, hostId, excludeServerId = null) {
  return (state.logicalServers || [])
    .filter((s) => s.hostId === hostId && s.id !== excludeServerId)
    .reduce((acc, s) => acc + (s.world?.sizeGb || 0.5) + (s.world?.backupSizeGb || 0), 0);
}

export function canBuyNewHost(state) {
  if (state.research?.supertechUnlocked) return { ok: true, reason: 'supertech_unlocked' };
  const allMaxed = (state.hosts || []).every(isHostMaxed);
  if (!allMaxed) {
    const unmaxed = (state.hosts || []).filter((h) => !isHostMaxed(h)).map((h) => h.name);
    return {
      ok: false,
      unmaxedHosts: unmaxed,
      reason: `Fully upgrade all 8 parts (Tier ${MAX_PART_TIER}) on existing hosts first: ${unmaxed.slice(0, 2).join(', ')}.`
    };
  }
  return { ok: true, reason: 'all_maxed' };
}

/**
 * Exact depreciated used-hardware resale calculation (v0.3.0 Section 10):
 * - Maximum immediate resale: 65% of actual original paid price
 * - Depreciation: -2 percentage points per completed week of ownership
 * - Floor: 25% of original paid price
 * - Multiplied by host condition factor (0.10 .. 1.00)
 */
export function computeDepreciatedResaleCents(purchasePriceCents, purchasedWeek, currentWeek, hostCondition = 100) {
  const price = Math.max(0, Math.round(Number(purchasePriceCents) || 0));
  if (price <= 0) return 0;
  const weeksOwned = Math.max(0, (Number(currentWeek) || 1) - (Number(purchasedWeek) || 1));
  const ageFactor = clampNum(
    HARDWARE_DEPRECIATION.maxFactor - HARDWARE_DEPRECIATION.weeklyDrop * weeksOwned,
    HARDWARE_DEPRECIATION.minFactor,
    HARDWARE_DEPRECIATION.maxFactor
  );
  const condFactor = clampNum((hostCondition ?? 100) / 100, 0.10, 1.0);
  return Math.round((price * ageFactor * condFactor) / 100) * 100;
}

export function getPartPurchaseRecord(host, partId, tier, costFactor = 1.0) {
  const hist = host?.partHistory?.[partId];
  if (Array.isArray(hist)) {
    for (let i = hist.length - 1; i >= 0; i--) {
      if (hist[i] && hist[i].tier === tier) return hist[i];
    }
  }
  return {
    tier,
    priceCents: getPartUpgradeCostCents(partId, tier, costFactor),
    week: host?.purchasedWeek || host?.createdWeek || 1
  };
}

export function getPartDowngradeRefundCents(host, partId, currentWeek = 1, costFactor = 1.0) {
  const curTier = host?.parts?.[partId] || 0;
  if (curTier <= 0) return 0;
  const rec = getPartPurchaseRecord(host, partId, curTier, costFactor);
  return computeDepreciatedResaleCents(rec.priceCents, rec.week, currentWeek, host.condition ?? 100);
}

export function getHostResaleValueCents(host, currentWeek = 1, costFactor = 1.0) {
  const basePrice = Number.isInteger(host.basePurchasePriceCents)
    ? host.basePurchasePriceCents
    : Math.round((200000 * costFactor) / 100) * 100;
  let total = computeDepreciatedResaleCents(
    basePrice,
    host.purchasedWeek || host.createdWeek || 1,
    currentWeek,
    host.condition ?? 100
  );
  for (const partId of REQUIRED_PART_IDS) {
    const curTier = host.parts?.[partId] || 0;
    for (let t = 1; t <= curTier; t++) {
      const rec = getPartPurchaseRecord(host, partId, t, costFactor);
      total += computeDepreciatedResaleCents(rec.priceCents, rec.week, currentWeek, host.condition ?? 100);
    }
  }
  return total;
}

export function getMediaProductionStatus(state) {
  const mediaTeam = (state?.staff || []).find((s) => s.role === 'media_team');
  if (!mediaTeam) {
    return { hasMediaTeam: false, level: 0, capacity: 0, used: 0, remaining: 0 };
  }
  const capacity = getMediaTeamWeeklyCapacity(mediaTeam.level);
  const used = Math.max(0, Math.floor(Number(state.mediaProductionUsedThisWeek) || 0));
  return {
    hasMediaTeam: true,
    level: mediaTeam.level,
    capacity,
    used,
    remaining: Math.max(0, capacity - used)
  };
}

/**
 * Checks whether the given admin can still afford at least one eligible AP-consuming action
 * this week without selling equipment, dismissing employees, or grinding free burnout tasks.
 *
 * v0.3.2 Rule:
 * - Zero available money (availCash <= 0) -> returns false (allow advancing with unused AP).
 * - Some money, but cannot afford any remaining eligible paid AP action -> returns false.
 * - Never counts hardware sales or employee dismissals (0 AP) or forces free burnout grinding.
 */
export function hasAnySpendableApAction(state, admin) {
  if (!state || !admin || (admin.actionPoints ?? 0) <= 0) return false;
  const availCash = getAvailableCashCents(state);
  if (availCash <= 0) return false;

  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  const canBurnout = (admin.burnout ?? 0) < BURNOUT_THRESHOLDS.blocked;
  const isCoop = state.mode === 'local_coop' || state.mode === 'online_coop';
  const isDirectAllowed = (action, cost) => !isCoop || !checkCoopRoleAndShared(state, action, admin, cost).needsProposal;

  // 1. Any affordable 1-AP hardware upgrade fitting PSU cap (Solo or Tech Director)
  if (admin.role === 'both' || admin.role === 'infra') {
    for (const h of state.hosts || []) {
      const psuCap = getHostPowerCapacityWatts(h);
      const curDraw = getHostPowerDrawWatts(h);
      for (const p of REQUIRED_PART_IDS) {
        const cur = h.parts?.[p] || 0;
        if (cur >= MAX_PART_TIER) continue;
        const cost = getPartUpgradeCostCents(p, cur + 1, diff.costFactor);
        if (availCash < cost) continue;
        if (!isDirectAllowed({ type: 'upgrade_part', hostId: h.id, partId: p }, cost)) continue;
        if (p !== 'power' && p !== 'ups') {
          const curW = HARDWARE_PARTS[p].tiers[cur]?.watts || 0;
          const nextW = HARDWARE_PARTS[p].tiers[cur + 1]?.watts || 0;
          if (curDraw - curW + nextW > psuCap * 1.15) continue;
        }
        return true;
      }
    }

    // 2. Affordable new physical host when progression gate is satisfied
    if (canBuyNewHost(state).ok) {
      const nextHostIdx = (state.hosts || []).length;
      const hostCost = getNewHostCostCents(nextHostIdx, diff.costFactor);
      if (availCash >= hostCost && isDirectAllowed({ type: 'buy_host' }, hostCost)) {
        return true;
      }
    }

    // 3. Affordable Supertechnology upgrade when lab is unlocked
    if (state.research?.supertechUnlocked) {
      for (const def of Object.values(SUPERTECHS)) {
        const curLv = state.research.supertechLevels?.[def.id] || 0;
        if (curLv >= def.maxLevel) continue;
        if (def.prereq && (state.research.supertechLevels?.[def.prereq] || 0) < 1) continue;
        const { moneyCents } = getSupertechUpgradeCost(def.id, curLv, diff.costFactor);
        if (availCash >= moneyCents && isDirectAllowed({ type: 'unlock_supertech', techId: def.id }, moneyCents)) {
          return true;
        }
      }
    }
  }

  // 4. Any affordable paid promotion option (Solo or Community Director)
  if (admin.role === 'both' || admin.role === 'community') {
    const hasMedia = (state.staff || []).some((s) => s.role === 'media_team');
    for (const opt of Object.values(PROMOTION_OPTIONS)) {
      if (opt.canDelegate && hasMedia) continue; // 0-AP delegated to Media Team
      const cost = Math.round(opt.costCents * diff.costFactor);
      if (cost <= 0) continue; // Do not force free burnout-grinding posts when financially exhausted
      if (opt.apCost <= (admin.actionPoints ?? 0) && availCash >= cost && isDirectAllowed({ type: 'launch_promotion', optionId: opt.id }, cost)) {
        if (opt.burnoutCost <= 0 || canBurnout) return true;
      }
    }
  }

  // 5. Any affordable 1-AP employee hire/upgrade (Solo or directly allowed in co-op)
  for (const role of Object.values(STAFF_ROLES)) {
    if (admin.role !== 'both' && role.dept !== admin.role) continue;
    const hired = (state.staff || []).find((s) => s.role === role.id);
    const hireCost = Math.round(role.hireCostCents * diff.costFactor);
    if (!hired && availCash >= hireCost && isDirectAllowed({ type: 'hire_employee', role: role.id }, hireCost)) return true;
    const upgCost = hired ? getEmployeeUpgradeCostCents(role.id, hired.level, diff.costFactor) : 0;
    if (hired && hired.level < role.maxLevel && availCash >= upgCost && isDirectAllowed({ type: 'upgrade_employee', role: role.id }, upgCost)) return true;
  }

  return false;
}

/**
 * Enforces Next Week readiness rule (v0.3.2):
 * - Always requires resolving any active pending random event before advancing.
 * - Requires spending remaining AP ONLY when the player can actually afford eligible AP actions.
 * - If the player has $0 available cash or cannot afford any remaining eligible AP action,
 *   unused AP can be skipped (and expires normally on week transition).
 */
export function canAdvanceWeek(state, actorId = null) {
  if (!state) {
    return {
      ok: false, reason: 'invalid', reasons: ['invalid'],
      unresolvedEvent: false, unusedAp: 0, ap: 0, skippedAp: 0, apSkipped: false, skipReason: null
    };
  }
  if (state.challengeCompleted) {
    return {
      ok: true, reason: null, reasons: [],
      unresolvedEvent: false, unusedAp: 0, ap: 0, skippedAp: 0, apSkipped: false, skipReason: null
    };
  }

  const unresolvedEvent = Boolean(state.activeRandomEvent && !state.activeRandomEvent.resolved);
  const availCash = getAvailableCashCents(state);
  const targetAdmins = actorId
    ? (state.admins || []).filter((a) => a.id === actorId)
    : (state.admins || []);

  let unusedAp = 0;
  let skippedAp = 0;
  for (const a of targetAdmins) {
    const rem = a.actionPoints ?? 0;
    if (rem <= 0) continue;
    if (hasAnySpendableApAction(state, a)) {
      unusedAp += rem;
    } else {
      skippedAp += rem;
    }
  }

  const reasons = [];
  if (unresolvedEvent) reasons.push('unresolved_event');
  if (unusedAp > 0) reasons.push('unused_ap');

  const reason = unresolvedEvent && unusedAp > 0 ? 'both' : unresolvedEvent ? 'event' : unusedAp > 0 ? 'ap' : null;
  const errorCode = reason === 'both' ? 'err.nextWeekBoth' : reason === 'event' ? 'err.nextWeekEvent' : reason === 'ap' ? 'err.nextWeekAp' : null;
  const errorVars = unusedAp > 0 ? { ap: unusedAp } : null;
  const apSkipped = skippedAp > 0 && unusedAp === 0;
  const skipReason = apSkipped ? (availCash <= 0 ? 'no_money' : 'cannot_afford') : null;

  return {
    ok: reasons.length === 0,
    reason,
    reasons,
    unresolvedEvent,
    unusedAp,
    ap: unusedAp,
    skippedAp,
    apSkipped,
    skipReason,
    errorCode,
    errorVars
  };
}

export function getSupertechUpgradeCost(techId, currentLevel, costFactor = 1.0) {
  const def = SUPERTECHS[techId];
  if (!def) return { moneyCents: 0 };
  const scale = Math.pow(def.costScale, currentLevel);
  return {
    moneyCents: Math.round((def.baseCostCents * scale * costFactor) / 100) * 100
  };
}

export function getEmployeeUpgradeCostCents(roleId, currentLevel, costFactor = 1.0) {
  const def = STAFF_ROLES[roleId];
  if (!def) return 0;
  return Math.round((def.hireCostCents * 1.45 * Math.pow(1.65, currentLevel - 1) * costFactor) / 100) * 100;
}

export function getEmployeeWeeklySalaryCents(roleId, level, salaryFactor = 1.0) {
  const def = STAFF_ROLES[roleId];
  if (!def) return 0;
  return Math.round((def.weeklySalaryCents * Math.pow(1.32, level - 1) * salaryFactor) / 100) * 100;
}

/** Pick the best physical host automatically when creating a new Minecraft server */
export function pickBestHostForNewServer(state, requestedRamGb = 1.5) {
  let best = null;
  let bestFreeRam = -1;
  for (const h of state.hosts || []) {
    if (h.status === 'failed') continue;
    const freeRam = getHostRamCapacityGb(h) - getHostAllocatedRamGb(state, h.id);
    const freeDisk = getHostStorageCapacityGb(h, state) - getHostUsedDiskGb(state, h.id);
    if (freeRam >= 0.5 && freeDisk >= 1.5 && freeRam > bestFreeRam) {
      bestFreeRam = freeRam;
      best = { host: h, allocatedRamGb: Number(Math.min(requestedRamGb, Math.max(0.5, freeRam * 0.65)).toFixed(1)) };
    }
  }
  return best;
}

// Co-op role routing
const INFRA_ACTIONS = new Set([
  'upgrade_part', 'downgrade_part', 'repair_host', 'toggle_host', 'buy_host', 'sell_host',
  'research_supertech', 'create_server', 'toggle_server', 'delete_server', 'change_server_loader',
  'install_mods_batch', 'remove_mod', 'optimize_server'
]);
const COMMUNITY_ACTIONS = new Set([
  'schedule_event', 'launch_promotion', 'cancel_marketing'
]);
const ALWAYS_SHARED_ACTIONS = new Set([
  'buy_host', 'sell_host', 'delete_server', 'swap_roles', 'abandon_ranked'
]);

function checkCoopRoleAndShared(state, action, actor, estCostCents) {
  if (state.mode === 'solo' || actor.role === 'both') return { needsProposal: false };
  if (['decide_proposal', 'set_ready', 'set_active_actor', 'respond_random_event', 'continue_as_sandbox'].includes(action.type)) {
    return { needsProposal: false };
  }
  const avail = getAvailableCashCents(state);
  const spendCap = Math.floor((Math.max(0, avail) * (state.company?.spendCapPercent || 30)) / 100);
  const isMajorSpend = estCostCents > 0 && avail > 0 && estCostCents > spendCap && estCostCents >= 40000;

  if (ALWAYS_SHARED_ACTIONS.has(action.type) || isMajorSpend) {
    return { needsProposal: true, reason: isMajorSpend ? 'major_spend' : 'shared_decision' };
  }
  if (INFRA_ACTIONS.has(action.type) && actor.role !== 'infra') return { needsProposal: true, reason: 'outside_role' };
  if (COMMUNITY_ACTIONS.has(action.type) && actor.role !== 'community') return { needsProposal: true, reason: 'outside_role' };
  if ((action.type === 'hire_employee' || action.type === 'upgrade_employee') && STAFF_ROLES[action.role]?.dept !== actor.role) {
    return { needsProposal: true, reason: 'outside_role' };
  }
  return { needsProposal: false };
}

function estimateActionCostCents(state, action, catalogById) {
  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  switch (action.type) {
    case 'upgrade_part': {
      const h = state.hosts.find((x) => x.id === action.hostId);
      return h ? getPartUpgradeCostCents(action.partId, (h.parts[action.partId] || 0) + 1, diff.costFactor) : 0;
    }
    case 'buy_host':
      return getNewHostCostCents(state.hosts.length, diff.costFactor);
    case 'research_supertech':
      return getSupertechUpgradeCost(action.techId, state.research?.supertechLevels?.[action.techId] || 0, diff.costFactor).moneyCents;
    case 'launch_promotion':
      return Math.round((PROMOTION_OPTIONS[action.optionId]?.costCents || 0) * diff.costFactor);
    case 'install_mods_batch': {
      const srv = state.logicalServers.find((s) => s.id === action.serverId);
      if (!srv || !catalogById) return 0;
      return planModBatchInstall({ server: srv, modIds: action.modIds, catalogById }).totalCostCents;
    }
    case 'hire_employee':
      return Math.round((STAFF_ROLES[action.role]?.hireCostCents || 0) * diff.costFactor);
    case 'upgrade_employee': {
      const st = state.staff.find((x) => x.role === action.role);
      return st ? getEmployeeUpgradeCostCents(action.role, st.level, diff.costFactor) : 0;
    }
    case 'schedule_event':
      return clampMoneyCents(action.budgetCents || 0);
    default:
      return 0;
  }
}

function spendActionPoints(admin, apCost) {
  if (apCost <= 0) return { ok: true };
  if ((admin.actionPoints ?? 0) < apCost) {
    return {
      ok: false,
      errorCode: 'err.notEnoughAp',
      errorVars: { need: apCost, have: admin.actionPoints ?? 0 },
      error: `Not enough Action Points (need ${apCost} AP, have ${admin.actionPoints ?? 0} AP). Advance to Next Week to refresh AP.`
    };
  }
  admin.actionPoints -= apCost;
  return { ok: true };
}

function chargeBurnout(admin, baseCost, diff, sourceLabel) {
  if (baseCost <= 0) return { ok: true };
  if (admin.burnout >= BURNOUT_THRESHOLDS.blocked) {
    return {
      ok: false,
      errorCode: 'err.maxBurnout',
      errorVars: { name: admin.name },
      error: `${admin.name} is at 100/100 burnout! Demanding personal tasks are locked until Next Week recovery. You can still manage finances, delegate work, buy upgrades, sell hardware, respond to events, or advance the week.`
    };
  }
  const gain = Math.max(1, Math.round(baseCost * diff.burnoutGainFactor));
  admin.burnout = clampNum(admin.burnout + gain, 0, 100);
  admin.recentBurnoutSources = [
    ...(admin.recentBurnoutSources || []).slice(-5),
    { source: sourceLabel, amount: gain }
  ];
  return { ok: true, gain };
}

function resetReadyFlags(state) {
  for (const a of state.admins || []) a.ready = false;
}

/**
 * Pure deterministic action executor (never mutates inputState).
 * All committed actions are permanent — zero undo, zero free rollback, zero free-money grants.
 */
export function applyAction(inputState, action, actorId = 'admin_1', context = {}) {
  if (!inputState || !action || typeof action.type !== 'string') {
    return { ok: false, errorCode: 'err.invalidAction', error: 'Invalid action payload.', state: inputState };
  }

  // Permanently removed actions (v0.3.0 Sections 3 & 9)
  if (action.type === 'undo_last_action' || action.type === 'cancel_event') {
    return {
      ok: false,
      errorCode: 'err.permanentDecision',
      error: 'Committed gameplay decisions are permanent and cannot be undone.',
      state: inputState
    };
  }
  if (action.type === 'claim_recovery_grant') {
    return {
      ok: false,
      errorCode: 'err.grantRemoved',
      error: 'Financial recovery grants have been removed. Manage expenses, trim staff, or sell hardware to recover.',
      state: inputState
    };
  }

  const catalogById = context.catalogById || new Map();
  const bypassProposal = Boolean(context.bypassProposal);

  const state = cloneState(inputState);
  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  const actor = state.admins.find((a) => a.id === actorId) || state.admins[0];
  if (!actor) return { ok: false, errorCode: 'err.unknownActor', error: 'Unknown actor.', state: inputState };

  // Continue a finished Challenge as endless Sandbox (never modifies frozen Challenge score!)
  if (action.type === 'continue_as_sandbox') {
    if (!state.challengeCompleted) {
      return { ok: false, errorCode: 'err.challengeNotDone', error: 'Challenge is not completed yet.', state: inputState };
    }
    state.gameMode = 'sandbox';
    state.challengeCompleted = false;
    state.rankedStatus = 'unranked';
    state.seasonId = null;
    state.revision += 1;
    return { ok: true, state };
  }

  if (state.challengeCompleted) {
    return { ok: false, errorCode: 'err.challengeComplete', error: 'Challenge complete! Start a new Challenge or Continue as Endless Sandbox.', state: inputState };
  }

  if (action.type === 'set_active_actor') {
    if (state.mode !== 'local_coop') return { ok: false, errorCode: 'err.localCoopOnly', error: 'Actor handoff is only for local 2-player mode.', state: inputState };
    const target = state.admins.find((a) => a.id === action.targetActorId);
    if (!target) return { ok: false, errorCode: 'err.unknownActor', error: 'Target administrator not found.', state: inputState };
    state.activeActorId = target.id;
    return { ok: true, state };
  }

  if (action.type === 'set_ready') {
    actor.ready = Boolean(action.ready);
    state.revision += 1;
    return { ok: true, state };
  }

  if (action.type === 'decide_proposal') {
    const idx = (state.pendingProposals || []).findIndex((p) => p.id === action.proposalId);
    if (idx === -1) return { ok: false, errorCode: 'err.proposalNotFound', error: 'Proposal not found.', state: inputState };
    const prop = state.pendingProposals[idx];
    if (prop.proposerId === actor.id) {
      if (action.decision === 'cancel') {
        state.pendingProposals.splice(idx, 1);
        state.revision += 1;
        return { ok: true, state };
      }
      return { ok: false, errorCode: 'err.partnerMustDecide', error: 'Your partner must approve or reject this proposal.', state: inputState };
    }
    state.pendingProposals.splice(idx, 1);
    if (action.decision === 'reject') {
      state.revision += 1;
      return { ok: true, state, proposalRejected: true };
    }
    if (action.decision === 'approve') {
      const res = applyAction(state, prop.action, prop.proposerId, { ...context, bypassProposal: true });
      if (!res.ok) return { ok: false, errorCode: res.errorCode, errorVars: res.errorVars, error: `Approved proposal failed: ${res.error}`, state: inputState };
      return { ...res, proposalApproved: true };
    }
    return { ok: false, errorCode: 'err.invalidAction', error: 'Invalid proposal decision.', state: inputState };
  }

  const estCost = estimateActionCostCents(state, action, catalogById);
  if (!bypassProposal && (state.mode === 'local_coop' || state.mode === 'online_coop')) {
    const perm = checkCoopRoleAndShared(state, action, actor, estCost);
    if (perm.needsProposal) {
      if ((state.pendingProposals || []).length >= 10) {
        return { ok: false, errorCode: 'err.tooManyProposals', error: 'Resolve existing partner proposals first.', state: inputState };
      }
      const proposal = {
        id: allocateNextId(state, 'prop'),
        proposerId: actor.id,
        proposerName: actor.name,
        reason: perm.reason,
        estCostCents: estCost,
        action,
        createdWeek: state.week
      };
      state.pendingProposals.push(proposal);
      resetReadyFlags(state);
      state.revision += 1;
      return { ok: true, state, proposalCreated: proposal };
    }
  }

  const availCash = getAvailableCashCents(state);

  switch (action.type) {
    // ---------------------------------------------------------
    // 1. HARDWARE UPGRADES, DEPRECIATED SALES & SUPERTECH
    // ---------------------------------------------------------
    case 'upgrade_part': {
      const host = state.hosts.find((h) => h.id === action.hostId);
      if (!host) return { ok: false, errorCode: 'err.hostNotFound', error: 'Host not found.', state: inputState };
      if (!REQUIRED_PART_IDS.includes(action.partId)) return { ok: false, errorCode: 'err.invalidPart', error: 'Invalid part.', state: inputState };
      const curTier = host.parts[action.partId] || 0;
      if (curTier >= MAX_PART_TIER) return { ok: false, errorCode: 'err.maxTier', error: 'Already at max Tier 5.', state: inputState };

      const cost = getPartUpgradeCostCents(action.partId, curTier + 1, diff.costFactor);
      if (availCash < cost) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (cost / 100).toFixed(0) }, error: `Need $${(cost / 100).toFixed(0)} for this upgrade.`, state: inputState };
      }

      const prevTier = host.parts[action.partId];
      host.parts[action.partId] = curTier + 1;
      const drawW = getHostPowerDrawWatts(host);
      const capW = getHostPowerCapacityWatts(host);
      if (action.partId !== 'power' && action.partId !== 'ups' && drawW > capW * 1.15) {
        host.parts[action.partId] = prevTier;
        return {
          ok: false,
          errorCode: 'err.needPsu',
          errorVars: { draw: drawW, cap: capW },
          error: `Needs Stronger Power Supply first (${drawW}W vs ${capW}W PSU).`,
          state: inputState
        };
      }

      const ap = spendActionPoints(actor, ACTION_POINTS.costs.upgradePart);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

      // Record exact historical purchase price & week for depreciation
      if (!host.partHistory || typeof host.partHistory !== 'object') host.partHistory = {};
      if (!Array.isArray(host.partHistory[action.partId])) host.partHistory[action.partId] = [];
      host.partHistory[action.partId].push({ tier: curTier + 1, priceCents: cost, week: state.week });

      // Auto-expand RAM allocation on servers hosted here when RAM increases
      if (action.partId === 'ram') {
        const newHostRam = getHostRamCapacityGb(host);
        const srvsOnHost = state.logicalServers.filter((s) => s.hostId === host.id && s.status !== 'archived');
        if (srvsOnHost.length > 0) {
          const share = Number(Math.max(1, (newHostRam * 0.85) / srvsOnHost.length).toFixed(1));
          for (const s of srvsOnHost) s.allocatedRamGb = Math.max(s.allocatedRamGb, share);
        }
      }

      state.treasuryCents = clampMoneyCents(state.treasuryCents - cost);
      recordLedgerDelta(state, 'hardwarePurchaseCents', cost);
      host.totalInvestedCents = clampMoneyCents((host.totalInvestedCents || 0) + cost);
      state.statistics.lastVisualEvent = { type: 'upgrade', partId: action.partId, hostId: host.id, week: state.week };
      state.pendingActions.push({ type: 'note_upgrade', partId: action.partId, hostName: host.name });

      const maxedCount = state.hosts.filter(isHostMaxed).length;
      if (maxedCount > (state.statistics.maxSimultaneousMaxedHosts || 0)) {
        state.statistics.maxSimultaneousMaxedHosts = maxedCount;
      }
      if (maxedCount >= MAX_HOSTS_FOR_SUPERTECH_GATE && !state.research.supertechUnlocked) {
        state.research.supertechUnlocked = true;
      }
      break;
    }

    case 'downgrade_part': {
      // 0 AP — legitimate recovery option with strict depreciation & config validity checks!
      const host = state.hosts.find((h) => h.id === action.hostId);
      if (!host) return { ok: false, errorCode: 'err.hostNotFound', error: 'Host not found.', state: inputState };
      if (!REQUIRED_PART_IDS.includes(action.partId)) return { ok: false, errorCode: 'err.invalidPart', error: 'Invalid part.', state: inputState };
      const curTier = host.parts[action.partId] || 0;
      if (curTier <= 0) return { ok: false, errorCode: 'err.baseTier', error: 'Part is already at baseline.', state: inputState };

      // Guard against invalid hardware configurations BEFORE committing sale!
      const simulatedHost = { ...host, parts: { ...host.parts, [action.partId]: curTier - 1 } };
      if (action.partId === 'power') {
        const drawW = getHostPowerDrawWatts(simulatedHost);
        const capW = getHostPowerCapacityWatts(simulatedHost);
        if (drawW > capW * 1.15) {
          return {
            ok: false,
            errorCode: 'err.cannotSellPsu',
            errorVars: { draw: drawW, cap: capW },
            error: `Cannot downgrade PSU: installed hardware draws ${drawW}W (exceeds ${capW}W limit). Downgrade power-hungry components first.`,
            state: inputState
          };
        }
      }
      if (action.partId === 'storage') {
        const newDiskCap = getHostStorageCapacityGb(simulatedHost, state);
        const usedDisk = getHostUsedDiskGb(state, host.id);
        if (usedDisk > newDiskCap) {
          return {
            ok: false,
            errorCode: 'err.cannotSellStorage',
            errorVars: { used: usedDisk.toFixed(1), cap: newDiskCap },
            error: `Cannot downgrade storage: worlds currently use ${usedDisk.toFixed(1)} GB (exceeds ${newDiskCap} GB).`,
            state: inputState
          };
        }
      }
      if (action.partId === 'ram') {
        const newRamCap = getHostRamCapacityGb(simulatedHost);
        const runningSrvs = state.logicalServers.filter((s) => s.hostId === host.id && s.status === 'running');
        if (runningSrvs.length * 0.5 > newRamCap) {
          return {
            ok: false,
            errorCode: 'err.cannotSellRam',
            errorVars: { cap: newRamCap },
            error: `Cannot downgrade RAM to ${newRamCap} GB with ${runningSrvs.length} running worlds on this host.`,
            state: inputState
          };
        }
      }

      const refund = getPartDowngradeRefundCents(host, action.partId, state.week, diff.costFactor);
      host.parts[action.partId] = curTier - 1;

      // Pop the sold tier from partHistory
      if (Array.isArray(host.partHistory?.[action.partId])) {
        const hIdx = host.partHistory[action.partId].findLastIndex((r) => r.tier === curTier);
        if (hIdx !== -1) host.partHistory[action.partId].splice(hIdx, 1);
      }

      if (action.partId === 'ram') {
        const newCap = getHostRamCapacityGb(host);
        const srvsOnHost = state.logicalServers.filter((s) => s.hostId === host.id && s.status !== 'archived');
        const alloc = srvsOnHost.reduce((a, s) => a + (s.allocatedRamGb || 0), 0);
        if (alloc > newCap && srvsOnHost.length > 0) {
          const share = Number(Math.max(0.5, (newCap * 0.85) / srvsOnHost.length).toFixed(1));
          for (const s of srvsOnHost) s.allocatedRamGb = Math.min(s.allocatedRamGb, share);
        }
      }

      state.treasuryCents = clampMoneyCents(state.treasuryCents + refund);
      recordLedgerDelta(state, 'hardwareSaleCents', refund);
      break;
    }

    case 'repair_host': {
      const host = state.hosts.find((h) => h.id === action.hostId);
      if (!host) return { ok: false, errorCode: 'err.hostNotFound', error: 'Host not found.', state: inputState };
      const missing = Math.max(0, 100 - host.condition);
      if (missing < 1 && host.status !== 'failed') return { ok: false, errorCode: 'err.hostHealthy', error: 'Host is already healthy.', state: inputState };
      const cost = Math.round((missing * 1100 * diff.costFactor) / 100) * 100;
      if (availCash < cost) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (cost / 100).toFixed(0) }, error: `Need $${(cost / 100).toFixed(0)} to repair.`, state: inputState };
      }
      state.treasuryCents = clampMoneyCents(state.treasuryCents - cost);
      recordLedgerDelta(state, 'hardwarePurchaseCents', cost);
      host.condition = 100;
      if (host.status === 'failed') host.status = 'running';
      break;
    }

    case 'toggle_host': {
      const host = state.hosts.find((h) => h.id === action.hostId);
      if (!host) return { ok: false, errorCode: 'err.hostNotFound', error: 'Host not found.', state: inputState };
      if (host.status === 'failed') return { ok: false, errorCode: 'err.repairFirst', error: 'Repair failed host first.', state: inputState };
      host.status = host.status === 'running' ? 'stopped' : 'running';
      break;
    }

    case 'buy_host': {
      const gate = canBuyNewHost(state);
      if (!gate.ok) return { ok: false, errorCode: 'err.hostGate', errorVars: { hosts: (gate.unmaxedHosts || []).slice(0, 2).join(', ') }, error: gate.reason, state: inputState };
      const cost = getNewHostCostCents(state.hosts.length, diff.costFactor);
      if (availCash < cost) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (cost / 100).toFixed(0) }, error: `Need $${(cost / 100).toFixed(0)} to buy new physical host.`, state: inputState };
      }
      const ap = spendActionPoints(actor, ACTION_POINTS.costs.buyHost);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

      const site = action.site === 'orbital' && (state.research.supertechLevels?.orbital_datacenter || 0) > 0
        ? 'orbital'
        : state.hosts.length >= 3 ? 'datacenter' : 'home';
      const newNum = state.hosts.length + 1;
      const newHost = createHostEntity({
        id: allocateNextId(state, 'host'),
        name: sanitizeDisplayName(action.name, site === 'orbital' ? `Orbital Node #${newNum}` : `Host #${newNum}`, 32),
        site,
        createdWeek: state.week,
        basePurchasePriceCents: cost,
        costFactor: diff.costFactor
      });
      newHost.totalInvestedCents = cost;
      state.hosts.push(newHost);
      state.statistics.totalHostsPurchased = (state.statistics.totalHostsPurchased || 1) + 1;
      state.statistics.lastVisualEvent = { type: 'expand', hostId: newHost.id, week: state.week };
      state.treasuryCents = clampMoneyCents(state.treasuryCents - cost);
      recordLedgerDelta(state, 'hardwarePurchaseCents', cost);
      break;
    }

    case 'sell_host': {
      const idx = state.hosts.findIndex((h) => h.id === action.hostId);
      if (idx === -1) return { ok: false, errorCode: 'err.hostNotFound', error: 'Host not found.', state: inputState };
      if (state.hosts.length <= 1) return { ok: false, errorCode: 'err.lastHost', error: 'Cannot sell your last physical host.', state: inputState };
      const host = state.hosts[idx];
      const fallbackHost = state.hosts.find((h) => h.id !== host.id);
      for (const s of state.logicalServers) {
        if (s.hostId === host.id && s.status !== 'archived') {
          s.hostId = fallbackHost.id;
        }
      }
      const resale = getHostResaleValueCents(host, state.week, diff.costFactor);
      state.hosts.splice(idx, 1);
      state.treasuryCents = clampMoneyCents(state.treasuryCents + resale);
      recordLedgerDelta(state, 'hardwareSaleCents', resale);
      break;
    }

    case 'research_supertech': {
      if (!state.research.supertechUnlocked) {
        return { ok: false, errorCode: 'err.supertechLocked', error: `Max ${MAX_HOSTS_FOR_SUPERTECH_GATE} physical hosts simultaneously first.`, state: inputState };
      }
      const def = SUPERTECHS[action.techId];
      if (!def) return { ok: false, errorCode: 'err.invalidAction', error: 'Unknown supertechnology.', state: inputState };
      for (const req of def.prereq) {
        if ((state.research.supertechLevels[req] || 0) < 1) {
          return { ok: false, errorCode: 'err.supertechPrereq', errorVars: { req: SUPERTECHS[req]?.enName || req }, error: `Requires ${SUPERTECHS[req]?.enName || req} first.`, state: inputState };
        }
      }
      const curLvl = state.research.supertechLevels[action.techId] || 0;
      const { moneyCents } = getSupertechUpgradeCost(action.techId, curLvl, diff.costFactor);
      if (availCash < moneyCents) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (moneyCents / 100).toFixed(0) }, error: `Need $${(moneyCents / 100).toFixed(0)}.`, state: inputState };
      }
      const ap = spendActionPoints(actor, ACTION_POINTS.costs.researchSupertech);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

      state.treasuryCents = clampMoneyCents(state.treasuryCents - moneyCents);
      recordLedgerDelta(state, 'hardwarePurchaseCents', moneyCents);
      state.research.supertechLevels[action.techId] = curLvl + 1;
      state.statistics.lastVisualEvent = { type: 'supertech', techId: action.techId, week: state.week };
      break;
    }

    // ---------------------------------------------------------
    // 2. MINECRAFT SERVERS (VANILLA / FABRIC / FORGE / NEOFORGE ONLY) & BATCH MODS
    // ---------------------------------------------------------
    case 'create_server': {
      if (!GAME_VERSIONS.includes(action.version)) return { ok: false, errorCode: 'err.unsupportedVersion', error: 'Unsupported version.', state: inputState };
      if (!SERVER_LOADERS[action.loader]) return { ok: false, errorCode: 'err.unsupportedLoader', error: 'Unsupported server type. Supported: Vanilla, Fabric, Forge, NeoForge.', state: inputState };
      if (!SERVER_STYLES[action.style]) return { ok: false, errorCode: 'err.unsupportedStyle', error: 'Unsupported style.', state: inputState };

      const placement = action.hostId
        ? (() => {
            const h = state.hosts.find((x) => x.id === action.hostId);
            if (!h) return null;
            const freeRam = getHostRamCapacityGb(h) - getHostAllocatedRamGb(state, h.id);
            const freeDisk = getHostStorageCapacityGb(h, state) - getHostUsedDiskGb(state, h.id);
            if (freeRam < 0.5 || freeDisk < 1.5) return null;
            const reqRam = action.allocatedRamGb ? clampNum(Number(action.allocatedRamGb), 0.5, freeRam) : Math.min(2, Math.max(0.5, freeRam * 0.65));
            return { host: h, allocatedRamGb: Number(reqRam.toFixed(1)) };
          })()
        : pickBestHostForNewServer(state, 2.0);

      if (!placement) {
        return { ok: false, errorCode: 'err.noHostResources', error: 'Not enough free RAM or Storage on your hosts. Upgrade Memory/Storage first.', state: inputState };
      }

      const ap = spendActionPoints(actor, ACTION_POINTS.costs.createServer);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

      const srv = createLogicalServerEntity({
        id: allocateNextId(state, 'srv'),
        name: sanitizeDisplayName(action.name, `World #${state.logicalServers.length + 1}`, 32),
        version: action.version,
        loader: action.loader,
        style: action.style,
        hostId: placement.host.id,
        initialMembers: 0,
        allocatedRamGb: placement.allocatedRamGb,
        createdWeek: state.week
      });
      state.logicalServers.push(srv);
      break;
    }

    case 'toggle_server': {
      const srv = state.logicalServers.find((s) => s.id === action.serverId);
      if (!srv) return { ok: false, errorCode: 'err.serverNotFound', error: 'Server not found.', state: inputState };
      srv.status = srv.status === 'running' ? 'stopped' : 'running';
      break;
    }

    case 'delete_server': {
      const idx = state.logicalServers.findIndex((s) => s.id === action.serverId);
      if (idx === -1) return { ok: false, errorCode: 'err.serverNotFound', error: 'Server not found.', state: inputState };
      if (state.logicalServers.length <= 1) return { ok: false, errorCode: 'err.lastServer', error: 'Keep at least one Minecraft server.', state: inputState };
      state.logicalServers.splice(idx, 1);
      break;
    }

    case 'optimize_server': {
      const srv = state.logicalServers.find((s) => s.id === action.serverId);
      if (!srv) return { ok: false, errorCode: 'err.serverNotFound', error: 'Server not found.', state: inputState };
      if (srv.optimizedThisWeek) {
        return {
          ok: false,
          errorCode: 'err.alreadyOptimizedWeek',
          errorVars: { server: srv.name },
          error: `${srv.name} was already optimized this week. Available again next week.`,
          state: inputState
        };
      }
      const hasTech = state.staff.some((s) => s.role === 'technician');
      const ap = spendActionPoints(actor, ACTION_POINTS.costs.optimizeServer);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };
      if (!hasTech) {
        const burn = chargeBurnout(actor, 6, diff, `Optimize ${srv.name}`);
        if (!burn.ok) return { ok: false, errorCode: burn.errorCode, errorVars: burn.errorVars, error: burn.error, state: inputState };
      }
      srv.optimizedThisWeek = true;
      srv.optimizationBoostWeeks = Math.min(4, (srv.optimizationBoostWeeks || 0) + 2);
      srv.world.pregenQueueChunks = Math.min(40000, (srv.world.pregenQueueChunks || 0) + 2000);
      if ((srv.lastMetrics?.deniedJoins || 0) > 0) {
        srv.settings.maxPlayers = Math.min(50000, srv.settings.maxPlayers + 16);
      }
      state.pendingActions.push({ type: 'note_optimize', serverName: srv.name });
      break;
    }

    case 'change_server_loader': {
      const srv = state.logicalServers.find((s) => s.id === action.serverId);
      if (!srv) return { ok: false, errorCode: 'err.serverNotFound', error: 'Server not found.', state: inputState };
      if (!GAME_VERSIONS.includes(action.version) || !SERVER_LOADERS[action.loader]) {
        return { ok: false, errorCode: 'err.unsupportedLoader', error: 'Invalid version or server type.', state: inputState };
      }
      srv.version = action.version;
      srv.loader = action.loader;
      srv.mods = (srv.mods || []).filter((m) => {
        const entry = catalogById.get(m.id);
        return entry ? isModCompatibleWithServer(entry, srv) : false;
      });
      break;
    }

    case 'install_mods_batch': {
      const srv = state.logicalServers.find((s) => s.id === action.serverId);
      if (!srv) return { ok: false, errorCode: 'err.serverNotFound', error: 'Server not found.', state: inputState };
      const plan = planModBatchInstall({ server: srv, modIds: action.modIds, catalogById });
      if (!plan.ok) return { ok: false, errorCode: 'err.modInstall', error: plan.errors.join(' '), state: inputState };
      if (availCash < plan.totalCostCents) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (plan.totalCostCents / 100).toFixed(0) }, error: `Need $${(plan.totalCostCents / 100).toFixed(0)} to set up selected mods.`, state: inputState };
      }
      const ap = spendActionPoints(actor, ACTION_POINTS.costs.installModsBatch);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

      const installedTags = [];
      for (const entry of plan.toInstall) {
        const prev = srv.modInstallHistory?.[entry.id];
        const repeatCount = prev ? prev.count : 0;
        const baseNov = entry.sim?.novelty || 0;
        const grantedNov = repeatCount === 0 ? baseNov : Math.round(baseNov * Math.pow(0.2, repeatCount));

        srv.mods.push({
          id: entry.id,
          slug: entry.slug,
          title: entry.title,
          type: entry.type,
          tags: entry.tags || [],
          url: entry.url,
          installedWeek: state.week,
          noveltyRemaining: grantedNov,
          sim: entry.sim
        });
        srv.modInstallHistory[entry.id] = { count: repeatCount + 1, lastInstalledWeek: state.week };
        state.statistics.totalModsInstalled = (state.statistics.totalModsInstalled || 0) + 1;
        if (entry.tags?.[0]) installedTags.push(entry.tags[0]);
      }

      if (plan.totalCostCents > 0) {
        state.treasuryCents = clampMoneyCents(state.treasuryCents - plan.totalCostCents);
        recordLedgerDelta(state, 'modPurchaseCents', plan.totalCostCents);
      }
      state.pendingActions.push({
        type: 'note_mods',
        serverName: srv.name,
        count: plan.toInstall.length,
        sampleTitle: plan.toInstall[0]?.title,
        primaryTag: installedTags[0] || 'content',
        hasOpt: plan.toInstall.some((e) => e.sim?.category === 'optimization')
      });
      break;
    }

    case 'remove_mod': {
      const srv = state.logicalServers.find((s) => s.id === action.serverId);
      if (!srv) return { ok: false, errorCode: 'err.serverNotFound', error: 'Server not found.', state: inputState };
      const target = (srv.mods || []).find((m) => m.id === action.modId);
      if (!target) return { ok: false, errorCode: 'err.modNotInstalled', error: 'Mod not installed.', state: inputState };
      srv.mods = srv.mods.filter((m) => m.id !== action.modId);
      if (target.sim?.category === 'content') {
        srv.satisfaction = clampNum(srv.satisfaction - 2, 0, 100);
      }
      break;
    }

    // ---------------------------------------------------------
    // 3. CUSTOM COMMUNITY EVENTS (HARD 30-DAY COOLDOWN, PERMANENT)
    // ---------------------------------------------------------
    case 'schedule_event': {
      const srv = state.logicalServers.find((s) => s.id === action.serverId);
      if (!srv) return { ok: false, errorCode: 'err.serverNotFound', error: 'Server not found.', state: inputState };
      if (srv.pendingEvent) return { ok: false, errorCode: 'err.eventAlreadyScheduled', error: 'This server already has a community event scheduled.', state: inputState };

      const startDay = Math.round(Number(action.startDay ?? state.day));
      const earliestAllowed = (srv.lastEventStartDay ?? -100) + EVENT_COOLDOWN_DAYS;
      if (startDay < state.day) return { ok: false, errorCode: 'err.pastDay', error: 'Start day cannot be in the past.', state: inputState };
      if (startDay < earliestAllowed) {
        return {
          ok: false,
          errorCode: 'err.eventCooldown',
          errorVars: { server: srv.name, day: earliestAllowed, week: Math.floor(earliestAllowed / 7) + 1 },
          error: `30-day event cooldown active on ${srv.name}. Next eligible day: Day ${earliestAllowed} (Week ${Math.floor(earliestAllowed / 7) + 1}).`,
          state: inputState
        };
      }

      const title = sanitizeDisplayName(action.title, '', 80);
      if (!title) return { ok: false, errorCode: 'err.eventTitleReq', error: 'Enter a short event title (1–80 chars).', state: inputState };
      const description = String(action.description ?? '').normalize('NFKC').replace(/[\u0000-\u001F\u007F]/g, '').trim().slice(0, 600);
      const category = EVENT_CATEGORIES.includes(action.category) ? action.category : 'custom';
      const budgetCents = clampMoneyCents(Math.max(0, Math.min(300000, Math.round(Number(action.budgetCents) || 0))));
      if (availCash < budgetCents) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (budgetCents / 100).toFixed(0) }, error: `Need $${(budgetCents / 100).toFixed(0)} for event budget.`, state: inputState };
      }

      const hasMod = state.staff.some((st) => st.role === 'moderator');
      const delegated = Boolean(action.delegatedToStaff && hasMod);
      const apCost = delegated ? ACTION_POINTS.costs.delegatedEvent : ACTION_POINTS.costs.personalEvent;
      const ap = spendActionPoints(actor, apCost);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

      if (!delegated) {
        const burn = chargeBurnout(actor, 16, diff, `Event: ${title}`);
        if (!burn.ok) return { ok: false, errorCode: burn.errorCode, errorVars: burn.errorVars, error: burn.error, state: inputState };
      }

      // Immediately commit budget into treasury & financial ledger (permanent!)
      if (budgetCents > 0) {
        state.treasuryCents = clampMoneyCents(state.treasuryCents - budgetCents);
        recordLedgerDelta(state, 'eventSpendCents', budgetCents);
      }

      const evaluation = evaluateCustomEvent({
        title,
        description,
        category,
        groupMode: 'group',
        rewardType: 'in_game_trophy',
        budgetCents,
        server: srv,
        recentEvents: state.eventHistory,
        delegatedToStaff: delegated
      });

      srv.pendingEvent = {
        id: allocateNextId(state, 'evt'),
        serverId: srv.id,
        title,
        description,
        category,
        budgetCents,
        paidUpfront: true,
        startDay,
        delegatedToStaff: delegated,
        organizerId: actor.id,
        organizerBurnoutAtPrep: actor.burnout,
        evaluation
      };
      break;
    }

    // ---------------------------------------------------------
    // 4. UNIFIED PROMOTION & AUTOMATIC 0-AP MEDIA TEAM PRODUCTION
    // ---------------------------------------------------------
    case 'launch_promotion': {
      const opt = PROMOTION_OPTIONS[action.optionId];
      if (!opt) return { ok: false, errorCode: 'err.invalidAction', error: 'Unknown promotion option.', state: inputState };
      const targetServerId = action.targetServerId === 'network' ? 'network' : (action.targetServerId || state.logicalServers[0]?.id || 'network');
      const costCents = Math.round(opt.costCents * diff.costFactor);
      if (availCash < costCents) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (costCents / 100).toFixed(0) }, error: `Need $${(costCents / 100).toFixed(0)} for ${opt.enName}.`, state: inputState };
      }

      // Automatic Media Team delegation (v0.3.0 Section 4):
      // When Media Team is hired, TikTok & YouTube ALWAYS run at 0 founder AP & 0 burnout,
      // governed by weekly production capacity (never an optional checkbox!).
      const mediaStaff = state.staff.find((s) => s.role === 'media_team');
      const autoDelegated = Boolean(opt.canDelegate && mediaStaff);

      if (autoDelegated) {
        const cap = getMediaTeamWeeklyCapacity(mediaStaff.level);
        const used = Math.max(0, Math.floor(Number(state.mediaProductionUsedThisWeek) || 0));
        if (used >= cap) {
          return {
            ok: false,
            errorCode: 'err.mediaCapReached',
            errorVars: { used, cap },
            error: `Media Team weekly production capacity reached (${used}/${cap}). Upgrade Media Team or advance to Next Week.`,
            state: inputState
          };
        }
        state.mediaProductionUsedThisWeek = used + 1;
      } else {
        const ap = spendActionPoints(actor, opt.apCost);
        if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

        if (opt.burnoutCost > 0) {
          const burn = chargeBurnout(actor, opt.burnoutCost, diff, opt.enName);
          if (!burn.ok) return { ok: false, errorCode: burn.errorCode, errorVars: burn.errorVars, error: burn.error, state: inputState };
        }
      }

      if (costCents > 0) {
        state.treasuryCents = clampMoneyCents(state.treasuryCents - costCents);
        recordLedgerDelta(state, 'marketingSpendCents', costCents);
      }

      if (opt.kind === 'media') {
        const srv = targetServerId === 'network'
          ? state.logicalServers[0]
          : state.logicalServers.find((s) => s.id === targetServerId) || state.logicalServers[0];
        const title = sanitizeDisplayName(action.title, `${opt.enName} — ${srv?.name || state.company.name}`, 72);
        const evaluation = evaluateMediaIdea({
          title,
          description: `${opt.enDesc} ${srv?.style || 'smp'}`,
          format: opt.format,
          category: srv?.style === 'tech' ? 'tech' : 'social',
          budgetCents: costCents,
          server: srv,
          recentMedia: state.mediaHistory,
          creatorBurnout: autoDelegated ? 0 : actor.burnout,
          staffQualityBonus: autoDelegated ? 0.10 + (mediaStaff.level - 1) * 0.05 : 0
        });
        state.pendingActions.push({
          type: 'media_release',
          id: allocateNextId(state, 'med'),
          optionId: opt.id,
          format: opt.format,
          title,
          targetServerId,
          costCents,
          delegatedToStaff: autoDelegated,
          reachBase: autoDelegated ? Math.round(opt.reachBase * (1 + (mediaStaff.level - 1) * 0.12)) : opt.reachBase,
          retentionWeight: opt.retentionWeight,
          viralChance: autoDelegated ? opt.viralChance + (mediaStaff.level - 1) * 0.01 : opt.viralChance,
          evaluation
        });
      } else {
        state.activeCampaigns.push({
          id: allocateNextId(state, 'ad'),
          packageId: opt.id,
          targetServerId,
          weeksRemaining: opt.durationWeeks,
          totalWeeks: opt.durationWeeks,
          reachBase: opt.reachBase,
          costCents,
          launchedWeek: state.week
        });
      }
      break;
    }

    case 'cancel_marketing': {
      const idx = (state.activeCampaigns || []).findIndex((c) => c.id === action.campaignId);
      if (idx === -1) return { ok: false, errorCode: 'err.campaignNotFound', error: 'Campaign not found.', state: inputState };
      state.activeCampaigns.splice(idx, 1);
      break;
    }

    // ---------------------------------------------------------
    // 5. SIMPLIFIED 3-ROLE TEAM (TECHNICIAN / MEDIA TEAM / MODERATOR)
    // ---------------------------------------------------------
    case 'hire_employee': {
      const roleDef = STAFF_ROLES[action.role];
      if (!roleDef) return { ok: false, errorCode: 'err.invalidAction', error: 'Unknown employee role.', state: inputState };
      if (state.staff.some((s) => s.role === action.role)) {
        return { ok: false, errorCode: 'err.alreadyHired', errorVars: { role: roleDef.enName }, error: `You already hired ${roleDef.enName}. Upgrade their level instead!`, state: inputState };
      }
      const hireCost = Math.round(roleDef.hireCostCents * diff.costFactor);
      if (availCash < hireCost) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (hireCost / 100).toFixed(0) }, error: `Need $${(hireCost / 100).toFixed(0)} onboarding fee.`, state: inputState };
      }
      const ap = spendActionPoints(actor, ACTION_POINTS.costs.hireEmployee);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

      state.treasuryCents = clampMoneyCents(state.treasuryCents - hireCost);
      recordLedgerDelta(state, 'staffHireUpgradeCents', hireCost);
      state.staff.push({
        id: allocateNextId(state, 'emp'),
        name: roleDef.enName,
        role: roleDef.id,
        dept: roleDef.dept,
        level: 1,
        weeklySalaryCents: getEmployeeWeeklySalaryCents(roleDef.id, 1, diff.salaryFactor),
        hiredWeek: state.week
      });
      break;
    }

    case 'upgrade_employee': {
      const emp = state.staff.find((s) => s.role === action.role);
      const roleDef = STAFF_ROLES[action.role];
      if (!emp || !roleDef) return { ok: false, errorCode: 'err.empNotFound', error: 'Employee not hired yet.', state: inputState };
      if (emp.level >= roleDef.maxLevel) return { ok: false, errorCode: 'err.maxTier', error: 'Already at Max Level 5.', state: inputState };
      const cost = getEmployeeUpgradeCostCents(emp.role, emp.level, diff.costFactor);
      if (availCash < cost) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (cost / 100).toFixed(0) }, error: `Need $${(cost / 100).toFixed(0)} to upgrade ${roleDef.enName}.`, state: inputState };
      }
      const ap = spendActionPoints(actor, ACTION_POINTS.costs.upgradeEmployee);
      if (!ap.ok) return { ok: false, errorCode: ap.errorCode, errorVars: ap.errorVars, error: ap.error, state: inputState };

      state.treasuryCents = clampMoneyCents(state.treasuryCents - cost);
      recordLedgerDelta(state, 'staffHireUpgradeCents', cost);
      emp.level += 1;
      emp.weeklySalaryCents = getEmployeeWeeklySalaryCents(emp.role, emp.level, diff.salaryFactor);
      break;
    }

    case 'dismiss_employee': {
      const idx = state.staff.findIndex((s) => s.role === action.role || s.id === action.staffId);
      if (idx === -1) return { ok: false, errorCode: 'err.empNotFound', error: 'Employee not found.', state: inputState };
      state.staff.splice(idx, 1);
      break;
    }

    // ---------------------------------------------------------
    // 6. RANDOM DECISION EVENT RESPONSE (0 AP, DETERMINISTIC, PERMANENT)
    // ---------------------------------------------------------
    case 'respond_random_event': {
      const active = state.activeRandomEvent;
      if (!active || active.resolved) {
        return { ok: false, errorCode: 'err.noEvent', error: 'No pending decision event to resolve.', state: inputState };
      }
      const evDef = RANDOM_EVENTS_BY_ID.get(active.id);
      if (!evDef) return { ok: false, errorCode: 'err.noEvent', error: 'Event definition missing.', state: inputState };
      const choice = evDef.choices.find((ch) => ch.id === action.choiceId);
      if (!choice) return { ok: false, errorCode: 'err.invalidAction', error: 'Invalid event choice.', state: inputState };

      // Strict role-gating (v0.3.1 Requirements 5 & 9):
      // Choices requiring a staff role are blocked until that role is hired (works immediately in same week!).
      const reqRole = choice.requiredRole || choice.needRole || null;
      if (reqRole && !state.staff.some((s) => s.role === reqRole)) {
        const roleDef = STAFF_ROLES[reqRole];
        return {
          ok: false,
          errorCode: 'err.requiresRole',
          errorVars: { roleEn: roleDef?.enName || reqRole, roleUk: roleDef?.ukName || reqRole, role: reqRole },
          error: `Requires ${roleDef?.enName || reqRole} hired on your team.`,
          state: inputState
        };
      }

      const costCents = Math.round((choice.costCents || 0) * diff.costFactor);
      if (costCents > 0 && availCash < costCents) {
        return { ok: false, errorCode: 'err.needMoney', errorVars: { amount: (costCents / 100).toFixed(0) }, error: `Need $${(costCents / 100).toFixed(0)} for this choice.`, state: inputState };
      }

      const hasHelperRole = reqRole && state.staff.some((s) => s.role === reqRole);
      const burnCost = hasHelperRole ? 0 : (choice.burnout || 0);
      if (burnCost > 0) {
        // Responding to random events must remain possible even at 100/100 burnout (never soft-lock an event).
        const gain = Math.max(1, Math.round(burnCost * diff.burnoutGainFactor));
        actor.burnout = clampNum(actor.burnout + gain, 0, 100);
      }

      if (costCents > 0) {
        state.treasuryCents = clampMoneyCents(state.treasuryCents - costCents);
        recordLedgerDelta(state, 'eventSpendCents', costCents);
      }

      const rng = createSubstream(state.seed, 'rand_choice', state.week, active.id, choice.id);
      const curStab = state.company.stability ?? 85;
      let succeeded = true;
      if (choice.needStability > 0) {
        const roleBonus = hasHelperRole ? 14 : 0;
        const effectiveStab = curStab + roleBonus + (diff.eventRiskBonus || 0);
        const successProb = clampNum(0.55 + (effectiveStab - choice.needStability) * 0.022, 0.18, 0.96);
        succeeded = rng.nextFloat() < successProb;
      }

      const fx = succeeded ? choice.onSuccess : choice.onFail;
      const targetSrv = state.logicalServers.find((s) => s.status === 'running') || state.logicalServers[0];

      if (fx.cashCents) {
        const deltaCash = Math.round(fx.cashCents * diff.revenueFactor);
        state.treasuryCents = clampMoneyCents(state.treasuryCents + deltaCash);
        if (deltaCash > 0) recordLedgerDelta(state, 'eventIncomeCents', deltaCash);
        else recordLedgerDelta(state, 'eventSpendCents', Math.abs(deltaCash));
      }
      if (fx.members && targetSrv) {
        const delta = Math.round(fx.members);
        if (delta > 0) {
          const cohorts = Object.values(targetSrv.cohorts);
          const per = Math.floor(delta / cohorts.length);
          let rem = delta - per * cohorts.length;
          for (const cObj of cohorts) {
            const add = per + (rem > 0 ? 1 : 0);
            if (rem > 0) rem--;
            cObj.members += add;
          }
          targetSrv.uniqueJoinsTotal = (targetSrv.uniqueJoinsTotal || 0) + delta;
        } else {
          let toRemove = Math.abs(delta);
          for (const cObj of Object.values(targetSrv.cohorts)) {
            const take = Math.min(cObj.members, Math.ceil(toRemove / 4));
            cObj.members -= take;
            cObj.exMembers += take;
            toRemove -= take;
            if (toRemove <= 0) break;
          }
        }
      }
      if (fx.pop) state.company.popularity = clampNum(Math.round(state.company.popularity + fx.pop), 5, 100);
      if (fx.sat && targetSrv) {
        targetSrv.satisfaction = clampNum(targetSrv.satisfaction + fx.sat, 5, 100);
        for (const cObj of Object.values(targetSrv.cohorts)) {
          cObj.satisfaction = clampNum(cObj.satisfaction + fx.sat, 5, 100);
        }
      }
      if (fx.stability) state.company.stability = clampNum(Math.round(state.company.stability + fx.stability), 10, 100);
      if (fx.condition) {
        for (const h of state.hosts) h.condition = clampNum(Math.round(h.condition + fx.condition), 10, 100);
      }
      if (fx.burnout) {
        actor.burnout = clampNum(actor.burnout + fx.burnout, 0, 100);
      }
      if (fx.rivalDelta) {
        for (const r of state.rivals) r.popularity = clampNum(r.popularity + fx.rivalDelta, 20, 120);
      }

      if (succeeded && ((fx.members || 0) > 0 || (fx.cashCents || 0) > 0 || (fx.pop || 0) >= 4 || (fx.stability || 0) >= 5)) {
        state.historicalMetrics.goodDecisionsCount = (state.historicalMetrics.goodDecisionsCount || 0) + 1;
      }

      active.resolved = true;
      active.chosenId = choice.id;
      active.succeeded = succeeded;
      active.outcomeEn = fx.noteEn || evDef.en.title;
      active.outcomeUk = fx.noteUk || evDef.uk.title;

      state.randomEventHistory.push({
        id: active.id,
        week: state.week,
        choiceId: choice.id,
        succeeded,
        titleEn: evDef.en.title,
        titleUk: evDef.uk.title,
        outcomeEn: active.outcomeEn,
        outcomeUk: active.outcomeUk
      });
      if (state.randomEventHistory.length > HISTORY_LIMITS.randomEventHistory) {
        state.randomEventHistory = state.randomEventHistory.slice(-HISTORY_LIMITS.randomEventHistory);
      }
      break;
    }

    // ---------------------------------------------------------
    // 7. CO-OP & TUTORIAL
    // ---------------------------------------------------------
    case 'swap_roles': {
      if (state.admins.length !== 2) return { ok: false, errorCode: 'err.twoAdmins', error: 'Requires two administrators.', state: inputState };
      const r0 = state.admins[0].role;
      state.admins[0].role = state.admins[1].role;
      state.admins[1].role = r0;
      break;
    }

    case 'abandon_ranked': {
      state.rankedStatus = 'unranked';
      state.seasonId = null;
      break;
    }

    case 'update_tutorial': {
      if (action.enabled !== undefined) state.tutorial.enabled = Boolean(action.enabled);
      if (action.step !== undefined) state.tutorial.step = Math.max(0, Math.min(7, Number(action.step)));
      if (action.completeStep !== undefined && !state.tutorial.completedSteps.includes(Number(action.completeStep))) {
        state.tutorial.completedSteps.push(Number(action.completeStep));
      }
      return { ok: true, state };
    }

    default:
      return { ok: false, errorCode: 'err.invalidAction', error: `Unknown action: ${action.type}`, state: inputState };
  }

  // Immediately apply live performance, overload & stability effects for hardware/world/mod/team changes!
  const LIVE_RECALC_ACTIONS = new Set([
    'upgrade_part', 'downgrade_part', 'repair_host', 'toggle_host', 'buy_host', 'sell_host',
    'research_supertech', 'create_server', 'toggle_server', 'delete_server', 'change_server_loader',
    'optimize_server', 'install_mods_batch', 'remove_mod',
    'hire_employee', 'upgrade_employee', 'dismiss_employee'
  ]);
  if (LIVE_RECALC_ACTIONS.has(action.type)) {
    recalculateLiveMetrics(state);
  }

  resetReadyFlags(state);
  state.revision += 1;
  return { ok: true, state };
}
