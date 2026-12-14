/**
 * Save schema migrations (v0 -> v1 -> v2 -> v3) and safe import/export serialization.
 *
 * v0.1.0 (schemaVersion 1) & v0.2.0 (schemaVersion 2) -> v0.3.0 (schemaVersion 3) guarantees:
 * - Never deletes or corrupts old saves.
 * - Preserves hosts, logical servers, communities, treasury, events, reports, and custom event cooldowns.
 * - Maps legacy 12 staff roles into the 3 streamlined roles (technician / media_team / moderator).
 * - Safely migrates deprecated Paper/Spigot worlds to Fabric (preserving world data & community while removing plugin-only items).
 * - Reconstructs hardware purchase history conservatively for depreciated resale (documented in SAVE_MIGRATION.md).
 * - Preserves unranked status on previously unranked runs or legacy runs that used removed recovery grants.
 * - Converts legacy ruleset 1.0.0 / 2.0.0 ranked runs to unranked so old scores never mix with v0.3.0 rankings.
 */

import {
  SCHEMA_VERSION,
  RULESET_VERSION,
  DEFAULT_CATALOG_VERSION,
  STAFF_ROLES,
  SERVER_STYLES,
  SERVER_LOADERS,
  REQUIRED_PART_IDS,
  DIFFICULTIES,
  getPartUpgradeCostCents,
  getNewHostCostCents
} from './config.js';
import {
  sanitizeDisplayName,
  cloneState,
  computeAdminMaxAp,
  getCompanyTotalMembers,
  generateInitialRivals,
  createEmptyPeriodLedger
} from './state.js';
import { validateSaveState, stripUnsafeKeys, parseAndValidateSaveJson } from './validation.js';

const SECRET_FIELDS = new Set([
  'authToken', 'sessionToken', 'token', 'password', 'inviteCode',
  'inviteSecret', 'recoveryCode', 'secret', 'apiKey', 'cookie'
]);

const LEGACY_ROLE_MAP = {
  sysadmin: 'technician',
  java_dev: 'technician',
  technician: 'technician',
  scriptwriter: 'media_team',
  editor: 'media_team',
  designer: 'media_team',
  creator: 'media_team',
  smm: 'media_team',
  media_lead: 'media_team',
  media_team: 'media_team',
  moderator: 'moderator',
  event_manager: 'moderator',
  builder: 'moderator',
  community_manager: 'moderator'
};

const LEGACY_STYLE_MAP = {
  pvp: 'minigames',
  skyblock: 'modded',
  casual: 'smp'
};

const DEPRECATED_LOADERS = new Set(['paper', 'spigot']);

function stripSecretsDeep(obj, depth = 0) {
  if (depth > 25 || obj === null || typeof obj !== 'object') return obj;
  if (Array.isArray(obj)) return obj.map((x) => stripSecretsDeep(x, depth + 1));
  const out = {};
  for (const [k, v] of Object.entries(obj)) {
    if (SECRET_FIELDS.has(k)) continue;
    out[k] = stripSecretsDeep(v, depth + 1);
  }
  return out;
}

export function migrateSaveState(rawState) {
  if (!rawState || typeof rawState !== 'object') {
    return { ok: false, errors: ['Save must be an object.'] };
  }
  const clean = stripSecretsDeep(stripUnsafeKeys(rawState));

  if (typeof clean.schemaVersion === 'number' && clean.schemaVersion > SCHEMA_VERSION) {
    return {
      ok: false,
      futureVersion: true,
      errors: [`Save schema v${clean.schemaVersion} is newer than supported v${SCHEMA_VERSION}.`]
    };
  }

  let migratedFrom = null;
  const migrationNotes = [];
  const diff = DIFFICULTIES[clean.difficulty] || DIFFICULTIES.normal;

  // Step 1: Upgrade v0 / v1 (Hiko Server Tycoon v0.1.0) -> v2 baseline
  if (!clean.schemaVersion || clean.schemaVersion < 2) {
    migratedFrom = clean.schemaVersion || 0;
    clean.schemaVersion = 2;

    clean.gameMode = clean.gameMode === 'challenge' ? 'challenge' : 'sandbox';
    clean.challengeDuration = clean.gameMode === 'challenge' ? (clean.challengeDuration || 26) : null;
    clean.challengeCompleted = Boolean(clean.challengeCompleted);
    clean.challengeFinalSummary = clean.challengeFinalSummary || null;
    if (clean.rankedStatus === 'ranked') {
      clean.rankedStatus = 'unranked';
      clean.seasonId = null;
    }

    clean.revision = Number.isInteger(clean.revision) ? clean.revision : 0;
    clean.day = Number.isInteger(clean.day) ? clean.day : ((clean.week || 1) - 1) * 7;
    clean.liabilities = clean.liabilities || { arrearsCents: 0, bankruptcyWeeks: 0 };
    clean.company = clean.company || { name: 'Hiko Hosting', popularity: 56, stability: 90, spendCapPercent: 30 };
    if (clean.company.popularity === undefined) clean.company.popularity = Math.round(clean.company.brandReputation ?? 58);
    if (clean.company.stability === undefined) clean.company.stability = 90;

    if (Array.isArray(clean.admins)) {
      for (const a of clean.admins) {
        const maxAp = computeAdminMaxAp(clean.mode || 'solo', a.burnout || 0);
        if (!Number.isInteger(a.actionPoints)) a.actionPoints = maxAp;
        if (!Number.isInteger(a.maxActionPoints)) a.maxActionPoints = maxAp;
      }
    }

    if (Array.isArray(clean.staff) && clean.staff.length > 0) {
      const byRole = new Map();
      for (const st of clean.staff) {
        const mapped = LEGACY_ROLE_MAP[st.role] || 'moderator';
        const roleDef = STAFF_ROLES[mapped];
        const prev = byRole.get(mapped);
        const lvl = Math.min(roleDef.maxLevel, Math.max(1, (st.level || 1) + (prev ? 1 : 0)));
        byRole.set(mapped, {
          id: prev?.id || st.id || `stf_${mapped}`,
          name: roleDef.enName,
          role: mapped,
          dept: roleDef.dept,
          level: lvl,
          weeklySalaryCents: Math.round(roleDef.weeklySalaryCents * Math.pow(1.25, lvl - 1) * diff.salaryFactor),
          hiredWeek: st.hiredWeek || 1
        });
      }
      clean.staff = [...byRole.values()];
    } else {
      clean.staff = [];
    }

    if (Array.isArray(clean.logicalServers)) {
      for (const s of clean.logicalServers) {
        if (!SERVER_STYLES[s.style]) s.style = LEGACY_STYLE_MAP[s.style] || 'smp';
        if (s.optimizationBoostWeeks === undefined) s.optimizationBoostWeeks = 0;
        if (s.lastMetrics && s.lastMetrics.stabilityScore === undefined) {
          s.lastMetrics.stabilityScore = Math.round(((s.lastMetrics.tpsAvg ?? 20) / 20) * 100);
        }
      }
    }

    clean.reservations = Array.isArray(clean.reservations) ? clean.reservations : [];
    clean.pendingActions = Array.isArray(clean.pendingActions) ? clean.pendingActions : [];
    clean.pendingProposals = Array.isArray(clean.pendingProposals) ? clean.pendingProposals : [];
    clean.activeCampaigns = Array.isArray(clean.activeCampaigns) ? clean.activeCampaigns : [];
    clean.activeRandomEvent = clean.activeRandomEvent || null;
    clean.randomEventCooldowns = clean.randomEventCooldowns || {};
    clean.randomEventHistory = Array.isArray(clean.randomEventHistory) ? clean.randomEventHistory : [];
    clean.eventHistory = Array.isArray(clean.eventHistory) ? clean.eventHistory : [];
    clean.mediaHistory = Array.isArray(clean.mediaHistory) ? clean.mediaHistory : [];
    clean.recentFeedback = Array.isArray(clean.recentFeedback) ? clean.recentFeedback : [];
    clean.reports = Array.isArray(clean.reports) ? clean.reports : [];
    clean.trendHistory = Array.isArray(clean.trendHistory) ? clean.trendHistory : [];
    clean.rivals = Array.isArray(clean.rivals) && clean.rivals.length > 0
      ? clean.rivals
      : generateInitialRivals(clean.seed || 133742, clean.difficulty || 'normal');
    clean.research = {
      supertechUnlocked: Boolean(clean.research?.supertechUnlocked),
      supertechLevels: clean.research?.supertechLevels || {}
    };
    clean.achievements = clean.achievements || {};
    clean.scoreHistory = clean.scoreHistory || { lifetimeScore: 0, weeklyScores: [] };
    clean.historicalMetrics = clean.historicalMetrics || {
      weeksCompleted: Math.max(0, (clean.week || 1) - 1),
      activeMembersSum: getCompanyTotalMembers(clean) * Math.max(0, (clean.week || 1) - 1),
      stabilitySum: 90 * Math.max(0, (clean.week || 1) - 1),
      popularitySum: (clean.company.popularity || 56) * Math.max(0, (clean.week || 1) - 1),
      operatingProfitSumCents: 0,
      uptimeSum: Math.max(0, (clean.week || 1) - 1),
      outageDaysTotal: 0,
      goodDecisionsCount: 0,
      initialMembers: 10
    };
    clean.statistics = clean.statistics || {
      peakConcurrentOnline: 0,
      peakTotalMembers: getCompanyTotalMembers(clean),
      totalEventsHeld: 0,
      totalMediaCreated: 0,
      totalModsInstalled: 0,
      totalHostsPurchased: Array.isArray(clean.hosts) ? clean.hosts.length : 1,
      maxSimultaneousMaxedHosts: 0,
      lastVisualEvent: null,
      nextEntitySeq: 100
    };
    clean.tutorial = { enabled: false, step: 0, completedSteps: [] };
  }

  // Step 2: Upgrade v2 (Hiko Server Tycoon v0.2.0) -> v3 (v0.3.0)
  if (clean.schemaVersion < 3) {
    if (migratedFrom === null) migratedFrom = clean.schemaVersion;
    clean.schemaVersion = 3;
    clean.rulesetVersion = RULESET_VERSION;
    clean.catalogVersion = DEFAULT_CATALOG_VERSION;

    // Never elevate previously unranked runs or legacy ruleset runs into v0.3.0 ranked leaderboards
    if (clean.rankedStatus === 'ranked' || clean.liabilities?.rescueGrantUsed) {
      clean.rankedStatus = 'unranked';
      clean.seasonId = null;
    }

    // Remove legacy undo history
    delete clean.undoLedger;
    clean.mediaProductionUsedThisWeek = Number.isInteger(clean.mediaProductionUsedThisWeek)
      ? clean.mediaProductionUsedThisWeek
      : 0;

    // Migrate financial ledger to exact settlement-anchored structure
    const curCash = Number.isInteger(clean.treasuryCents) ? clean.treasuryCents : 0;
    clean.ledger = {
      periodStartBalanceCents: curCash,
      currentPeriod: createEmptyPeriodLedger(),
      cumulativeRevenueCents: clean.ledger?.cumulativeRevenueCents || 0,
      cumulativeExpensesCents: clean.ledger?.cumulativeExpensesCents || 0
    };

    // Reconstruct missing hardware purchase history conservatively for depreciation
    if (Array.isArray(clean.hosts)) {
      clean.hosts.forEach((h, idx) => {
        const boughtWeek = Number.isInteger(h.purchasedWeek)
          ? h.purchasedWeek
          : (Number.isInteger(h.createdWeek) ? h.createdWeek : 1);
        h.purchasedWeek = boughtWeek;
        if (!Number.isInteger(h.basePurchasePriceCents)) {
          h.basePurchasePriceCents = idx === 0
            ? Math.round((200000 * diff.costFactor) / 100) * 100
            : getNewHostCostCents(idx, diff.costFactor);
        }
        if (!h.partHistory || typeof h.partHistory !== 'object') {
          h.partHistory = {};
          for (const partId of REQUIRED_PART_IDS) {
            const curTier = h.parts?.[partId] || 0;
            h.partHistory[partId] = [];
            for (let t = 1; t <= curTier; t++) {
              h.partHistory[partId].push({
                tier: t,
                priceCents: getPartUpgradeCostCents(partId, t, diff.costFactor),
                week: boughtWeek
              });
            }
          }
        }
      });
    }

    // Migrate deprecated Paper & Spigot servers safely to Fabric (preserving world & community!)
    if (Array.isArray(clean.logicalServers)) {
      for (const s of clean.logicalServers) {
        if (DEPRECATED_LOADERS.has(s.loader) || !SERVER_LOADERS[s.loader]) {
          const oldLoader = s.loader;
          s.loader = 'fabric';
          s.migratedFromLoader = oldLoader;
          if (Array.isArray(s.mods)) {
            s.mods = s.mods.filter((m) => m?.type !== 'plugin');
          }
          migrationNotes.push(`Server "${s.name}" migrated from ${oldLoader} to Fabric.`);
        }
      }
    }

    // Ensure rivals always exist
    if (!Array.isArray(clean.rivals) || clean.rivals.length === 0) {
      clean.rivals = generateInitialRivals(clean.seed || 133742, clean.difficulty || 'normal');
    }
  }

  // Always strip undoLedger & sanitize display names
  delete clean.undoLedger;
  if (clean.company) clean.company.name = sanitizeDisplayName(clean.company.name, 'Hiko Hosting', 32);
  if (Array.isArray(clean.hosts)) {
    for (const h of clean.hosts) h.name = sanitizeDisplayName(h.name, 'Host', 32);
  }
  if (Array.isArray(clean.logicalServers)) {
    for (const s of clean.logicalServers) {
      s.name = sanitizeDisplayName(s.name, 'Minecraft Server', 32);
      if (s.optimizedThisWeek === undefined) s.optimizedThisWeek = false;
      if (s.pendingEvent) {
        s.pendingEvent.title = sanitizeDisplayName(s.pendingEvent.title, 'Community Event', 80);
        s.pendingEvent.description = String(s.pendingEvent.description ?? '').slice(0, 1000);
      }
    }
  }
  if (Array.isArray(clean.admins)) {
    for (const a of clean.admins) a.name = sanitizeDisplayName(a.name, 'Admin', 24);
  }

  const check = validateSaveState(clean);
  if (!check.ok) return { ok: false, futureVersion: check.futureVersion, errors: check.errors };
  return { ok: true, state: clean, migratedFrom, migrationNotes };
}

export function exportSaveEnvelope(state, meta = {}) {
  const clean = stripSecretsDeep(cloneState(state));
  delete clean.undoLedger;
  return JSON.stringify({
    format: 'HikoServerTycoonSave',
    exportedSchemaVersion: SCHEMA_VERSION,
    exportedAt: meta.exportedAt || new Date().toISOString(),
    note: 'Imported saves always load as unranked local runs.',
    state: clean
  }, null, 2);
}

export function importSaveJson(rawText) {
  const parsed = parseAndValidateSaveJson(rawText);
  if (!parsed.ok) return parsed;

  const candidate = parsed.data?.format === 'HikoServerTycoonSave' && parsed.data?.state
    ? parsed.data.state
    : parsed.data;

  const migrated = migrateSaveState(candidate);
  if (!migrated.ok) return migrated;

  const importedState = migrated.state;
  importedState.rankedStatus = 'unranked';
  importedState.seasonId = null;
  if (importedState.mode === 'online_coop') importedState.mode = 'local_coop';
  delete importedState.undoLedger;

  return { ok: true, state: importedState, migratedFrom: migrated.migratedFrom, migrationNotes: migrated.migrationNotes };
}
