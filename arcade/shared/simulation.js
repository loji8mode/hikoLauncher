/**
 * Deterministic 7-day weekly simulation engine for Hiko Server Tycoon v0.2.0.
 *
 * Preserves deep internal simulation (CPU MSPT/TPS, RAM vs Disk, Network congestion/ping,
 * GPU auxiliary-only, 8 cohorts, wear, incidents, 30-day custom events, rivals, seasons)
 * while producing clean human-readable Highlights, 3-role employee automation,
 * 105-scenario random decision events, AP refresh, and 26w/52w Challenge completion!
 */

import {
  DAYS_PER_WEEK,
  DIFFICULTIES,
  HARDWARE_PARTS,
  HOST_BASE_WEEKLY_UPKEEP_CENTS,
  SUPERTECHS,
  SERVER_LOADERS,
  SERVER_STYLES,
  COHORT_IDS,
  COHORT_PROFILES,
  EVENT_COOLDOWN_DAYS,
  SEASONS,
  HISTORY_LIMITS,
  OPTIMIZATION_CAPS
} from './config.js';
import { createSubstream, SeededRng } from './prng.js';
import {
  cloneState,
  clampMoneyCents,
  clampNum,
  quantize,
  computeAdminMaxAp,
  getTotalServerMembers,
  getCompanyActiveMembers,
  isHostMaxed,
  allocateNextId,
  createEmptyPeriodLedger
} from './state.js';
import { ensureLedger } from './finance.js';
import { computeServerModEffects } from './mods.js';
import {
  applyAction,
  getHostRamCapacityGb,
  getHostStorageCapacityGb,
  getHostPowerDrawWatts,
  getHostPowerCapacityWatts
} from './actions.js';
import { computeInfrastructureScore, computeWeeklyScore, buildChallengeFinalSummary } from './scoring.js';
import { RANDOM_EVENTS } from './events-catalog.js';

export function getSeasonForWeek(week) {
  const wMod = ((Math.max(1, week) - 1) % 52);
  return SEASONS.find((s) => wMod >= s.weeksStart && wMod <= s.weeksEnd) || SEASONS[0];
}

export function getHostWeeklyUpkeepCents(host, state) {
  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  const fusionLvl = state.research?.supertechLevels?.fusion_reactor || 0;
  const electricityDiscount = fusionLvl > 0 ? Math.min(0.65, 0.25 * Math.log2(1 + fusionLvl)) : 0;

  let partsUpkeep = 0;
  let internetCents = 0;
  for (const [partId, tier] of Object.entries(host.parts || {})) {
    const u = HARDWARE_PARTS[partId]?.tiers[tier]?.weeklyUpkeepCents || 0;
    if (partId === 'network') internetCents += u;
    else partsUpkeep += u;
  }

  const runningFactor = host.status === 'running' ? 1.0 : HOST_BASE_WEEKLY_UPKEEP_CENTS.idleRatio;
  const siteMult = host.site === 'orbital' ? 1.6 : host.site === 'datacenter' ? 1.2 : 1.0;

  const electricityCents = Math.round(
    (HOST_BASE_WEEKLY_UPKEEP_CENTS.electricityBase + partsUpkeep) *
    runningFactor * (1 - electricityDiscount) * siteMult * diff.costFactor
  );
  const netCents = Math.round(internetCents * (host.status === 'running' ? 1.0 : 0.5) * diff.costFactor);
  const maintenanceCents = Math.round(HOST_BASE_WEEKLY_UPKEEP_CENTS.maintenanceBase * siteMult * diff.costFactor);

  return { electricityCents, internetCents: netCents, maintenanceCents, totalCents: electricityCents + netCents + maintenanceCents };
}

export function computeRecurringCostBreakdown(state) {
  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  let electricityCents = 0;
  let internetCents = 0;
  let maintenanceCents = 0;
  for (const h of state.hosts || []) {
    const u = getHostWeeklyUpkeepCents(h, state);
    electricityCents += u.electricityCents;
    internetCents += u.internetCents;
    maintenanceCents += u.maintenanceCents;
  }

  let supertechCents = 0;
  for (const [techId, lvl] of Object.entries(state.research?.supertechLevels || {})) {
    if (lvl > 0 && SUPERTECHS[techId]) {
      supertechCents += Math.round(SUPERTECHS[techId].weeklyUpkeepCents * lvl * diff.costFactor);
    }
  }

  const payrollCents = (state.staff || []).reduce((acc, s) => acc + (s.weeklySalaryCents || 0), 0);

  // Popularity & community growth scaling costs (DDoS protection, traffic load, support overhead)
  const baseInfraCents = electricityCents + internetCents + maintenanceCents;
  const popularity = clampNum(state.company?.popularity ?? 56, 0, 100);
  const activeMembers = getCompanyActiveMembers(state);
  const popRatio = Math.max(0, (popularity - 50) / 50);
  const serviceScalingCents = Math.round(((baseInfraCents * popRatio * 0.55) + activeMembers * 18) * diff.costFactor / 100) * 100;

  return {
    electricityCents,
    internetCents,
    maintenanceCents,
    supertechCents,
    serviceScalingCents,
    payrollCents,
    totalCents: electricityCents + internetCents + maintenanceCents + supertechCents + serviceScalingCents + payrollCents
  };
}

function getTeamLevels(state) {
  const neuralLvl = state.research?.supertechLevels?.neural_admin || 0;
  const neuralMult = neuralLvl > 0 ? 1 + 0.28 * Math.log2(1 + neuralLvl) : 1.0;
  const tech = state.staff.find((s) => s.role === 'technician');
  const media = state.staff.find((s) => s.role === 'media_team');
  const mod = state.staff.find((s) => s.role === 'moderator');
  return {
    techLevel: tech ? tech.level : 0,
    mediaLevel: media ? media.level : 0,
    modLevel: mod ? mod.level : 0,
    techPower: tech ? (1 + (tech.level - 1) * 0.45) * neuralMult : 0,
    mediaPower: media ? (1 + (media.level - 1) * 0.45) * neuralMult : 0,
    modPower: mod ? (1 + (mod.level - 1) * 0.45) * neuralMult : 0
  };
}

/**
 * Deterministic selection of at most ONE major Random Decision Event for the upcoming week.
 * Respects minWeek, cooldownWeeks, and state prerequisites (never repeats spammy events!).
 */
function pickNextRandomEvent(state, rng) {
  // Don't interrupt finished Challenges; ~72% weekly chance from Week 2 onward (100% on Week 2 so tutorial/new players experience one early!)
  if (state.challengeCompleted) return null;
  const triggerChance = state.week === 2 ? 1.0 : 0.72;
  if (rng.nextFloat() > triggerChance) return null;

  const totalMembers = state.logicalServers.reduce((a, s) => a + getTotalServerMembers(s), 0);
  const hasStaff = state.staff.length > 0;
  const hasModded = state.logicalServers.some((s) => s.loader !== 'vanilla' && s.mods.length > 0);
  const hasMultiHost = state.hosts.length >= 2;
  const cooldowns = state.randomEventCooldowns || {};

  const eligible = RANDOM_EVENTS.filter((e) => {
    if (state.week < (e.minWeek || 1)) return false;
    if ((cooldowns[e.id] || 0) > state.week) return false;
    const pr = e.prereq;
    if (pr) {
      if (pr.needsStaff && !hasStaff) return false;
      if (pr.needsModded && !hasModded) return false;
      if (pr.needsMultiHost && !hasMultiHost) return false;
      if (pr.minMembers && totalMembers < pr.minMembers) return false;
    }
    return true;
  });

  if (eligible.length === 0) return null;
  const totalWeight = eligible.reduce((acc, e) => acc + (e.weight || 10), 0);
  let pick = rng.nextRange(0, totalWeight);
  let chosen = eligible[0];
  for (const e of eligible) {
    pick -= (e.weight || 10);
    if (pick <= 0) { chosen = e; break; }
  }

  state.randomEventCooldowns[chosen.id] = state.week + (chosen.cooldownWeeks || 14);
  return {
    id: chosen.id,
    week: state.week,
    resolved: false,
    chosenId: null,
    succeeded: null,
    outcomeEn: null,
    outcomeUk: null
  };
}

/**
 * Pure deterministic 7-day weekly simulation step.
 */
export function advanceWeek(inputState) {
  if (inputState.challengeCompleted) {
    return { state: cloneState(inputState), report: inputState.reports[inputState.reports.length - 1] || null };
  }

  const state = cloneState(inputState);
  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  const season = getSeasonForWeek(state.week);
  const team = getTeamLevels(state);

  const weekStartDay = state.day;
  ensureLedger(state);
  const periodStartBalanceBeforeSettlement = state.ledger.periodStartBalanceCents;
  const planningLedgerSnapshot = { ...state.ledger.currentPeriod };
  const openingBalanceCents = state.treasuryCents; // Balance right after planning actions, entering 7-day settlement
  const prevPop = state.company.popularity;
  const prevStab = state.company.stability;
  const prevInfraScore = state.historicalMetrics?.lastInfraScore ?? computeInfrastructureScore(state);
  const startBurnoutByAdmin = Object.fromEntries(state.admins.map((a) => [a.id, a.burnout]));

  const masterRng = new SeededRng(state.rngState);
  const weekSeed = masterRng.nextUint32();
  state.rngState = masterRng.state;

  // Supertech multipliers (fictional)
  const stLvls = state.research?.supertechLevels || {};
  const quantumMainMult = stLvls.quantum_core > 0 ? 1 + 4.0 * Math.log2(1 + stLvls.quantum_core) : 1.0;
  const cryoThermalFactor = stLvls.cryo_cooling > 0 ? Math.max(0.15, 1 / (1 + 1.5 * Math.log2(1 + stLvls.cryo_cooling))) : 1.0;
  const photonNetMult = stLvls.photon_network > 0 ? 1 + 5.0 * Math.log2(1 + stLvls.photon_network) : 1.0;
  const fusionBlackoutFactor = stLvls.fusion_reactor > 0 ? Math.max(0.15, 1 / (1 + 2.0 * Math.log2(1 + stLvls.fusion_reactor))) : 1.0;
  const dimStorageIoMult = stLvls.dimensional_storage > 0 ? 1 + 2.0 * Math.log2(1 + stLvls.dimensional_storage) : 1.0;

  // GPU auxiliary pool boosts media production quality ONLY (never direct Vanilla TPS!)
  const totalGpuAux = state.hosts
    .filter((h) => h.status === 'running')
    .reduce((acc, h) => acc + (HARDWARE_PARTS.gpu.tiers[h.parts.gpu]?.auxScore || 1), 0);

  // Technician auto-repairs minor wear every week!
  if (team.techPower > 0) {
    const autoRepair = Math.min(14, 3 + team.techLevel * 2.2);
    for (const h of state.hosts) {
      if (h.status !== 'failed') h.condition = quantize(clampNum(h.condition + autoRepair, 10, 100), 1);
    }
  }

  // Collect queued media + auto-generated Media Team releases
  const queuedMedia = (state.pendingActions || []).filter((a) => a.type === 'media_release');
  let autoVideosCount = 0;
  if (team.mediaLevel > 0 && state.liabilities.arrearsCents === 0) {
    autoVideosCount = team.mediaLevel >= 4 ? 2 : 1;
    const targetSrv = state.logicalServers.find((s) => s.status === 'running') || state.logicalServers[0];
    for (let i = 0; i < autoVideosCount; i++) {
      queuedMedia.push({
        type: 'media_release',
        id: allocateNextId(state, 'med'),
        format: i === 0 ? 'tiktok' : 'youtube',
        title: i === 0 ? `${targetSrv?.name || state.company.name} Clips W${state.week}` : `Weekly Showcase W${state.week}`,
        targetServerId: 'network',
        costCents: 0,
        delegatedToStaff: true,
        automated: true,
        reachBase: 55 + team.mediaLevel * 18,
        retentionWeight: i === 0 ? 0.35 : 0.72,
        viralChance: 0.05 + team.mediaLevel * 0.014,
        evaluation: { qualityScore: Math.min(92, 58 + team.mediaLevel * 7) }
      });
    }
  }

  const incomeBreakdown = { donationsCents: 0, cosmeticsCents: 0, membershipsCents: 0, sponsorsCents: 0, giftsCents: 0 };
  let legacyEventSpentCents = 0;
  let scheduledEventRecognizedCents = 0;
  const incidentsLog = [];
  const heldEventsReport = [];
  const mediaOutcomesReport = [];
  const highlightsEn = [];
  const highlightsUk = [];

  // Process media releases
  const mediaReachByServer = {};
  const mediaRetentionByServer = {};
  for (const m of queuedMedia) {
    const mRng = createSubstream(weekSeed, 'media_v2', m.id);
    const gpuBonus = 1 + Math.min(0.30, Math.log2(1 + totalGpuAux) * 0.09);
    const qualityFactor = (m.evaluation?.qualityScore || 58) / 58;
    const isViral = mRng.nextFloat() < ((m.viralChance || 0.05) * qualityFactor);
    const viralMult = isViral ? mRng.nextRange(2.6, 5.5) : 1.0;

    const views = Math.max(80, Math.round((m.reachBase || 60) * 26 * qualityFactor * gpuBonus * viralMult * mRng.nextRange(0.75, 1.3)));
    const likes = Math.round(views * mRng.nextRange(0.04, 0.12) * qualityFactor);
    const reachUnits = (views / 380) * (1 + (m.retentionWeight || 0.4) * 0.35);

    const targets = m.targetServerId === 'network'
      ? state.logicalServers.filter((s) => s.status === 'running')
      : state.logicalServers.filter((s) => s.id === m.targetServerId && s.status === 'running');
    const share = targets.length > 0 ? 1 / targets.length : 0;
    for (const ts of targets) {
      mediaReachByServer[ts.id] = (mediaReachByServer[ts.id] || 0) + reachUnits * share;
      mediaRetentionByServer[ts.id] = (mediaRetentionByServer[ts.id] || 0) + (m.retentionWeight || 0.4) * 2.4 * share;
    }

    const rec = {
      id: m.id,
      week: state.week,
      title: m.title,
      format: m.format,
      automated: Boolean(m.automated),
      delegatedToStaff: Boolean(m.delegatedToStaff),
      views,
      likes,
      viral: isViral
    };
    mediaOutcomesReport.push(rec);
    state.mediaHistory.push(rec);
    state.statistics.totalMediaCreated = (state.statistics.totalMediaCreated || 0) + 1;

    if (isViral) {
      state.statistics.lastVisualEvent = { type: 'viral', week: state.week };
      highlightsEn.push(`Your ${m.format.toUpperCase()} "${m.title}" went viral with ${views.toLocaleString()} simulated views!`);
      highlightsUk.push(`Ваш ${m.format.toUpperCase()} «${m.title}» завірусився — ${views.toLocaleString()} переглядів!`);
    }
  }
  if (autoVideosCount > 0) {
    highlightsEn.push(`Your Media Team automatically published ${autoVideosCount} video${autoVideosCount > 1 ? 's' : ''} this week.`);
    highlightsUk.push(`Ваша Медіакоманда автоматично випустила ${autoVideosCount} відео цього тижня.`);
  }
  if (state.mediaHistory.length > HISTORY_LIMITS.mediaHistory) {
    state.mediaHistory = state.mediaHistory.slice(-HISTORY_LIMITS.mediaHistory);
  }

  // Active campaigns reach
  const adReachByServer = {};
  const activeAds = state.liabilities.arrearsCents > 0 ? [] : (state.activeCampaigns || []);
  const repeatCount = {};
  for (const c of activeAds) {
    repeatCount[c.packageId] = (repeatCount[c.packageId] || 0) + 1;
    const satMult = 1 / (1 + (repeatCount[c.packageId] - 1) * 0.25);
    const weeklyReach = ((c.reachBase || 60) / Math.max(1, c.totalWeeks || 1)) * satMult * (1 + team.mediaPower * 0.08);
    const targets = c.targetServerId === 'network'
      ? state.logicalServers.filter((s) => s.status === 'running')
      : state.logicalServers.filter((s) => s.id === c.targetServerId && s.status === 'running');
    const share = targets.length > 0 ? 1 / targets.length : 0;
    for (const ts of targets) adReachByServer[ts.id] = (adReachByServer[ts.id] || 0) + weeklyReach * share;
  }

  const modEffectsByServer = {};
  const srvAcc = {};
  for (const s of state.logicalServers) {
    modEffectsByServer[s.id] = computeServerModEffects(s);
    srvAcc[s.id] = {
      serverId: s.id,
      name: s.name,
      startMembers: getTotalServerMembers(s),
      arrivals: 0,
      returning: 0,
      departures: 0,
      deniedJoins: 0,
      tpsSum: 0,
      tpsMin: 20,
      msptSum: 0,
      msptPeak: 0,
      pingSum: 0,
      ramPeakGb: 0,
      netMbpsPeak: 0,
      onlineAvgSum: 0,
      onlinePeak: 0,
      uptimeDays: 0,
      outageDays: 0,
      revenueCents: 0,
      bottleneckCounts: { cpu: 0, ram: 0, disk: 0, network: 0, slots: 0, thermal: 0 }
    };
  }

  const rivalsList = Array.isArray(state.rivals) ? state.rivals : [];
  const avgRivalPop = rivalsList.length > 0
    ? rivalsList.reduce((acc, r) => acc + r.popularity, 0) / rivalsList.length
    : 55;
  const rivalCompFactor = clampNum(1.16 - (avgRivalPop / 225) * diff.competitionPressure, 0.58, 1.16);

  // =========================================================================
  // 7-DAY DETERMINISTIC LOOP
  // =========================================================================
  for (let d = 0; d < DAYS_PER_WEEK; d++) {
    const dayIndex = weekStartDay + d;
    const dayRng = createSubstream(weekSeed, 'day_v2', dayIndex);

    const hostDailyOutage = {};
    const serverDailyMod = {};

    for (const host of state.hosts) {
      hostDailyOutage[host.id] = { outageFrac: 0, thermalPenaltyMs: 0, pingSpikeMs: 0 };
      if (host.status !== 'running') {
        hostDailyOutage[host.id].outageFrac = 1;
        continue;
      }

      const drawW = getHostPowerDrawWatts(host);
      const coolCapW = HARDWARE_PARTS.cooling.tiers[host.parts.cooling]?.thermalWatts || 220;
      const thermalRatio = (drawW / Math.max(50, coolCapW)) * cryoThermalFactor;
      const powerRatio = drawW / Math.max(100, getHostPowerCapacityWatts(host));

      if (thermalRatio > 0.96) hostDailyOutage[host.id].thermalPenaltyMs = quantize((thermalRatio - 0.96) * 16, 2);
      if (powerRatio > 1.0) hostDailyOutage[host.id].thermalPenaltyMs += quantize((powerRatio - 1.0) * 22, 2);

      const earlyGuard = (state.difficulty === 'easy' && state.week <= 4) ? 0.25 : 1.0;
      const techShield = Math.max(0.32, 1 - team.techPower * 0.16);

      // Power blackout mitigated by UPS + Fusion
      const upsMit = HARDWARE_PARTS.ups.tiers[host.parts.ups]?.outageMitigation || 0;
      if (dayRng.nextFloat() < 0.006 * diff.incidentFactor * earlyGuard * fusionBlackoutFactor) {
        const outFrac = quantize(0.60 * (1 - upsMit), 2);
        if (outFrac >= 0.08) {
          hostDailyOutage[host.id].outageFrac = Math.max(hostDailyOutage[host.id].outageFrac, outFrac);
          incidentsLog.push({ day: dayIndex, type: 'blackout', hostId: host.id, outageFrac: outFrac });
        }
      }

      // Wear / thermal fault
      const wearRisk = ((100 - host.condition) / 100) * 0.038 + Math.max(0, thermalRatio - 0.88) * 0.055;
      if (dayRng.nextFloat() < wearRisk * diff.incidentFactor * earlyGuard * techShield) {
        const outFrac = quantize(dayRng.nextRange(0.18, 0.48), 2);
        hostDailyOutage[host.id].outageFrac = Math.max(hostDailyOutage[host.id].outageFrac, outFrac);
        host.condition = clampNum(host.condition - dayRng.nextRange(3, 8), 10, 100);
        incidentsLog.push({ day: dayIndex, type: 'thermal_fault', hostId: host.id, outageFrac: outFrac });
      }
    }

    // Scheduled Custom Community Events (strict 30-day validation!)
    const activeEventToday = {};
    for (const srv of state.logicalServers) {
      serverDailyMod[srv.id] = { demandMult: 1 };
      const pe = srv.pendingEvent;
      if (pe && pe.startDay === dayIndex) {
        if (dayIndex - (srv.lastEventStartDay ?? -100) < EVENT_COOLDOWN_DAYS) {
          if (pe.reservationId) state.reservations = state.reservations.filter((r) => r.id !== pe.reservationId);
          srv.pendingEvent = null;
          continue;
        }
        if (pe.reservationId) state.reservations = state.reservations.filter((r) => r.id !== pe.reservationId);
        if (pe.budgetCents > 0) {
          scheduledEventRecognizedCents += pe.budgetCents;
          if (!pe.paidUpfront) {
            const paid = Math.min(Math.max(0, state.treasuryCents), pe.budgetCents);
            state.treasuryCents = clampMoneyCents(state.treasuryCents - paid);
            legacyEventSpentCents += paid;
          }
        }
        srv.lastEventStartDay = dayIndex;
        srv.pendingEvent = null;
        activeEventToday[srv.id] = pe;
        serverDailyMod[srv.id].demandMult *= (1.30 + (pe.evaluation?.score || 55) / 200);
      }
    }

    // Host-level resource simulation
    const hostAssigned = {};
    for (const h of state.hosts) hostAssigned[h.id] = [];
    for (const s of state.logicalServers) {
      if (s.status === 'running' && hostAssigned[s.hostId]) hostAssigned[s.hostId].push(s);
    }

    const dailyMetrics = {};
    for (const host of state.hosts) {
      const runningSrvs = hostAssigned[host.id] || [];
      if (runningSrvs.length === 0) continue;

      const hostCpu = HARDWARE_PARTS.cpu.tiers[host.parts.cpu];
      const hostRamGb = getHostRamCapacityGb(host);
      const hostDiskCapGb = getHostStorageCapacityGb(host, state);
      const hostStorage = HARDWARE_PARTS.storage.tiers[host.parts.storage];
      const hostNet = HARDWARE_PARTS.network.tiers[host.parts.network];
      const hostOutage = hostDailyOutage[host.id];

      const effMainThread = hostCpu.mainThread * quantumMainMult;
      const effCores = hostCpu.cores * (stLvls.quantum_core > 0 ? 1 + 0.5 * stLvls.quantum_core : 1);
      const effNetMbps = hostNet.mbps * photonNetMult;
      const orbitalPing = host.site === 'orbital' ? 40 : 0;

      let hostRamDemand = 0;
      let hostDiskUsed = 0;
      let hostNetDemand = 0;
      let hostThreads = 0;

      for (const s of state.logicalServers) {
        if (s.hostId === host.id) hostDiskUsed += (s.world.sizeGb || 0.5) + (s.world.backupSizeGb || 0);
      }

      const prePass = {};
      for (const srv of runningSrvs) {
        const modFx = modEffectsByServer[srv.id];
        const totalMembers = getTotalServerMembers(srv);
        const satNorm = clampNum(srv.satisfaction / 100, 0.2, 1.0);
        const activeMembers = Math.round(totalMembers * clampNum(0.38 + satNorm * 0.34, 0.38, 0.72));
        const concAvg = clampNum(0.14 + (srv.noveltyScore / 100) * 0.12, 0.12, 0.30);
        const concPeak = clampNum(concAvg * 1.55, 0.20, 0.45);
        const evMult = serverDailyMod[srv.id]?.demandMult || 1.0;

        const rawAvg = activeMembers * concAvg * season.demandFactor * evMult;
        const rawPeak = activeMembers * concPeak * season.demandFactor * evMult;

        // Auto-expand maxPlayers gently with hardware so player never gets bogged down in slider micro
        const autoCap = Math.max(srv.settings.maxPlayers || 24, Math.round(hostCpu.cores * 12 + hostRamGb * 4));
        const isUp = hostOutage.outageFrac < 0.99;
        const admittedAvg = isUp ? Math.min(autoCap, rawAvg) * (1 - hostOutage.outageFrac) : 0;
        const admittedPeak = isUp ? Math.min(autoCap, Math.ceil(rawPeak)) : 0;
        const deniedJoins = isUp ? Math.max(0, Math.round(rawPeak - autoCap)) : Math.round(rawPeak);

        const vd = srv.settings.viewDistance || 10;
        const sd = srv.settings.simulationDistance || 8;
        const overlap = admittedPeak <= 1 ? 1.0 : Math.max(0.38, 1 - Math.log10(admittedPeak) * 0.26);
        const loadedChunks = Math.round(admittedPeak * Math.pow(2 * vd + 1, 2) * overlap * 0.24);
        const tickingChunks = Math.round(admittedPeak * Math.pow(2 * sd + 1, 2) * overlap * 0.21);

        const explorerShare = totalMembers > 0 ? (srv.cohorts.explorers?.members || 0) / totalMembers : 0.15;
        const pregenRatio = clampNum((srv.world.pregeneratedChunks || 0) / Math.max(2000, (srv.world.exploredChunks || 1200) + 1500), 0, 0.82);
        const newChunksGen = Math.round(admittedAvg * (0.25 + explorerShare * 0.85) * 16 * (1 - pregenRatio));
        const pregenDone = Math.min(srv.world.pregenQueueChunks || 0, Math.round(360 * (1 + modFx.pregenBonus) * Math.min(4, effCores / 2)));

        const loaderDef = SERVER_LOADERS[srv.loader] || SERVER_LOADERS.vanilla;
        const rawRamGb = 0.60 + loaderDef.baseRamOverheadGb + admittedPeak * 0.036 + loadedChunks * 0.00036 + modFx.ramLoadGb;
        const effRamGb = quantize(rawRamGb * (1 - modFx.ramReduction), 3);

        const rawNetMbps = admittedPeak * (0.35 + vd * 0.04) + newChunksGen * 0.014 + modFx.networkLoadMbps;
        const effNetMbpsDemand = quantize(rawNetMbps * (1 - modFx.networkReduction), 2);

        hostRamDemand += effRamGb;
        hostNetDemand += effNetMbpsDemand;
        hostThreads += 1.0 + (newChunksGen > 40 ? 0.4 : 0.12);

        prePass[srv.id] = {
          totalMembers, activeMembers, admittedAvg, admittedPeak, deniedJoins,
          loadedChunks, tickingChunks, newChunksGen, pregenDone, effRamGb, effNetMbpsDemand
        };
      }

      const hostRamPressure = hostRamDemand / Math.max(0.5, hostRamGb);
      const hostDiskPressure = hostDiskUsed / Math.max(1, hostDiskCapGb);
      const hostNetCong = hostNetDemand / Math.max(1, effNetMbps);
      const mcContention = Math.max(0, (hostThreads / Math.max(1, effCores)) - 0.85);
      const ioSpeed = hostStorage.ioSpeed * dimStorageIoMult;

      for (const srv of runningSrvs) {
        const p = prePass[srv.id];
        const modFx = modEffectsByServer[srv.id];
        const loaderDef = SERVER_LOADERS[srv.loader] || SERVER_LOADERS.vanilla;
        const entities = p.admittedPeak * 17;
        const redstoneWork = p.admittedPeak * 0.42 * (1 - modFx.redstoneReduction);
        const genWork = (p.newChunksGen * 0.052 + p.pregenDone * 0.01) * (1 - modFx.genReduction);

        const rawMainMs = 7.0 + loaderDef.baseCpuOverhead + p.admittedPeak * 0.80 +
          p.tickingChunks * 0.008 + entities * 0.02 + redstoneWork + genWork +
          modFx.cpuLoad * (0.35 + Math.min(1.1, p.admittedPeak / 20));

        const techCpuRed = Math.min(0.12, team.techPower * 0.035);
        const manualOptRed = (srv.optimizationBoostWeeks || 0) > 0 ? 0.05 : 0;
        const totalCpuEff = Math.min(
          OPTIMIZATION_CAPS.maxCombinedCpuReduction,
          1 - (1 - modFx.cpuReduction) * (1 - techCpuRed) * (1 - manualOptRed)
        );
        const scaledMainMs = (rawMainMs / Math.max(0.5, effMainThread)) * (1 - totalCpuEff);

        const effRamPress = Math.max(hostRamPressure, p.effRamGb / Math.max(0.5, srv.allocatedRamGb));
        let gcMs = effRamPress > 0.88 ? (effRamPress - 0.88) * 50 : 0;
        let oomOutage = effRamPress > 1.12 ? clampNum((effRamPress - 1.12) * 0.85, 0.14, 0.72) : 0;

        let ioMs = ((p.newChunksGen * 0.014 + p.pregenDone * 0.004) * (1 - (modFx.storageReduction || 0))) / Math.max(0.5, ioSpeed);
        const diskFullBlock = hostDiskPressure > 0.95;
        if (diskFullBlock) ioMs += 16;

        const totalMspt = quantize(Math.max(2, scaledMainMs + mcContention * 15 + gcMs + ioMs + hostOutage.thermalPenaltyMs), 2);
        const finalOutage = clampNum(hostOutage.outageFrac + oomOutage, 0, 1);
        const tps = finalOutage >= 0.98 ? 0 : quantize(Math.min(20, 1000 / Math.max(1, totalMspt)), 2);

        const congMs = hostNetCong > 0.65 ? Math.min(420, Math.pow(hostNetCong - 0.65, 1.6) * 140) : hostNetCong * 12;
        const pingMs = Math.round(hostNet.basePingMs + orbitalPing + congMs + hostOutage.pingSpikeMs + dayRng.nextRange(-3, 4));

        const acc = srvAcc[srv.id];
        if (tps < 17.5 && scaledMainMs >= gcMs) acc.bottleneckCounts.cpu++;
        if (effRamPress > 0.88) acc.bottleneckCounts.ram++;
        if (diskFullBlock || hostDiskPressure > 0.85) acc.bottleneckCounts.disk++;
        if (hostNetCong > 0.78 || pingMs > 110) acc.bottleneckCounts.network++;
        if (p.deniedJoins > 0) acc.bottleneckCounts.slots++;
        if (hostOutage.thermalPenaltyMs > 2) acc.bottleneckCounts.thermal++;

        dailyMetrics[srv.id] = { ...p, mspt: totalMspt, tps, pingMs, effRamPress, diskFullBlock, finalOutage };
      }

      // Daily wear
      const util = clampNum(hostThreads / Math.max(1, effCores), 0.1, 1.4);
      const drawW = getHostPowerDrawWatts(host);
      const coolCapW = HARDWARE_PARTS.cooling.tiers[host.parts.cooling]?.thermalWatts || 220;
      const heat = Math.max(0.5, (drawW / Math.max(50, coolCapW)) * cryoThermalFactor);
      const techCare = Math.max(0.3, 1 - team.techPower * 0.16);
      const dailyWear = (0.16 + util * 0.20) * heat * techCare;
      host.condition = quantize(clampNum(host.condition - dailyWear, 10, 100), 2);
      host.wearAccumulated = quantize((host.wearAccumulated || 0) + dailyWear, 2);
    }

    // Community, Custom Events & Revenue
    for (const srv of state.logicalServers) {
      if (srv.status === 'archived') continue;
      const acc = srvAcc[srv.id];
      const m = dailyMetrics[srv.id];
      const modFx = modEffectsByServer[srv.id];
      const isRunning = srv.status === 'running' && m;

      let eventAttract = 0;
      let eventSat = 0;
      let eventRep = 0;
      const heldEvt = activeEventToday[srv.id];
      if (heldEvt) {
        const baseScore = heldEvt.evaluation?.score || 55;
        const tpsQual = isRunning ? clampNum(m.tps / 20, 0, 1) : 0;
        const modBoost = Math.min(14, team.modLevel * 3.5 + (heldEvt.delegatedToStaff ? 4 : 0));
        const burnPen = heldEvt.delegatedToStaff ? 0 : (heldEvt.organizerBurnoutAtPrep >= 80 ? 15 : heldEvt.organizerBurnoutAtPrep >= 50 ? 7 : 0);
        const actualScore = Math.round(clampNum((baseScore * 0.78 + modBoost - burnPen + dayRng.nextRange(-6, 7)) * (0.35 + 0.65 * tpsQual) * (isRunning ? (1 - m.finalOutage) : 0), 5, 100));
        const succeeded = actualScore >= 54;
        eventAttract = succeeded ? (actualScore - 38) * 0.18 : 0;
        eventSat = succeeded ? (actualScore - 46) * 0.18 : -(54 - actualScore) * 0.20;
        eventRep = succeeded ? (actualScore - 48) * 0.15 : -(54 - actualScore) * 0.10;
        const turnout = isRunning ? Math.max(2, Math.round(m.admittedPeak * 0.92)) : 0;

        const evtRec = {
          id: heldEvt.id,
          serverId: srv.id,
          serverName: srv.name,
          title: heldEvt.title,
          description: heldEvt.description,
          category: heldEvt.category,
          day: dayIndex,
          week: state.week,
          budgetCents: heldEvt.budgetCents,
          actualScore,
          succeeded,
          turnout,
          nextEligibleDay: dayIndex + EVENT_COOLDOWN_DAYS
        };
        heldEventsReport.push(evtRec);
        state.eventHistory.push(evtRec);
        state.statistics.totalEventsHeld = (state.statistics.totalEventsHeld || 0) + 1;
        highlightsEn.push(`Community event "${heldEvt.title}" on ${srv.name} scored ${actualScore}/100 (${turnout} players joined)!`);
        highlightsUk.push(`Івент «${heldEvt.title}» на ${srv.name} отримав ${actualScore}/100 (${turnout} учасників)!`);
      }

      const tps = isRunning ? m.tps : 0;
      const pingMs = isRunning ? m.pingMs : 999;
      const outageFrac = isRunning ? m.finalOutage : 1;
      const styleDef = SERVER_STYLES[srv.style] || SERVER_STYLES.smp;
      const modShield = Math.min(20, team.modPower * 5.2);
      const vanillaBonus = srv.loader === 'vanilla' ? 6.5 : 0;

      let satWeighted = 0;
      let endMembers = 0;
      for (const cid of COHORT_IDS) {
        const cohort = srv.cohorts[cid];
        const prof = COHORT_PROFILES[cid];
        const styleFit = styleDef.cohortFit[cid] || 0.7;
        const modAppeal = Math.min(30, (modFx.cohortAppeal[cid] || 0) + modFx.varietyBonus * 0.35);

        let targetSat = 57 + styleFit * 16 + modAppeal * 0.45 + vanillaBonus + (srv.freshness - 50) * 0.16 +
          modShield * 0.55 + eventSat + (mediaRetentionByServer[srv.id] || 0);

        if (!isRunning) targetSat -= 36;
        else {
          if (tps < 19) targetSat -= (19 - tps) * 3.1 * prof.tpsWeight;
          if (pingMs > 80) targetSat -= ((pingMs - 80) / 15) * prof.pingWeight;
          targetSat -= outageFrac * 40;
        }
        targetSat = clampNum(targetSat, 5, 100);
        cohort.satisfaction = quantize(cohort.satisfaction + (targetSat - cohort.satisfaction) * 0.20, 2);

        const popFactor = clampNum(Math.pow((state.company.popularity || 56) / 68, 1.35), 0.20, 1.75);
        const freshFactor = clampNum(0.35 + (srv.freshness / 100) * 0.90, 0.30, 1.35);
        const satWord = srv.satisfaction >= 68 ? 1.0 + (srv.satisfaction - 68) / 75 : Math.max(0.20, srv.satisfaction / 68);
        const organicBase = (0.08 + Math.min(0.42, Math.log2(1 + cohort.members + 1) * 0.052)) *
          styleFit * (1 + (modAppeal + modFx.varietyBonus * 0.4) / 52) * satWord;

        const dailyAd = ((adReachByServer[srv.id] || 0) / DAYS_PER_WEEK) * (styleFit / 6.2) * 0.15;
        const dailyMedia = ((mediaReachByServer[srv.id] || 0) / DAYS_PER_WEEK) * (styleFit / 6.2) * 0.16;
        const dailyEvt = eventAttract * (styleFit / 6.2);
        const convPen = !isRunning ? 0.05 : (tps < 15 || state.company.popularity < 35) ? 0.35 : 1.0;

        const arrInt = Math.max(0, (organicBase + (dailyAd + dailyMedia + dailyEvt) * convPen) * popFactor * freshFactor * season.demandFactor * rivalCompFactor);
        const arrivals = isRunning ? dayRng.roundStochastic(arrInt) : 0;

        const retRate = isRunning && cohort.exMembers > 0 && cohort.satisfaction > 66 ? (0.01 + (eventAttract > 0 ? 0.08 : 0)) * (cohort.satisfaction / 100) : 0;
        const returning = Math.min(cohort.exMembers, dayRng.roundStochastic(cohort.exMembers * retRate));

        const disMult = cohort.satisfaction >= 73 ? 0.46 : 1 + Math.pow((73 - cohort.satisfaction) / 24, 1.7) * 2.6;
        const staleMult = srv.freshness < 45 ? 1 + (45 - srv.freshness) / 48 : 1.0;
        const retShield = Math.max(0.48, 1 - modShield / 48);
        const churnInt = cohort.members * 0.0052 * diff.churnSensitivity * disMult * staleMult * (isRunning ? 1 + outageFrac * 2.5 : 2.3) * retShield * (1 / rivalCompFactor);
        const departures = Math.min(cohort.members + arrivals + returning, dayRng.roundStochastic(churnInt));

        cohort.members = cohort.members + arrivals + returning - departures;
        cohort.exMembers = Math.min(100000, Math.max(0, cohort.exMembers - returning + departures));

        acc.arrivals += arrivals;
        acc.returning += returning;
        acc.departures += departures;
        srv.uniqueJoinsTotal = (srv.uniqueJoinsTotal || 0) + arrivals;
        satWeighted += cohort.satisfaction * Math.max(1, cohort.members);
        endMembers += cohort.members;
      }

      srv.satisfaction = endMembers > 0
        ? quantize(satWeighted / endMembers, 1)
        : quantize(COHORT_IDS.reduce((a, id) => a + srv.cohorts[id].satisfaction, 0) / COHORT_IDS.length, 1);

      const repTarget = clampNum(srv.satisfaction * 0.92 + (isRunning && tps >= 18 ? 6 : -8) + eventRep * 2, 5, 100);
      srv.reputation = quantize(clampNum(srv.reputation + (repTarget - srv.reputation) * 0.07 + eventRep * 0.35, 0, 100), 1);

      // World growth & calibrated v0.2.0 revenue (smooth, sustainable pacing for 26w/52w/Sandbox!)
      if (isRunning) {
        if (!m.diskFullBlock) {
          srv.world.exploredChunks = (srv.world.exploredChunks || 1200) + m.newChunksGen;
          srv.world.pregeneratedChunks = (srv.world.pregeneratedChunks || 0) + m.pregenDone;
          srv.world.pregenQueueChunks = Math.max(0, (srv.world.pregenQueueChunks || 0) - m.pregenDone);
          const diskOptFactor = 1 - (modFx.storageReduction || 0) * 0.5;
          srv.world.sizeGb = quantize((srv.world.sizeGb || 0.6) + ((m.newChunksGen + m.pregenDone) * 0.00018 + m.admittedAvg * 0.0005) * diskOptFactor, 3);
        }
        if (d === 6 && !m.diskFullBlock) {
          srv.world.backupsCount = Math.min(3, (srv.world.backupsCount || 0) + 1);
          srv.world.backupSizeGb = quantize(srv.world.backupsCount * srv.world.sizeGb * 0.5, 2);
          srv.world.lastBackupDay = dayIndex;
        }

        // Revenue uses gentle sub-linear scaling at huge populations so late-game stays strategic (no trivial $10M by week 50!)
        const activeM = m.activeMembers;
        if (activeM > 0) {
          const satMult = clampNum(0.38 + (srv.satisfaction / 100) * 0.88, 0.25, 1.28);
          const popMult = clampNum(0.58 + ((state.company.popularity || 56) / 100) * 0.65, 0.45, 1.25);
          // Effective paying base scales cleanly linearly up to 60 active, then smoothly sub-linearly
          const effectiveBase = activeM <= 60 ? activeM : 60 + Math.pow(activeM - 60, 0.84) * 1.15;
          const dailyPerBaseDollars = (11.8 / DAYS_PER_WEEK) * satMult * popMult * season.spendFactor * diff.revenueFactor;
          const grossDayCents = Math.round(effectiveBase * dailyPerBaseDollars * 100 * dayRng.nextRange(0.88, 1.12));

          const don = Math.round(grossDayCents * 0.44);
          const cos = Math.round(grossDayCents * 0.28);
          const mem = Math.round(grossDayCents * 0.20);
          const spo = activeM >= 40 && state.company.popularity >= 65 ? Math.round(grossDayCents * 0.12) : 0;

          incomeBreakdown.donationsCents += don;
          incomeBreakdown.cosmeticsCents += cos;
          incomeBreakdown.membershipsCents += mem;
          incomeBreakdown.sponsorsCents += spo;
          acc.revenueCents += don + cos + mem + spo;
        }

        acc.tpsSum += m.tps;
        acc.tpsMin = Math.min(acc.tpsMin, m.tps);
        acc.msptSum += m.mspt;
        acc.msptPeak = Math.max(acc.msptPeak, m.mspt);
        acc.pingSum += m.pingMs;
        acc.ramPeakGb = Math.max(acc.ramPeakGb, m.effRamGb);
        acc.netMbpsPeak = Math.max(acc.netMbpsPeak, m.effNetMbpsDemand || 0);
        acc.onlineAvgSum += m.admittedAvg;
        acc.onlinePeak = Math.max(acc.onlinePeak, m.admittedPeak);
        acc.deniedJoins += m.deniedJoins;
        acc.uptimeDays += (1 - m.finalOutage);
        acc.outageDays += m.finalOutage;
      } else {
        acc.tpsMin = 0;
        acc.outageDays += 1;
      }
    }
  } // end 7-day loop

  if (state.eventHistory.length > HISTORY_LIMITS.eventHistory) {
    state.eventHistory = state.eventHistory.slice(-HISTORY_LIMITS.eventHistory);
  }

  state.activeCampaigns = (state.activeCampaigns || [])
    .map((c) => ({ ...c, weeksRemaining: c.weeksRemaining - 1 }))
    .filter((c) => c.weeksRemaining > 0);

  for (const srv of state.logicalServers) {
    if ((srv.optimizationBoostWeeks || 0) > 0) srv.optimizationBoostWeeks -= 1;
    for (const m of srv.mods || []) m.noveltyRemaining = quantize((m.noveltyRemaining || 0) * 0.84, 2);
    const modFx = computeServerModEffects(srv);
    const heldOk = heldEventsReport.some((e) => e.serverId === srv.id && e.succeeded);
    const mediaOk = mediaOutcomesReport.length > 0;
    srv.noveltyScore = quantize(clampNum(10 + modFx.noveltyContribution + (heldOk ? 24 : 0) + (mediaOk ? 8 : 0), 5, 100), 1);
    srv.freshness = quantize(clampNum(srv.freshness * 0.93 + (heldOk ? 22 : 0) + (mediaOk ? 6 : 0) + srv.noveltyScore * 0.06, 18, 100), 1);
  }

  // =========================================================================
  // WEEKLY FINANCIAL SETTLEMENT (EXACT INTEGER-CENT RECONCILIATION)
  // =========================================================================
  const totalRevenueCents = incomeBreakdown.donationsCents + incomeBreakdown.cosmeticsCents +
    incomeBreakdown.membershipsCents + incomeBreakdown.sponsorsCents + incomeBreakdown.giftsCents;

  state.treasuryCents = clampMoneyCents(state.treasuryCents + totalRevenueCents);
  state.ledger.cumulativeRevenueCents = clampMoneyCents((state.ledger.cumulativeRevenueCents || 0) + totalRevenueCents);

  const recurring = computeRecurringCostBreakdown(state);
  const priorArrearsCents = Math.max(0, state.liabilities.arrearsCents || 0);
  const serviceScalingDueCents = recurring.serviceScalingCents || 0;
  const upkeepTotalCents = recurring.totalCents - recurring.payrollCents - serviceScalingDueCents;
  const totalBillsCents = priorArrearsCents + recurring.totalCents;

  const availPay = Math.max(0, state.treasuryCents);
  const debtRepaidCents = Math.min(availPay, priorArrearsCents);
  const remAfterDebt = availPay - debtRepaidCents;
  const salariesPaidCents = Math.min(remAfterDebt, recurring.payrollCents);
  const remAfterSalaries = remAfterDebt - salariesPaidCents;
  const upkeepPaidCents = Math.min(remAfterSalaries, upkeepTotalCents);
  const remAfterUpkeep = remAfterSalaries - upkeepPaidCents;
  const serviceScalingPaidCents = Math.min(remAfterUpkeep, serviceScalingDueCents);
  const paidRecurringCents = debtRepaidCents + salariesPaidCents + upkeepPaidCents + serviceScalingPaidCents;

  state.treasuryCents = clampMoneyCents(state.treasuryCents - paidRecurringCents);
  const unpaidTotalCents = Math.max(0, totalBillsCents - paidRecurringCents);

  if (unpaidTotalCents === 0) {
    state.liabilities.arrearsCents = 0;
    state.liabilities.bankruptcyWeeks = 0;
  } else {
    state.liabilities.arrearsCents = clampMoneyCents(unpaidTotalCents);
    state.liabilities.bankruptcyWeeks = (state.liabilities.bankruptcyWeeks || 0) + 1;
    state.activeCampaigns = [];
    highlightsEn.push(`Cash crunch: $${(state.liabilities.arrearsCents / 100).toFixed(0)} in unpaid bills. Sell spare upgrades or trim payroll to recover!`);
    highlightsUk.push(`Нестача коштів: $${(state.liabilities.arrearsCents / 100).toFixed(0)} боргу. Продавайте зайві апгрейди або зменште штат!`);
  }

  const operatingExpensesCents = recurring.totalCents + scheduledEventRecognizedCents;
  const operatingProfitCents = totalRevenueCents - operatingExpensesCents;
  const settlementBalanceChangeCents = clampMoneyCents(state.treasuryCents - openingBalanceCents);
  state.ledger.cumulativeExpensesCents = clampMoneyCents(
    (state.ledger.cumulativeExpensesCents || 0) + paidRecurringCents + legacyEventSpentCents
  );

  // =========================================================================
  // BURNOUT RECOVERY + ACTION POINT REFRESH + RIVALS
  // =========================================================================
  const endBurnoutByAdmin = {};
  const neuralCalm = (stLvls.neural_admin || 0) > 0 ? 4 : 0;
  for (const admin of state.admins) {
    admin.burnout = clampNum(admin.burnout - (diff.burnoutRecoveryPerWeek + neuralCalm), 0, 100);
    const nextMaxAp = computeAdminMaxAp(state.mode, admin.burnout);
    admin.maxActionPoints = nextMaxAp;
    admin.actionPoints = nextMaxAp;
    admin.ready = false;
    endBurnoutByAdmin[admin.id] = admin.burnout;
  }

  const rivalRng = createSubstream(weekSeed, 'rivals_v2');
  for (const r of state.rivals) {
    const delta = rivalRng.nextInt(-3, 4);
    r.popularity = clampNum(r.popularity + delta, 20, 118);
    r.trend = delta;
  }

  // Per-server summary & high-level Popularity + Stability
  let totalMembersNow = 0;
  let totalActiveNow = 0;
  let totalOnlineAvg = 0;
  let totalOnlinePeak = 0;
  let weightedSatSum = 0;
  let stabilitySum = 0;
  let uptimeSum = 0;
  let totalOutageDays = 0;
  let totalArrivalsWeek = 0;
  let totalDeparturesWeek = 0;
  let activeSrvCount = 0;
  const serverReports = [];

  for (const srv of state.logicalServers) {
    if (srv.status === 'archived') continue;
    activeSrvCount++;
    const acc = srvAcc[srv.id];
    const endMembers = getTotalServerMembers(srv);
    const avgTps = quantize(acc.tpsSum / DAYS_PER_WEEK, 1);
    const avgMspt = quantize(acc.msptSum / DAYS_PER_WEEK, 1);
    const avgPing = Math.round(acc.pingSum / DAYS_PER_WEEK);
    const avgOnline = quantize(acc.onlineAvgSum / DAYS_PER_WEEK, 1);
    const uptimeRatio = quantize(acc.uptimeDays / DAYS_PER_WEEK, 3);
    const activeEst = Math.round(endMembers * clampNum(0.38 + (srv.satisfaction / 100) * 0.34, 0.38, 0.72));
    const stabilityScore = srv.status !== 'running'
      ? 0
      : Math.round(clampNum((avgTps / 20) * 55 + clampNum(1 - Math.max(0, avgPing - 35) / 160, 0, 1) * 20 + uptimeRatio * 25, 0, 100));

    srv.lastMetrics = {
      tpsAvg: avgTps,
      tpsMin: quantize(acc.tpsMin, 1),
      msptAvg: avgMspt,
      msptPeak: quantize(acc.msptPeak, 1),
      pingAvg: avgPing,
      ramPeakGb: quantize(acc.ramPeakGb, 2),
      diskUsedGb: quantize((srv.world.sizeGb || 0) + (srv.world.backupSizeGb || 0), 2),
      netMbps: quantize(acc.netMbpsPeak, 2),
      onlineAvg: avgOnline,
      onlinePeak: acc.onlinePeak,
      activeMembers: activeEst,
      totalMembers: endMembers,
      uptimeRatio,
      stabilityScore,
      deniedJoins: acc.deniedJoins
    };

    totalMembersNow += endMembers;
    totalActiveNow += activeEst;
    totalOnlineAvg += avgOnline;
    totalOnlinePeak += acc.onlinePeak;
    weightedSatSum += srv.satisfaction * Math.max(1, endMembers);
    stabilitySum += stabilityScore;
    uptimeSum += uptimeRatio;
    totalOutageDays += Math.round(acc.outageDays);
    totalArrivalsWeek += acc.arrivals + acc.returning;
    totalDeparturesWeek += acc.departures;

    if (acc.bottleneckCounts.cpu >= 3) {
      state.statistics.lastVisualEvent = { type: 'overload', week: state.week };
      highlightsEn.push(`${srv.name} struggled with CPU lag (${avgTps} TPS) — upgrade Processor or install Optimization mods.`);
      highlightsUk.push(`${srv.name} мав лаги CPU (${avgTps} TPS) — покращіть процесор або додайте оптимізаційні моди.`);
    } else if (acc.bottleneckCounts.ram >= 2) {
      state.statistics.lastVisualEvent = { type: 'overload', week: state.week };
      highlightsEn.push(`${srv.name} hit memory pressure (${srv.lastMetrics.ramPeakGb} GB RAM) — upgrade Memory or add FerriteCore.`);
      highlightsUk.push(`${srv.name} відчув брак пам’яті (${srv.lastMetrics.ramPeakGb} ГБ RAM) — додайте RAM або FerriteCore.`);
    } else if (acc.bottleneckCounts.network >= 2) {
      highlightsEn.push(`Evening ping spiked on ${srv.name} (${avgPing} ms) — upgrade Internet Link or add Krypton.`);
      highlightsUk.push(`Вечірній пінг зріс на ${srv.name} (${avgPing} мс) — покращіть інтернет-канал або додайте Krypton.`);
    }

    serverReports.push({
      serverId: srv.id,
      name: srv.name,
      startMembers: acc.startMembers,
      endMembers,
      arrivals: acc.arrivals,
      returning: acc.returning,
      departures: acc.departures,
      tpsAvg: avgTps,
      msptAvg: avgMspt,
      pingAvg: avgPing,
      ramPeakGb: srv.lastMetrics.ramPeakGb,
      diskUsedGb: srv.lastMetrics.diskUsedGb,
      onlineAvg: avgOnline,
      onlinePeak: acc.onlinePeak,
      stabilityScore,
      satisfaction: srv.satisfaction,
      nextEventEligibleDay: Math.max(weekStartDay + DAYS_PER_WEEK, (srv.lastEventStartDay ?? -100) + EVENT_COOLDOWN_DAYS)
    });
  }

  // Highlight recent player decisions cleanly!
  const tagUkMap = {
    optimization: 'оптимізації',
    technology: 'технологій',
    magic: 'магії',
    adventure: 'пригод',
    worldgen: 'дослідження світу',
    decoration: 'будівництва',
    mobs: 'мобів і боїв',
    food: 'фермерства',
    storage: 'систем зберігання',
    transportation: 'транспорту',
    equipment: 'спорядження',
    multiplayer: 'мультиплеєра',
    content: 'нового контенту'
  };
  for (const pa of state.pendingActions || []) {
    if (pa.type === 'note_mods') {
      const ukTag = tagUkMap[pa.primaryTag] || 'модів';
      highlightsEn.push(`Installed ${pa.count} mod${pa.count > 1 ? 's' : ''} (${pa.sampleTitle}) on ${pa.serverName} — attracted ${pa.primaryTag} fans!`);
      highlightsUk.push(`Встановлено ${pa.count} мод(ів) (${pa.sampleTitle}) на ${pa.serverName} — залучено фанатів ${ukTag}!`);
    } else if (pa.type === 'note_upgrade') {
      highlightsEn.push(`Upgraded ${HARDWARE_PARTS[pa.partId]?.enName || pa.partId} on ${pa.hostName}, improving capacity & reliability.`);
      highlightsUk.push(`Покращено ${HARDWARE_PARTS[pa.partId]?.ukName || pa.partId} на ${pa.hostName} — потужність зросла.`);
    } else if (pa.type === 'note_optimize') {
      highlightsEn.push(`Server tuning on ${pa.serverName} smoothed ticks and queued chunk pre-generation.`);
      highlightsUk.push(`Оптимізація ${pa.serverName} згладила тіки та запустила прегенерацію чанків.`);
    }
  }
  if (state.activeRandomEvent?.resolved && state.activeRandomEvent.outcomeEn) {
    highlightsEn.push(state.activeRandomEvent.outcomeEn);
    highlightsUk.push(state.activeRandomEvent.outcomeUk || state.activeRandomEvent.outcomeEn);
  }

  const weightedSat = activeSrvCount > 0 ? quantize(weightedSatSum / Math.max(1, totalMembersNow), 1) : 50;
  const companyStability = activeSrvCount > 0 ? Math.round(stabilitySum / activeSrvCount) : 0;
  const avgUptime = activeSrvCount > 0 ? quantize(uptimeSum / activeSrvCount, 3) : 0;
  const targetPop = clampNum(
    weightedSat * 0.65 + (companyStability >= 85 ? 14 : -6) + Math.min(22, Math.log2(1 + totalActiveNow / 8) * 6),
    5,
    100
  );
  state.company.popularity = Math.round(clampNum(state.company.popularity + (targetPop - state.company.popularity) * 0.24, 5, 100));
  state.company.stability = companyStability;

  state.statistics.peakConcurrentOnline = Math.max(state.statistics.peakConcurrentOnline || 0, totalOnlinePeak);
  state.statistics.peakTotalMembers = Math.max(state.statistics.peakTotalMembers || 0, totalMembersNow);

  // =========================================================================
  // HISTORICAL METRICS, ANTI-LIQUIDATION SCORING & CHALLENGE COMPLETION
  // =========================================================================
  const curInfraScore = computeInfrastructureScore(state);
  const infraDelta = curInfraScore - prevInfraScore;
  const retentionRatio = clampNum(1 - (totalDeparturesWeek / Math.max(8, totalMembersNow + totalDeparturesWeek)), 0, 1);

  const scoreObj = computeWeeklyScore({
    activeMembers: totalActiveNow,
    stabilityScore: companyStability,
    popularity: state.company.popularity,
    retentionRatio,
    operatingProfitCents,
    treasuryCents: state.treasuryCents,
    weeklyRecurringCents: recurring.totalCents,
    arrearsCents: state.liabilities.arrearsCents,
    rescueGrantUsed: state.liabilities.rescueGrantUsed,
    outageFraction: 1 - avgUptime,
    infraScoreDelta: infraDelta
  });

  state.scoreHistory.lifetimeScore = (state.scoreHistory.lifetimeScore || 0) + scoreObj.points;
  state.scoreHistory.weeklyScores.push({ week: state.week, points: scoreObj.points });
  if (state.scoreHistory.weeklyScores.length > 104) {
    state.scoreHistory.weeklyScores = state.scoreHistory.weeklyScores.slice(-104);
  }

  const hm = state.historicalMetrics;
  hm.weeksCompleted = (hm.weeksCompleted || 0) + 1;
  hm.activeMembersSum = (hm.activeMembersSum || 0) + totalActiveNow;
  hm.stabilitySum = (hm.stabilitySum || 0) + companyStability;
  hm.popularitySum = (hm.popularitySum || 0) + state.company.popularity;
  hm.operatingProfitSumCents = clampMoneyCents((hm.operatingProfitSumCents || 0) + operatingProfitCents);
  hm.uptimeSum = quantize((hm.uptimeSum || 0) + avgUptime, 4);
  hm.outageDaysTotal = (hm.outageDaysTotal || 0) + totalOutageDays;
  hm.lastInfraScore = curInfraScore;

  // Check finite Challenge completion (26-week or 52-week!)
  let challengeFinishedNow = false;
  if (state.gameMode === 'challenge' && state.challengeDuration && state.week >= state.challengeDuration) {
    state.challengeCompleted = true;
    state.challengeFinalSummary = buildChallengeFinalSummary(state);
    challengeFinishedNow = true;
  }

  const report = {
    week: state.week,
    startDay: weekStartDay,
    endDay: weekStartDay + DAYS_PER_WEEK - 1,
    season: season.id,
    openingBalanceCents,
    periodStartBalanceCents: periodStartBalanceBeforeSettlement,
    closingBalanceCents: state.treasuryCents,
    actualBalanceChangeCents: settlementBalanceChangeCents,
    fullPeriodBalanceChangeCents: clampMoneyCents(state.treasuryCents - periodStartBalanceBeforeSettlement),
    totalRevenueCents,
    operatingExpensesCents,
    operatingProfitCents,
    salariesPaidCents,
    upkeepPaidCents,
    serviceScalingPaidCents,
    debtRepaidCents,
    planningLedger: planningLedgerSnapshot,
    recurringBreakdown: recurring,
    arrearsCents: state.liabilities.arrearsCents,
    totalMembers: totalMembersNow,
    totalActiveMembers: totalActiveNow,
    totalOnlinePeak,
    totalArrivals: totalArrivalsWeek,
    totalDepartures: totalDeparturesWeek,
    netMemberGrowth: totalArrivalsWeek - totalDeparturesWeek,
    popularity: state.company.popularity,
    popularityDelta: state.company.popularity - prevPop,
    stability: companyStability,
    stabilityDelta: companyStability - prevStab,
    burnoutBefore: startBurnoutByAdmin,
    burnoutAfter: endBurnoutByAdmin,
    scoreDelta: scoreObj.points,
    lifetimeScore: state.scoreHistory.lifetimeScore,
    scoreBreakdown: scoreObj.breakdown,
    heldEvents: heldEventsReport,
    mediaOutcomes: mediaOutcomesReport,
    incidents: incidentsLog.slice(0, 12),
    highlightsEn: highlightsEn.slice(0, 6),
    highlightsUk: highlightsUk.slice(0, 6),
    servers: serverReports,
    challengeFinishedNow,
    challengeFinalSummary: state.challengeFinalSummary
  };

  state.reports.push(report);
  if (state.reports.length > HISTORY_LIMITS.detailedReports) state.reports = state.reports.slice(-HISTORY_LIMITS.detailedReports);

  state.trendHistory.push({
    week: state.week,
    balanceCents: state.treasuryCents,
    members: totalMembersNow,
    activeMembers: totalActiveNow,
    stability: companyStability,
    popularity: state.company.popularity,
    score: state.scoreHistory.lifetimeScore
  });
  if (state.trendHistory.length > HISTORY_LIMITS.aggregatedTrendPoints) {
    state.trendHistory = state.trendHistory.slice(-HISTORY_LIMITS.aggregatedTrendPoints);
  }

  // Advance calendar by exactly 7 days and anchor next week's financial ledger to pre-settlement balance!
  // Exact identity immediately after advanceWeek:
  //   periodStartBalanceCents + playerRevenueCents - (salariesPaidCents + upkeepPaidCents + debtRepaidCents + eventSpendCents) === state.treasuryCents
  state.day = weekStartDay + DAYS_PER_WEEK;
  state.week += 1;
  state.revision += 1;
  state.pendingActions = [];
  state.pendingProposals = [];
  state.mediaProductionUsedThisWeek = 0;
  for (const srv of state.logicalServers || []) {
    srv.optimizedThisWeek = false;
  }
  state.ledger.periodStartBalanceCents = openingBalanceCents;
  state.ledger.currentPeriod = {
    ...createEmptyPeriodLedger(),
    playerRevenueCents: totalRevenueCents,
    salariesPaidCents,
    upkeepPaidCents,
    serviceScalingPaidCents,
    debtRepaidCents,
    eventSpendCents: legacyEventSpentCents
  };

  // Roll at most ONE exciting Random Decision Event for the new week!
  const evRng = createSubstream(weekSeed, 'pick_rand_event', state.week);
  state.activeRandomEvent = pickNextRandomEvent(state, evRng);

  return { state, report };
}

/**
 * Pure read-only forecast without mutating state or RNG.
 */
export function forecast(inputState, optionalAction = null, actorId = 'admin_1', context = {}) {
  let baseState = cloneState(inputState);
  let actionError = null;
  if (optionalAction) {
    const applied = applyAction(baseState, optionalAction, actorId, { ...context, bypassProposal: true });
    if (!applied.ok) actionError = applied.error;
    else baseState = applied.state;
  }
  const forked = new SeededRng(baseState.rngState).fork('forecast_v2');
  baseState.rngState = forked.state;
  const { report } = advanceWeek(baseState);
  return {
    isEstimate: true,
    actionError,
    projectedClosingBalanceCents: report?.closingBalanceCents ?? baseState.treasuryCents,
    projectedOperatingProfitCents: report?.operatingProfitCents ?? 0,
    projectedMembers: report?.totalMembers ?? 0,
    projectedStability: report?.stability ?? 90,
    projectedPopularity: report?.popularity ?? 56
  };
}

/**
 * Plain-English problem tags used to highlight which Upgrade Card fixes a live bottleneck!
 */
export function detectActiveProblemParts(state) {
  const problems = new Set();
  for (const h of state.hosts || []) {
    if (getHostPowerDrawWatts(h) > getHostPowerCapacityWatts(h) * 0.92) problems.add('power');
    if (getHostPowerDrawWatts(h) > (HARDWARE_PARTS.cooling.tiers[h.parts.cooling]?.thermalWatts || 220) * 0.90) problems.add('cooling');
  }
  for (const s of state.logicalServers || []) {
    if (s.status !== 'running') continue;
    const m = s.lastMetrics || {};
    if ((m.tpsAvg ?? 20) < 17.5) problems.add('cpu');
    if ((m.ramPeakGb || 0) > s.allocatedRamGb * 0.85) problems.add('ram');
    if ((m.pingAvg || 0) > 85) problems.add('network');
    const host = state.hosts.find((h) => h.id === s.hostId);
    if (host && getHostStorageCapacityGb(host, state) - (m.diskUsedGb || 0) < 4) problems.add('storage');
  }
  return problems;
}
