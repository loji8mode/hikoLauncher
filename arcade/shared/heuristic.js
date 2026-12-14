/**
 * Transparent local UA/EN text heuristic evaluator for custom events and media.
 * Zero LLM dependency, deterministic, explains every factor clearly.
 *
 * Weights for events (07_EVENTS.md):
 *   audienceFit: 0.30
 *   novelty:     0.25
 *   feasibility: 0.20
 *   engagement:  0.15
 *   prepBudget:  0.10
 */

import { SERVER_STYLES, EVENT_CATEGORIES } from './config.js';
import { clampNum, quantize } from './state.js';

// Curated Ukrainian + English keyword stems mapped to event/content topics
const TOPIC_STEMS = {
  building: [
    'build', 'architect', 'castle', 'city', 'town', 'village', 'decor', 'statue', 'pixel', 'contest', 'house', 'bridge', 'base', 'design', 'art', 'sculpt',
    'буд', 'замок', 'міст', 'декор', 'архітект', 'будівництв', 'село', 'стату', 'конкурс', 'споруд', 'дизайн', 'баз'
  ],
  exploration: [
    'explor', 'treasure', 'hunt', 'clue', 'map', 'dungeon', 'biome', 'island', 'quest', 'expedition', 'cave', 'ruin', 'travel', 'compass', 'secret', 'find',
    'скарб', 'пошук', 'дослід', 'карт', 'підземел', 'біом', 'острів', 'квест', 'експедиц', 'печер', 'руїн', 'таємниц', 'компас', 'подорож'
  ],
  pvp: [
    'pvp', 'arena', 'duel', 'tournament', 'battle', 'fight', 'war', 'clan', 'gladiator', 'uhc', 'bedwars', 'skywars', 'knockback', 'boss', 'raid', 'combat',
    'пвп', 'арен', 'дуел', 'турнір', 'битв', 'бій', 'війн', 'клан', 'бос', 'рейд', 'змаган', 'гладіатор'
  ],
  social: [
    'party', 'festival', 'market', 'trade', 'fair', 'concert', 'quiz', 'trivia', 'hide', 'seek', 'community', 'celebrat', 'holiday', 'wedding', 'parade', 'coop', 'team', 'friend',
    'свят', 'фестивал', 'ярмарк', 'торг', 'вікторин', 'хованк', 'спільнот', 'вечірк', 'друз', 'команд', 'парад', 'зустріч', 'подарун'
  ],
  tech: [
    'redstone', 'farm', 'automat', 'factory', 'machin', 'circuit', 'engineer', 'create', 'train', 'rail', 'mekanism', 'contraption', 'logic', 'sorter', 'power', 'reactor',
    'редстоун', 'ферм', 'автомат', 'фабрик', 'машин', 'механізм', 'інженер', 'поїзд', 'залізниц', 'схем', 'енерг', 'реактор'
  ],
  story: [
    'story', 'lore', 'roleplay', 'rp', 'mystery', 'chapter', 'kingdom', 'guild', 'narrative', 'rpg', 'legend', 'chronicle', 'faction', 'npc', 'dialog',
    'історі', 'лор', 'рольов', 'таємн', 'королівств', 'гільд', 'легенд', 'хронік', 'фракц', 'сюжет', 'казк'
  ],
  speedrun: [
    'speedrun', 'race', 'dragon', 'timer', 'parkour', 'sprint', 'fastest', 'record', 'escape', 'maze', 'labyrinth', 'obstacle', 'elytra', 'boat',
    'спідран', 'перегон', 'дракон', 'таймер', 'паркур', 'швидк', 'рекорд', 'лабіринт', 'втеч', 'елітр', 'човен'
  ]
};

const ENGAGEMENT_STEMS = [
  'prize', 'trophy', 'reward', 'team', 'coop', 'clue', 'stage', 'round', 'bracket', 'vote', 'judge', 'live', 'puzzle', 'challenge', 'goal', 'rules', 'leaderboard', 'medal', 'banner',
  'приз', 'трофей', 'нагород', 'команд', 'етап', 'раунд', 'голосуван', 'журі', 'загадк', 'виклик', 'правил', 'медал', 'фінал', 'підказк'
];

const MOD_DEPENDENT_STEMS = [
  'cobblemon', 'pokemon', 'mekanism', 'create', 'twilight', 'dragon boss', 'custom mod', 'airship',
  'покемон', 'коблмон', 'механізм мод', 'модов'
];

const CATEGORY_TO_COHORTS = {
  building:    { builders: 1.0, casual: 0.65, social: 0.6, engineers: 0.45 },
  exploration: { explorers: 1.0, casual: 0.65, social: 0.5, speedrunners: 0.55 },
  pvp:         { fighters: 1.0, veterans: 0.75, speedrunners: 0.65, social: 0.35 },
  social:      { social: 1.0, casual: 0.9, builders: 0.65, explorers: 0.5 },
  tech:        { engineers: 1.0, veterans: 0.75, builders: 0.55 },
  story:       { explorers: 0.85, social: 0.8, builders: 0.6, casual: 0.65, veterans: 0.55 },
  speedrun:    { speedrunners: 1.0, veterans: 0.75, fighters: 0.6, explorers: 0.55 },
  custom:      { casual: 0.75, social: 0.75, builders: 0.65, explorers: 0.65, veterans: 0.6 }
};

export function normalizeText(text) {
  return String(text ?? '')
    .normalize('NFKC')
    .toLowerCase()
    .trim();
}

export function tokenizeUaEn(text) {
  const norm = normalizeText(text);
  // Keep Latin + Cyrillic letters and digits
  const matches = norm.match(/[a-zа-яіїєґ0-9]+/gi) || [];
  return matches.filter((t) => t.length >= 2);
}

export function jaccardSimilarity(tokensA, tokensB) {
  const setA = new Set(tokensA);
  const setB = new Set(tokensB);
  if (setA.size === 0 || setB.size === 0) return 0;
  let inter = 0;
  for (const t of setA) {
    if (setB.has(t)) inter++;
  }
  const union = setA.size + setB.size - inter;
  return union === 0 ? 0 : inter / union;
}

function detectSpamOrNonsense(rawTitle, rawDesc, tokens) {
  const combined = `${rawTitle || ''} ${rawDesc || ''}`.trim();
  if (combined.length < 4 || tokens.length === 0) {
    return { isSpam: true, lowConfidence: true, reason: 'empty_or_too_short' };
  }
  const unique = new Set(tokens);
  const uniqueRatio = unique.size / tokens.length;
  // Detect repeated identical token spam ("event event event event")
  if (tokens.length >= 5 && uniqueRatio < 0.35) {
    return { isSpam: true, lowConfidence: true, reason: 'repeated_word_spam' };
  }
  // Detect keyboard mash (repeated single char >= 6 times like "aaaaaaa")
  if (/(.)\1{5,}/i.test(combined)) {
    return { isSpam: true, lowConfidence: true, reason: 'repeated_character_spam' };
  }
  // Check if tokens match any known topic or engagement stem
  const matchedKnown = countStemMatches(unique);
  const lowConfidence = tokens.length < 3 || matchedKnown === 0;
  return { isSpam: false, lowConfidence, reason: lowConfidence ? 'limited_keyword_confidence' : 'ok' };
}

function countStemMatches(uniqueTokens) {
  let count = 0;
  for (const tok of uniqueTokens) {
    let hit = false;
    for (const stems of Object.values(TOPIC_STEMS)) {
      if (stems.some((s) => tok.startsWith(s))) {
        hit = true;
        break;
      }
    }
    if (!hit && ENGAGEMENT_STEMS.some((s) => tok.startsWith(s))) hit = true;
    if (hit) count++;
  }
  return count;
}

function detectTopicsFromTokens(uniqueTokens) {
  const scores = {};
  for (const [topic, stems] of Object.entries(TOPIC_STEMS)) {
    let hits = 0;
    for (const tok of uniqueTokens) {
      if (stems.some((s) => tok.startsWith(s))) hits++;
    }
    if (hits > 0) {
      // Cap keyword contribution so stuffing cannot game score
      scores[topic] = Math.min(1, hits / 3);
    }
  }
  return scores;
}

/**
 * Evaluate a custom server event transparently without an LLM.
 * Returns normalized factor scores in [0, 1], total score [0, 100],
 * confidence level, risk hints, and structured explanation keys.
 */
export function evaluateCustomEvent({
  title = '',
  description = '',
  category = 'custom',
  groupMode = 'group', // 'group' | 'solo'
  rewardType = 'in_game_trophy',
  budgetCents = 0,
  server,
  recentEvents = [],
  delegatedToStaff = false
}) {
  const safeCat = EVENT_CATEGORIES.includes(category) ? category : 'custom';
  const tokens = tokenizeUaEn(`${title} ${description}`);
  const uniqueTokens = new Set(tokens);
  const spamCheck = detectSpamOrNonsense(title, description, tokens);
  const detectedTopics = detectTopicsFromTokens(uniqueTokens);

  // 1. Audience Fit (0.30) — blend explicit category + detected text topics against server cohorts & style
  const cohortWeights = {};
  const baseMap = CATEGORY_TO_COHORTS[safeCat] || CATEGORY_TO_COHORTS.custom;
  for (const [c, w] of Object.entries(baseMap)) cohortWeights[c] = w * 0.65;

  const topDetected = Object.entries(detectedTopics).sort((a, b) => b[1] - a[1]).slice(0, 2);
  for (const [topic, strength] of topDetected) {
    const tMap = CATEGORY_TO_COHORTS[topic] || {};
    for (const [c, w] of Object.entries(tMap)) {
      cohortWeights[c] = Math.min(1, (cohortWeights[c] || 0) + w * strength * 0.35);
    }
  }

  let audienceFit = 0.55;
  if (server && server.cohorts) {
    let totalMembers = 0;
    let weightedSum = 0;
    for (const [cid, cObj] of Object.entries(server.cohorts)) {
      const m = cObj.members || 0;
      totalMembers += m;
      weightedSum += m * (cohortWeights[cid] || 0.35);
    }
    if (totalMembers > 0) {
      audienceFit = clampNum(weightedSum / totalMembers, 0.2, 1.0);
    } else {
      const styleFit = SERVER_STYLES[server.style]?.cohortFit || {};
      let sNum = 0;
      let sDen = 0;
      for (const [cid, w] of Object.entries(cohortWeights)) {
        sNum += w * (styleFit[cid] || 0.6);
        sDen += w;
      }
      audienceFit = sDen > 0 ? clampNum(sNum / sDen, 0.3, 0.95) : 0.6;
    }
  }

  // 2. Novelty (0.25) — Jaccard similarity against last ~12 events on this server + category repetition
  const serverHistory = (recentEvents || [])
    .filter((ev) => !server || ev.serverId === server.id)
    .slice(-12);

  let maxSim = 0;
  let sameCategoryRecent = 0;
  for (let i = 0; i < serverHistory.length; i++) {
    const prev = serverHistory[i];
    const prevTokens = tokenizeUaEn(`${prev.title || ''} ${prev.description || ''}`);
    const sim = jaccardSimilarity(tokens, prevTokens);
    if (sim > maxSim) maxSim = sim;
    if (prev.category === safeCat && i >= serverHistory.length - 3) {
      sameCategoryRecent++;
    }
  }
  let novelty = 0.95 - maxSim * 0.72 - Math.min(0.32, sameCategoryRecent * 0.14);
  if (spamCheck.isSpam) novelty = Math.min(novelty, 0.15);
  novelty = clampNum(novelty, 0.08, 1.0);

  // 3. Feasibility (0.20) — check server loader/mods/slots; Vanilla stays strong for Vanilla-friendly ideas!
  let feasibility = 0.85;
  const reasons = [];
  const normAll = normalizeText(`${title} ${description}`);
  const mentionsModOnly = MOD_DEPENDENT_STEMS.some((s) => normAll.includes(s));
  if (server) {
    if (server.status !== 'running') {
      feasibility -= 0.55;
      reasons.push('server_stopped');
    }
    if (mentionsModOnly && server.loader === 'vanilla') {
      feasibility -= 0.42;
      reasons.push('mentions_mods_on_vanilla');
    } else if (safeCat === 'tech' && server.loader !== 'vanilla' && (server.mods || []).length > 0) {
      feasibility += 0.08;
    }
    const maxSlots = server.settings?.maxPlayers || 20;
    const members = Object.values(server.cohorts || {}).reduce((a, c) => a + (c.members || 0), 0);
    if (maxSlots < Math.min(12, Math.ceil(members * 0.35))) {
      feasibility -= 0.22;
      reasons.push('tight_player_slots');
    }
    if ((server.lastMetrics?.tpsAvg ?? 20) < 15) {
      feasibility -= 0.20;
      reasons.push('low_tps_risk');
    }
  }
  feasibility = clampNum(feasibility, 0.15, 1.0);

  // 4. Engagement mechanics (0.15) — structured choices + engagement keywords (capped, does not punish concise coherent ideas)
  let engagementHits = 0;
  for (const tok of uniqueTokens) {
    if (ENGAGEMENT_STEMS.some((s) => tok.startsWith(s))) engagementHits++;
  }
  let engagement = 0.52 + Math.min(0.28, engagementHits * 0.09);
  if (groupMode === 'group') engagement += 0.08;
  if (rewardType && rewardType !== 'none') engagement += 0.08;
  if (tokens.length >= 6 && !spamCheck.isSpam) engagement += 0.05;
  if (spamCheck.isSpam) engagement = 0.15;
  engagement = clampNum(engagement, 0.15, 1.0);

  // 5. Preparation / Budget (0.10) — logarithmic & capped; free creative events still viable!
  const budgetDollars = Math.max(0, (budgetCents || 0) / 100);
  const budgetFactor = Math.min(1, 0.42 + (Math.log10(1 + budgetDollars / 15) * 0.42));
  const prepBonus = delegatedToStaff ? 0.10 : 0.04;
  const prepBudget = clampNum(budgetFactor + prepBonus, 0.35, 1.0);

  // Weighted sum
  let composite =
    audienceFit * 0.30 +
    novelty * 0.25 +
    feasibility * 0.20 +
    engagement * 0.15 +
    prepBudget * 0.10;

  if (spamCheck.isSpam) {
    composite = Math.min(composite, 0.26);
    reasons.push(spamCheck.reason);
  } else if (spamCheck.lowConfidence) {
    reasons.push('limited_keyword_confidence');
  }
  if (maxSim > 0.55) reasons.push('similar_to_recent_event');
  if (sameCategoryRecent >= 2) reasons.push('repeated_category');

  const score = Math.round(clampNum(composite * 100, 5, 100));
  const interestBand = score >= 74 ? 'high' : score >= 52 ? 'medium' : 'low';
  const confidence = spamCheck.isSpam ? 'low' : spamCheck.lowConfidence ? 'limited' : 'normal';

  const totalMembers = server
    ? Object.values(server.cohorts || {}).reduce((a, c) => a + (c.members || 0), 0)
    : 15;
  const expectedTurnoutLow = Math.max(1, Math.round(totalMembers * (0.20 + composite * 0.28)));
  const expectedTurnoutHigh = Math.max(expectedTurnoutLow + 1, Math.round(totalMembers * (0.35 + composite * 0.45)));
  const bottleneckRisk = server && expectedTurnoutHigh > (server.settings?.maxPlayers || 20)
    ? 'slots_may_fill'
    : (server && (server.lastMetrics?.tpsAvg ?? 20) < 16 ? 'cpu_lag_risk' : 'low');

  return {
    isHeuristicEstimate: true,
    score,
    interestBand,
    confidence,
    detectedTopics: Object.keys(detectedTopics),
    factors: {
      audienceFit: quantize(audienceFit, 2),
      novelty: quantize(novelty, 2),
      feasibility: quantize(feasibility, 2),
      engagement: quantize(engagement, 2),
      prepBudget: quantize(prepBudget, 2)
    },
    expectedTurnoutRange: [expectedTurnoutLow, expectedTurnoutHigh],
    bottleneckRisk,
    reasons
  };
}

/**
 * Evaluate a simulated media production (YouTube / Shorts / TikTok / Stream / Trailer / Review).
 */
export function evaluateMediaIdea({
  title = '',
  description = '',
  format = 'short',
  category = 'custom',
  budgetCents = 0,
  server,
  recentMedia = [],
  creatorBurnout = 0,
  staffQualityBonus = 0
}) {
  const base = evaluateCustomEvent({
    title,
    description,
    category,
    groupMode: 'group',
    rewardType: 'community_spotlight',
    budgetCents,
    server,
    recentEvents: recentMedia
  });

  // Penalize repeated same format in last 4 items (audience fatigue)
  const recentSameFormat = (recentMedia || []).slice(-4).filter((m) => m.format === format).length;
  const fatiguePenalty = Math.min(0.28, recentSameFormat * 0.08);

  // Burnout penalty for personal productions
  let burnoutMultiplier = 1.0;
  if (creatorBurnout >= 80) burnoutMultiplier = 0.70;
  else if (creatorBurnout >= 50) burnoutMultiplier = 0.85;

  const adjusted = clampNum((base.score / 100) * (1 - fatiguePenalty) * burnoutMultiplier + staffQualityBonus, 0.08, 1.0);
  const qualityScore = Math.round(adjusted * 100);

  return {
    isHeuristicEstimate: true,
    qualityScore,
    interestBand: qualityScore >= 74 ? 'high' : qualityScore >= 50 ? 'medium' : 'low',
    confidence: base.confidence,
    fatiguePenalty: quantize(fatiguePenalty, 2),
    burnoutMultiplier,
    factors: base.factors,
    reasons: recentSameFormat >= 2 ? [...base.reasons, 'format_fatigue'] : base.reasons
  };
}
