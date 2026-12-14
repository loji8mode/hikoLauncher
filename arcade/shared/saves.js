/**
 * Pure Save-Slot Selection & New-Player Tutorial State Helpers (v0.3.2).
 *
 * Used by both the browser UI (web/src/storage.js, web/src/main.js, web/src/views/menu.js)
 * and Node.js unit tests to ensure consistent save/Continue/tutorial behavior.
 */

export function isSaveCompleted(slot) {
  if (!slot || typeof slot !== 'object') return false;
  if (typeof slot.challengeCompleted === 'boolean') return slot.challengeCompleted;
  if (slot.state && typeof slot.state.challengeCompleted === 'boolean') {
    return slot.state.challengeCompleted;
  }
  if (typeof slot.stateJson === 'string' && slot.stateJson.length > 0) {
    try {
      const parsed = JSON.parse(slot.stateJson);
      return Boolean(parsed?.challengeCompleted);
    } catch {
      return false;
    }
  }
  return false;
}

export function getSaveFinalScore(slot) {
  if (!slot || typeof slot !== 'object') return null;
  if (Number.isFinite(slot.finalScore)) return slot.finalScore;
  if (Number.isFinite(slot.state?.challengeFinalSummary?.finalScore)) {
    return slot.state.challengeFinalSummary.finalScore;
  }
  if (typeof slot.stateJson === 'string' && slot.stateJson.length > 0) {
    try {
      const parsed = JSON.parse(slot.stateJson);
      if (Number.isFinite(parsed?.challengeFinalSummary?.finalScore)) {
        return parsed.challengeFinalSummary.finalScore;
      }
    } catch {
      return null;
    }
  }
  return null;
}

/**
 * Returns the most recently played unfinished, playable save slot, or null if
 * no saves exist or every saved game is completed.
 */
export function getContinueCandidate(slots) {
  if (!Array.isArray(slots) || slots.length === 0) return null;
  const playable = slots
    .filter((s) => s && s.slotId !== '__autosave_backup__' && !isSaveCompleted(s))
    .sort((a, b) => String(b.updatedAt || '').localeCompare(String(a.updatedAt || '')));
  return playable[0] || null;
}

/**
 * Checks whether any existing or migrated save slot represents a completed game.
 */
export function hasAnyCompletedSave(slots) {
  if (!Array.isArray(slots) || slots.length === 0) return false;
  return slots.some((s) => s && s.slotId !== '__autosave_backup__' && isSaveCompleted(s));
}

/**
 * Migrates/syncs persistent player-level `firstGameCompleted` setting when
 * completed saves from older versions exist. Never resets `true` back to `false`.
 */
export function syncExperiencedPlayerSetting(settings, slots = []) {
  const already = Boolean(settings?.firstGameCompleted);
  if (already) return { settings: { ...settings, firstGameCompleted: true }, changed: false };
  if (hasAnyCompletedSave(slots)) {
    return { settings: { ...settings, firstGameCompleted: true }, changed: true };
  }
  return { settings: { ...settings, firstGameCompleted: false }, changed: false };
}

/**
 * Automatic tutorials & beginner hints appear by default ONLY for new players
 * who have not yet completed their first game.
 */
export function shouldEnableTutorialByDefault(settings, slots = []) {
  return !(Boolean(settings?.firstGameCompleted) || hasAnyCompletedSave(slots));
}
