/**
 * Strict state, action, and save import validation (v0.2.0).
 * Guards against prototype pollution, NaN/Infinity, oversized payloads,
 * duplicate entity IDs, broken host references, and invalid money amounts.
 */

import {
  SCHEMA_VERSION,
  DIFFICULTIES,
  GAME_VERSIONS,
  SERVER_LOADERS,
  SERVER_STYLES,
  REQUIRED_PART_IDS,
  MAX_PART_TIER,
  MAX_SAFE_MONEY_CENTS,
  EVENT_COOLDOWN_DAYS
} from './config.js';

const FORBIDDEN_KEYS = new Set(['__proto__', 'constructor', 'prototype']);

export function hasPrototypePollutionKeys(obj, depth = 0) {
  if (depth > 25) return true;
  if (obj === null || typeof obj !== 'object') return false;
  if (Array.isArray(obj)) {
    for (let i = 0; i < obj.length; i++) {
      if (hasPrototypePollutionKeys(obj[i], depth + 1)) return true;
    }
    return false;
  }
  for (const key of Object.keys(obj)) {
    if (FORBIDDEN_KEYS.has(key)) return true;
    if (hasPrototypePollutionKeys(obj[key], depth + 1)) return true;
  }
  return false;
}

export function stripUnsafeKeys(obj, depth = 0) {
  if (depth > 25 || obj === null || typeof obj !== 'object') return obj;
  if (Array.isArray(obj)) return obj.map((item) => stripUnsafeKeys(item, depth + 1));
  const out = {};
  for (const [k, v] of Object.entries(obj)) {
    if (FORBIDDEN_KEYS.has(k)) continue;
    out[k] = stripUnsafeKeys(v, depth + 1);
  }
  return out;
}

export function isSafeInt(n, min = -MAX_SAFE_MONEY_CENTS, max = MAX_SAFE_MONEY_CENTS) {
  return typeof n === 'number' && Number.isInteger(n) && n >= min && n <= max;
}

export function isFiniteNum(n, min = -1e12, max = 1e12) {
  return typeof n === 'number' && Number.isFinite(n) && n >= min && n <= max;
}

export function validateSaveState(state) {
  const errors = [];

  if (!state || typeof state !== 'object' || Array.isArray(state)) {
    return { ok: false, errors: ['Save payload must be a JSON object.'] };
  }
  if (hasPrototypePollutionKeys(state)) {
    return { ok: false, errors: ['Unsafe object keys detected in save payload.'] };
  }

  if (!isSafeInt(state.schemaVersion, 1, 1000)) {
    errors.push('Invalid or missing schemaVersion.');
  } else if (state.schemaVersion > SCHEMA_VERSION) {
    return {
      ok: false,
      futureVersion: true,
      errors: [`Unsupported future save schema v${state.schemaVersion} (current supported v${SCHEMA_VERSION}).`]
    };
  }

  if (!DIFFICULTIES[state.difficulty]) errors.push(`Invalid difficulty: ${state.difficulty}`);
  if (!['solo', 'local_coop', 'online_coop'].includes(state.mode)) errors.push(`Invalid mode: ${state.mode}`);
  if (!['challenge', 'sandbox'].includes(state.gameMode)) errors.push(`Invalid gameMode: ${state.gameMode}`);
  if (!isSafeInt(state.week, 1, 10_000_000)) errors.push('Invalid week index.');
  if (!isSafeInt(state.day, 0, 100_000_000)) errors.push('Invalid day index.');
  if (!isSafeInt(state.revision, 0, 100_000_000)) errors.push('Invalid revision.');
  if (!isSafeInt(state.treasuryCents, -MAX_SAFE_MONEY_CENTS, MAX_SAFE_MONEY_CENTS)) errors.push('Invalid treasuryCents.');
  if (!isSafeInt(state.seed, 1, 0xffffffff)) errors.push('Invalid seed.');
  if (!isSafeInt(state.rngState, 1, 0xffffffff)) errors.push('Invalid rngState.');

  if (!Array.isArray(state.hosts) || state.hosts.length === 0 || state.hosts.length > 5000) {
    errors.push('Hosts list must contain between 1 and 5000 entries.');
  } else {
    const hostIds = new Set();
    for (const h of state.hosts) {
      if (!h || typeof h.id !== 'string' || !h.id || hostIds.has(h.id)) {
        errors.push(`Duplicate or invalid host ID: ${h?.id}`);
        break;
      }
      hostIds.add(h.id);
      if (!h.parts || typeof h.parts !== 'object') {
        errors.push(`Host ${h.id} missing parts.`);
        continue;
      }
      for (const partId of REQUIRED_PART_IDS) {
        if (!isSafeInt(h.parts[partId], 0, MAX_PART_TIER)) {
          errors.push(`Host ${h.id} part ${partId} out of bounds.`);
        }
      }
      if (!isFiniteNum(h.condition, 0, 100)) errors.push(`Host ${h.id} condition out of bounds.`);
    }

    if (!Array.isArray(state.logicalServers) || state.logicalServers.length > 2000) {
      errors.push('Invalid logicalServers list.');
    } else {
      const srvIds = new Set();
      for (const s of state.logicalServers) {
        if (!s || typeof s.id !== 'string' || !s.id || srvIds.has(s.id)) {
          errors.push(`Duplicate or invalid server ID: ${s?.id}`);
          break;
        }
        srvIds.add(s.id);
        if (!hostIds.has(s.hostId) && s.status !== 'archived') {
          errors.push(`Server ${s.id} references missing host ${s.hostId}.`);
        }
        if (!GAME_VERSIONS.includes(s.version)) errors.push(`Server ${s.id} unsupported version ${s.version}.`);
        if (!SERVER_LOADERS[s.loader]) errors.push(`Server ${s.id} unsupported loader ${s.loader}.`);
        if (!SERVER_STYLES[s.style]) errors.push(`Server ${s.id} unsupported style ${s.style}.`);
        if (s.pendingEvent && isSafeInt(s.lastEventStartDay, -1000, 100_000_000)) {
          const schedDay = s.pendingEvent.startDay;
          if (!isSafeInt(schedDay, 0, 100_000_000) || (schedDay - s.lastEventStartDay) < EVENT_COOLDOWN_DAYS) {
            errors.push(`Server ${s.id} pending event violates 30-day cooldown.`);
          }
        }
        if (s.cohorts && typeof s.cohorts === 'object') {
          for (const [cid, c] of Object.entries(s.cohorts)) {
            if (!isSafeInt(c?.members, 0, 10_000_000)) errors.push(`Server ${s.id} cohort ${cid} invalid members.`);
            if (!isFiniteNum(c?.satisfaction, 0, 100)) errors.push(`Server ${s.id} cohort ${cid} invalid satisfaction.`);
          }
        }
      }
    }
  }

  if (!Array.isArray(state.admins) || state.admins.length < 1 || state.admins.length > 2) {
    errors.push('Admins must have 1 or 2 entries.');
  } else {
    const adminIds = new Set();
    for (const a of state.admins) {
      if (!a || typeof a.id !== 'string' || adminIds.has(a.id)) errors.push(`Invalid or duplicate admin ID: ${a?.id}`);
      adminIds.add(a?.id);
      if (!isFiniteNum(a?.burnout, 0, 100)) errors.push(`Admin ${a?.id} burnout out of bounds.`);
    }
  }

  if (!Array.isArray(state.staff) || state.staff.length > 500) errors.push('Invalid staff array.');

  return { ok: errors.length === 0, errors };
}

export function parseAndValidateSaveJson(rawText, maxBytes = 2 * 1024 * 1024) {
  if (typeof rawText !== 'string' || rawText.length === 0) return { ok: false, errors: ['Empty save JSON.'] };
  if (rawText.length > maxBytes) return { ok: false, errors: [`Save file exceeds maximum size limit (${Math.round(maxBytes / 1024)} KB).`] };
  let parsed;
  try { parsed = JSON.parse(rawText); } catch (err) { return { ok: false, errors: [`Malformed JSON: ${err.message}`] }; }
  if (hasPrototypePollutionKeys(parsed)) return { ok: false, errors: ['Rejected save containing unsafe prototype keys.'] };
  return { ok: true, data: parsed };
}
