/**
 * Hiko Server Tycoon v0.2.0 Scoring System (`rulesetVersion: 2.0.0`):
 * - Rewards community size, long-term community growth, financial performance (diminishing returns on cash),
 *   server stability, popularity, retained infrastructure development, and good random-event decisions.
 * - Anti-liquidation design: selling hardware right before the final Challenge week reduces retained
 *   infrastructure score far more than any tiny logarithmic cash increase.
 * - Supports both 26-week and 52-week Challenge final summaries + endless Sandbox score.
 */

import { REQUIRED_PART_IDS, MAX_PART_TIER } from './config.js';
import { clampNum, quantize, getCompanyActiveMembers, isHostMaxed } from './state.js';

function qLog2(x) {
  if (!Number.isFinite(x) || x <= 0) return 0;
  return quantize(Math.log2(x), 4);
}

/**
 * Compute retained physical & supertechnology infrastructure value score.
 * Selling equipment before the final week immediately drops this component!
 */
export function computeInfrastructureScore(state) {
  let hostTierPoints = 0;
  let maxedHosts = 0;
  for (const h of state.hosts || []) {
    if (h.status === 'failed') continue;
    let sumTiers = 0;
    for (const p of REQUIRED_PART_IDS) sumTiers += (h.parts?.[p] || 0);
    const condFactor = clampNum((h.condition ?? 100) / 100, 0.3, 1.0);
    hostTierPoints += (20 + sumTiers * 14) * condFactor;
    if (isHostMaxed(h)) maxedHosts++;
  }
  const supertechLevels = Object.values(state.research?.supertechLevels || {}).reduce((a, b) => a + b, 0);
  const superPts = supertechLevels > 0 ? Math.round(320 * qLog2(1 + supertechLevels)) : 0;
  return Math.round(hostTierPoints + maxedHosts * 110 + superPts);
}

/**
 * Compute weekly score delta from historical & weekly operational performance.
 */
export function computeWeeklyScore({
  activeMembers,
  stabilityScore,  // 0..100
  popularity,      // 0..100
  retentionRatio,  // 0..1
  operatingProfitCents,
  treasuryCents,
  weeklyRecurringCents,
  arrearsCents,
  rescueGrantUsed,
  outageFraction,
  infraScoreDelta
}) {
  // Community scale (logarithmic)
  const audiencePts = 115 * qLog2(1 + Math.max(0, activeMembers) / 18);

  // Stability & Popularity
  const stabilityPts = 75 * clampNum(stabilityScore / 100, 0, 1);
  const popularityPts = 65 * clampNum(popularity / 100, 0, 1);
  const retentionPts = 50 * clampNum(retentionRatio, 0, 1);

  // Financial performance with strong diminishing returns on hoarded cash
  const opProfitDollars = Math.max(0, operatingProfitCents / 100);
  const profitPts = 45 * clampNum(qLog2(1 + opProfitDollars / 180) / 5.5, 0, 1);
  const cashRunway = weeklyRecurringCents > 0 ? Math.max(0, treasuryCents / weeklyRecurringCents) : 3;
  const cashHealthPts = 25 * clampNum(qLog2(1 + cashRunway) / 3.5, 0, 1);

  // Sustained infrastructure investment reward (negative if player liquidates!)
  const infraPts = clampNum(Math.round(infraScoreDelta * 0.6), -120, 180);

  // Penalties
  const outagePenalty = 95 * clampNum(outageFraction, 0, 1);
  const arrearsPenalty = arrearsCents > 0 ? 70 : 0;
  const rescuePenalty = rescueGrantUsed ? 30 : 0;

  const points = Math.max(0, Math.round(
    audiencePts + stabilityPts + popularityPts + retentionPts + profitPts + cashHealthPts + infraPts -
    outagePenalty - arrearsPenalty - rescuePenalty
  ));

  return {
    points,
    breakdown: {
      audiencePts: Math.round(audiencePts),
      stabilityPts: Math.round(stabilityPts),
      popularityPts: Math.round(popularityPts),
      retentionPts: Math.round(retentionPts),
      financePts: Math.round(profitPts + cashHealthPts),
      infraPts,
      outagePenalty: Math.round(outagePenalty),
      arrearsPenalty
    }
  };
}

/**
 * Compute final Challenge score & summary at exact Week 26 or Week 52 completion.
 * Combines accumulated historical weekly scores + sustained growth + retained infrastructure
 * + good event decisions + diminishing cash bonus (anti-liquidation!).
 */
export function buildChallengeFinalSummary(state) {
  const hist = state.historicalMetrics || {};
  const weeks = Math.max(1, hist.weeksCompleted || state.challengeDuration || 26);

  const avgActive = quantize((hist.activeMembersSum || 0) / weeks, 1);
  const avgStability = quantize((hist.stabilitySum || 0) / weeks, 1);
  const avgPopularity = quantize((hist.popularitySum || 0) / weeks, 1);
  const avgUptime = quantize((hist.uptimeSum || 0) / weeks, 4);

  const finalActive = getCompanyActiveMembers(state);
  const netGrowth = Math.max(0, finalActive - (hist.initialMembers || 10));
  const growthBonus = Math.round(280 * qLog2(1 + netGrowth / 12));
  const retainedInfraBonus = Math.round(computeInfrastructureScore(state) * 1.45);
  const decisionBonus = Math.round((hist.goodDecisionsCount || 0) * 65);
  const sustainabilityBonus = Math.round(
    (avgStability >= 85 ? 450 : avgStability >= 70 ? 220 : 0) +
    (state.liabilities?.arrearsCents === 0 && !state.liabilities?.rescueGrantUsed ? 350 : 0)
  );
  // Heavily diminishing cash reserve bonus so liquidating $10k of hardware loses far more infra bonus than it gains!
  const cashBonus = Math.round(140 * qLog2(1 + Math.max(0, state.treasuryCents) / 50000));

  const historicalScore = state.scoreHistory?.lifetimeScore || 0;
  const finalScore = Math.max(0, historicalScore + growthBonus + retainedInfraBonus + decisionBonus + sustainabilityBonus + cashBonus);

  const durScale = weeks / 26;
  const grade =
    finalScore >= Math.round(10500 * durScale) ? 'S' :
    finalScore >= Math.round(7800 * durScale) ? 'A' :
    finalScore >= Math.round(5600 * durScale) ? 'B' :
    finalScore >= Math.round(3800 * durScale) ? 'C' : 'D';

  return {
    durationWeeks: state.challengeDuration,
    difficulty: state.difficulty,
    mode: state.mode,
    finalScore,
    grade,
    breakdown: {
      historicalScore,
      growthBonus,
      retainedInfraBonus,
      decisionBonus,
      sustainabilityBonus,
      cashBonus
    },
    stats: {
      finalActiveMembers: finalActive,
      avgActiveMembers: avgActive,
      peakConcurrentOnline: state.statistics?.peakConcurrentOnline || 0,
      avgStability,
      avgPopularity,
      avgUptime,
      outageDays: hist.outageDaysTotal || 0,
      hostsOwned: (state.hosts || []).length,
      maxedHosts: (state.hosts || []).filter(isHostMaxed).length,
      goodDecisions: hist.goodDecisionsCount || 0,
      finalTreasuryCents: state.treasuryCents
    }
  };
}
