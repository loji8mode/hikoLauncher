/**
 * Canonical game state creation, AP helpers, safe integer money math, and entity utilities (v0.2.0).
 */

import {
  SCHEMA_VERSION,
  RULESET_VERSION,
  DEFAULT_CATALOG_VERSION,
  DIFFICULTIES,
  ACTION_POINTS,
  COHORT_IDS,
  SERVER_STYLES,
  SERVER_LOADERS,
  GAME_VERSIONS,
  CHALLENGE_DURATIONS,
  MAX_SAFE_MONEY_CENTS,
  REQUIRED_PART_IDS,
  MAX_PART_TIER,
  BURNOUT_THRESHOLDS,
  getPartUpgradeCostCents
} from './config.js';
import { normalizeSeed, createSubstream } from './prng.js';

export function clampMoneyCents(value) {
  if (!Number.isFinite(value)) return 0;
  const rounded = Math.round(value);
  if (rounded > MAX_SAFE_MONEY_CENTS) return MAX_SAFE_MONEY_CENTS;
  if (rounded < -MAX_SAFE_MONEY_CENTS) return -MAX_SAFE_MONEY_CENTS;
  return rounded;
}

export function clampNum(v, min, max) {
  if (!Number.isFinite(v)) return min;
  return Math.max(min, Math.min(max, v));
}

export function quantize(v, decimals = 2) {
  if (!Number.isFinite(v)) return 0;
  const m = Math.pow(10, decimals);
  return Math.round(v * m) / m;
}

export function cloneState(obj) {
  return structuredClone(obj);
}

export function canonicalStringify(value) {
  if (value === null || typeof value !== 'object') return JSON.stringify(value);
  if (Array.isArray(value)) return '[' + value.map(canonicalStringify).join(',') + ']';
  const keys = Object.keys(value).sort();
  return '{' + keys.map((k) => `${JSON.stringify(k)}:${canonicalStringify(value[k])}`).join(',') + '}';
}

export function sanitizeDisplayName(raw, fallback = 'Hiko Server', maxGraphemes = 32) {
  const cleaned = String(raw ?? '')
    .normalize('NFKC')
    .replace(/[\u0000-\u001F\u007F<>]/g, '')
    .trim();
  if (!cleaned) return fallback;
  return Array.from(cleaned).slice(0, maxGraphemes).join('').trim() || fallback;
}

export function computeAdminMaxAp(mode, burnout) {
  const base = (mode === 'local_coop' || mode === 'online_coop')
    ? ACTION_POINTS.duoBasePerAdmin
    : ACTION_POINTS.soloBase;
  if (burnout >= BURNOUT_THRESHOLDS.highPenalty) return Math.max(1, base - 2);
  if (burnout >= BURNOUT_THRESHOLDS.mildWarning) return Math.max(1, base - 1);
  return base;
}

export function createInitialCohorts(totalMembers, styleId) {
  const style = SERVER_STYLES[styleId] || SERVER_STYLES.smp;
  const weights = COHORT_IDS.map((id) => style.cohortFit[id] || 0.7);
  const weightSum = weights.reduce((a, b) => a + b, 0);
  const cohorts = {};
  let assigned = 0;

  for (let i = 0; i < COHORT_IDS.length; i++) {
    const id = COHORT_IDS[i];
    const count = i === COHORT_IDS.length - 1
      ? Math.max(0, totalMembers - assigned)
      : Math.floor((totalMembers * weights[i]) / weightSum);
    assigned += count;
    cohorts[id] = { members: count, exMembers: 0, satisfaction: 76 };
  }
  return cohorts;
}

export function createEmptyPeriodLedger() {
  return {
    playerRevenueCents: 0,
    hardwareSaleCents: 0,
    eventIncomeCents: 0,
    hardwarePurchaseCents: 0,
    modPurchaseCents: 0,
    marketingSpendCents: 0,
    staffHireUpgradeCents: 0,
    salariesPaidCents: 0,
    upkeepPaidCents: 0,
    serviceScalingPaidCents: 0,
    eventSpendCents: 0,
    debtRepaidCents: 0
  };
}

export function createHostEntity({
  id,
  name,
  site = 'home',
  ramTier = 0,
  networkTier = 0,
  createdWeek = 1,
  basePurchasePriceCents = 200000,
  costFactor = 1.0
}) {
  const partHistory = {};
  for (const partId of REQUIRED_PART_IDS) partHistory[partId] = [];
  for (let t = 1; t <= ramTier; t++) {
    partHistory.ram.push({ tier: t, priceCents: getPartUpgradeCostCents('ram', t, costFactor), week: createdWeek });
  }
  for (let t = 1; t <= networkTier; t++) {
    partHistory.network.push({ tier: t, priceCents: getPartUpgradeCostCents('network', t, costFactor), week: createdWeek });
  }

  return {
    id,
    name,
    site,
    status: 'running',
    parts: {
      cpu: 0,
      ram: ramTier,
      gpu: 0,
      storage: 0,
      network: networkTier,
      cooling: 0,
      power: 0,
      ups: 0
    },
    partHistory,
    basePurchasePriceCents,
    purchasedWeek: createdWeek,
    condition: 100,
    wearAccumulated: 0,
    totalInvestedCents: 0,
    createdWeek
  };
}

export function isHostMaxed(host) {
  if (!host || !host.parts) return false;
  return REQUIRED_PART_IDS.every((p) => (host.parts[p] || 0) >= MAX_PART_TIER);
}

export function createLogicalServerEntity({
  id,
  name,
  version = '1.21.1',
  loader = 'vanilla',
  style = 'smp',
  hostId,
  initialMembers = 10,
  allocatedRamGb = 1.5,
  createdWeek = 1
}) {
  const safeVersion = GAME_VERSIONS.includes(version) ? version : '1.21.1';
  const safeLoader = SERVER_LOADERS[loader] ? loader : 'vanilla';
  const safeStyle = SERVER_STYLES[style] ? style : 'smp';

  return {
    id,
    name,
    version: safeVersion,
    loader: safeLoader,
    style: safeStyle,
    hostId,
    status: 'running',
    allocatedRamGb: Math.max(0.5, allocatedRamGb),
    settings: {
      maxPlayers: 24,
      viewDistance: 10,
      simulationDistance: 8,
      mobCapPercent: 100,
      worldBorderRadius: 6000,
      farmLimitPolicy: 'balanced',
      backupFrequency: 'weekly',
      backupRetention: 3,
      maintenanceSchedule: 'auto'
    },
    world: {
      sizeGb: 0.6,
      exploredChunks: 1200,
      pregeneratedChunks: 0,
      pregenQueueChunks: 0,
      backupsCount: 1,
      backupSizeGb: 0.35,
      lastBackupDay: 0
    },
    mods: [],
    modInstallHistory: {},
    cohorts: createInitialCohorts(initialMembers, safeStyle),
    reputation: 58,
    satisfaction: 76,
    noveltyScore: 24,
    freshness: 80,
    optimizationBoostWeeks: 0,
    optimizedThisWeek: false,
    uniqueJoinsTotal: initialMembers,
    lastEventStartDay: -100,
    pendingEvent: null,
    lastMetrics: {
      tpsAvg: 20,
      tpsMin: 20,
      msptAvg: 11.5,
      msptPeak: 15,
      pingAvg: 40,
      ramPeakGb: 0.85,
      diskUsedGb: 0.95,
      netMbps: 1.5,
      onlineAvg: Math.max(1, Math.round(initialMembers * 0.25)),
      onlinePeak: Math.max(1, Math.round(initialMembers * 0.45)),
      activeMembers: Math.max(1, Math.round(initialMembers * 0.65)),
      totalMembers: initialMembers,
      uptimeRatio: 1,
      stabilityScore: 95,
      deniedJoins: 0
    },
    createdWeek
  };
}

export function generateInitialRivals(seed, difficulty) {
  const rng = createSubstream(seed, 'init_rivals_v2');
  const templates = [
    { name: 'EmeraldCraft Network', style: 'smp', strength: 60 },
    { name: 'IronGear Tech', style: 'tech', strength: 58 },
    { name: 'Mythic Frontier', style: 'adventure', strength: 62 },
    { name: 'Crimson Arena', style: 'minigames', strength: 56 },
    { name: 'CozyBlock SMP', style: 'creative', strength: 52 }
  ];
  const diff = DIFFICULTIES[difficulty] || DIFFICULTIES.normal;
  const count = difficulty === 'easy' ? 4 : 5;
  return templates.slice(0, count).map((tpl, idx) => ({
    id: `rival_${idx + 1}`,
    name: tpl.name,
    style: tpl.style,
    popularity: Math.round((tpl.strength + rng.nextInt(-6, 8)) * diff.competitionPressure),
    trend: 0,
    recentAction: 'steady_ops'
  }));
}

export function createNewGameState({
  runId = 'run_local_1',
  seed = 133742,
  mode = 'solo',          // 'solo' | 'local_coop' | 'online_coop'
  gameMode = 'sandbox',   // 'challenge' | 'sandbox'
  challengeDuration = null, // 26 | 52 | null
  difficulty = 'normal',
  rankedStatus = 'unranked',
  seasonId = null,
  companyName = 'Hiko Hosting',
  firstServerName = 'Hiko SMP',
  firstServerVersion = '1.21.1',
  firstServerLoader = 'fabric',
  firstServerStyle = 'smp',
  adminNames = null,
  catalogVersion = DEFAULT_CATALOG_VERSION,
  tutorialEnabled = true
} = {}) {
  const diff = DIFFICULTIES[difficulty] || DIFFICULTIES.normal;
  const normSeed = normalizeSeed(seed);
  const safeCompany = sanitizeDisplayName(companyName, 'Hiko Hosting', 32);
  const safeServer = sanitizeDisplayName(firstServerName, 'Hiko SMP', 32);
  const safeGameMode = gameMode === 'challenge' ? 'challenge' : 'sandbox';
  const safeDuration = safeGameMode === 'challenge'
    ? (CHALLENGE_DURATIONS.includes(Number(challengeDuration)) ? Number(challengeDuration) : CHALLENGE_DURATIONS[0])
    : null;

  const isCoop = mode === 'local_coop' || mode === 'online_coop';
  const initAp = computeAdminMaxAp(mode, 0);
  const defaultAdmins = isCoop
    ? [
        {
          id: 'admin_1',
          name: sanitizeDisplayName(adminNames?.[0], 'Tech Director', 24),
          role: 'infra',
          burnout: 0,
          actionPoints: initAp,
          maxActionPoints: initAp,
          recentBurnoutSources: [],
          ready: false
        },
        {
          id: 'admin_2',
          name: sanitizeDisplayName(adminNames?.[1], 'Community Director', 24),
          role: 'community',
          burnout: 0,
          actionPoints: initAp,
          maxActionPoints: initAp,
          recentBurnoutSources: [],
          ready: false
        }
      ]
    : [
        {
          id: 'admin_1',
          name: sanitizeDisplayName(adminNames?.[0], 'Founder', 24),
          role: 'both',
          burnout: 0,
          actionPoints: initAp,
          maxActionPoints: initAp,
          recentBurnoutSources: [],
          ready: false
        }
      ];

  const host1 = createHostEntity({
    id: 'host_1',
    name: 'Home Box #1',
    site: 'home',
    ramTier: diff.startingRamTier,
    networkTier: diff.startingNetworkTier,
    createdWeek: 1,
    basePurchasePriceCents: Math.round((200000 * diff.costFactor) / 100) * 100,
    costFactor: diff.costFactor
  });

  const startingRamGb = [2, 4, 8, 32, 256, 2048][diff.startingRamTier] || 2;
  const server1 = createLogicalServerEntity({
    id: 'srv_1',
    name: safeServer,
    version: firstServerVersion,
    loader: firstServerLoader,
    style: firstServerStyle,
    hostId: host1.id,
    initialMembers: diff.initialMembers,
    allocatedRamGb: Math.max(1, Number((startingRamGb * 0.75).toFixed(1))),
    createdWeek: 1
  });

  return {
    schemaVersion: SCHEMA_VERSION,
    rulesetVersion: RULESET_VERSION,
    catalogVersion,
    runId,
    seed: normSeed,
    rngState: normSeed,
    mode,
    gameMode: safeGameMode,
    challengeDuration: safeDuration,
    challengeCompleted: false,
    challengeFinalSummary: null,
    difficulty: diff.id,
    rankedStatus,
    seasonId,
    week: 1,
    day: 0,
    revision: 0,
    activeActorId: 'admin_1',
    company: {
      name: safeCompany,
      popularity: 56,
      stability: 95,
      spendCapPercent: 30
    },
    treasuryCents: diff.startingCashCents,
    liabilities: {
      arrearsCents: 0,
      bankruptcyWeeks: 0
    },
    ledger: {
      periodStartBalanceCents: diff.startingCashCents,
      currentPeriod: createEmptyPeriodLedger(),
      cumulativeRevenueCents: 0,
      cumulativeExpensesCents: 0
    },
    hosts: [host1],
    logicalServers: [server1],
    admins: defaultAdmins,
    staff: [],
    mediaProductionUsedThisWeek: 0,
    activeCampaigns: [],
    pendingActions: [],
    pendingProposals: [],
    reservations: [],
    activeRandomEvent: null, // { id, week, resolved: false, chosenId: null, outcomeTextEn, outcomeTextUk }
    randomEventCooldowns: {}, // { [eventId]: nextEligibleWeek }
    randomEventHistory: [],
    eventHistory: [],
    mediaHistory: [],
    recentFeedback: [],
    rivals: generateInitialRivals(normSeed, diff.id),
    research: {
      supertechUnlocked: false,
      supertechLevels: {}
    },
    achievements: {},
    historicalMetrics: {
      weeksCompleted: 0,
      activeMembersSum: 0,
      stabilitySum: 0,
      popularitySum: 0,
      operatingProfitSumCents: 0,
      uptimeSum: 0,
      outageDaysTotal: 0,
      goodDecisionsCount: 0,
      initialMembers: diff.initialMembers
    },
    scoreHistory: {
      lifetimeScore: 0,
      weeklyScores: []
    },
    reports: [],
    trendHistory: [],
    statistics: {
      peakConcurrentOnline: server1.lastMetrics.onlinePeak,
      peakTotalMembers: diff.initialMembers,
      totalEventsHeld: 0,
      totalMediaCreated: 0,
      totalModsInstalled: 0,
      totalHostsPurchased: 1,
      maxSimultaneousMaxedHosts: 0,
      lastVisualEvent: null, // triggers lightweight canvas FX ('upgrade', 'expand', 'overload', 'viral')
      nextEntitySeq: 2
    },
    tutorial: {
      enabled: Boolean(tutorialEnabled),
      step: 0,
      completedSteps: []
    }
  };
}

export function getTotalServerMembers(server) {
  let sum = 0;
  for (const id of COHORT_IDS) {
    sum += Math.max(0, server.cohorts?.[id]?.members || 0);
  }
  return sum;
}

export function getCompanyTotalMembers(state) {
  return (state.logicalServers || [])
    .filter((s) => s.status !== 'archived')
    .reduce((acc, s) => acc + getTotalServerMembers(s), 0);
}

export function getCompanyActiveMembers(state) {
  return (state.logicalServers || [])
    .filter((s) => s.status !== 'archived')
    .reduce((acc, s) => acc + (s.lastMetrics?.activeMembers || 0), 0);
}

export function getReservedCashCents(state) {
  return (state.reservations || []).reduce((acc, r) => acc + (r.amountCents || 0), 0);
}

export function getAvailableCashCents(state) {
  return clampMoneyCents(state.treasuryCents - getReservedCashCents(state));
}

export function allocateNextId(state, prefix) {
  const seq = state.statistics.nextEntitySeq || 2;
  state.statistics.nextEntitySeq = seq + 1;
  return `${prefix}_${seq}`;
}
