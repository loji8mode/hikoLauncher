/**
 * Local settings (localStorage) and multi-slot save persistence (IndexedDB with backup & safe error recovery).
 * Separate from authoritative online saves (online saves are never silently mixed into offline ranked saves).
 */

import { migrateSaveState, exportSaveEnvelope, importSaveJson } from '../shared/migrations.js';
import { isSaveCompleted, getSaveFinalScore } from '../shared/saves.js';

const SETTINGS_KEY = 'hiko_server_tycoon_settings_v1';
const DB_NAME = 'hiko_server_tycoon_db';
const DB_VERSION = 1;
const STORE_SAVES = 'saves';

export const DEFAULT_SETTINGS = {
  language: 'en',
  theme: 'system',       // 'system' | 'light' | 'dark'
  fontSize: 'normal',    // 'small' | 'normal' | 'large'
  reducedMotion: false,
  masterVolume: 75,
  musicVolume: 55,
  sfxVolume: 80,
  muted: false,
  pauseAudioOnHide: true,
  apiBaseUrl: 'http://127.0.0.1:4174',
  firstGameCompleted: false
};

export function loadSettings() {
  try {
    const raw = localStorage.getItem(SETTINGS_KEY);
    if (!raw) return { ...DEFAULT_SETTINGS };
    const parsed = JSON.parse(raw);
    return { ...DEFAULT_SETTINGS, ...parsed };
  } catch {
    return { ...DEFAULT_SETTINGS };
  }
}

export function saveSettings(settings) {
  const merged = { ...DEFAULT_SETTINGS, ...settings };
  try {
    localStorage.setItem(SETTINGS_KEY, JSON.stringify(merged));
  } catch {
    // ignore quota on tiny settings object
  }
  applySettingsToDocument(merged);
  return merged;
}

export function applySettingsToDocument(settings) {
  const root = document.documentElement;
  if (settings.theme === 'light' || settings.theme === 'dark') {
    root.setAttribute('data-theme', settings.theme);
  } else {
    root.removeAttribute('data-theme');
  }
  root.setAttribute('data-font-size', settings.fontSize || 'normal');
  root.setAttribute('data-reduced-motion', settings.reducedMotion ? 'true' : 'false');
}

function openSavesDb() {
  return new Promise((resolve, reject) => {
    if (typeof indexedDB === 'undefined') {
      reject(new Error('IndexedDB unavailable'));
      return;
    }
    const req = indexedDB.open(DB_NAME, DB_VERSION);
    req.onupgradeneeded = () => {
      const db = req.result;
      if (!db.objectStoreNames.contains(STORE_SAVES)) {
        db.createObjectStore(STORE_SAVES, { keyPath: 'slotId' });
      }
    };
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error || new Error('Failed opening IndexedDB'));
  });
}

async function idbOp(mode, fn) {
  const db = await openSavesDb();
  return new Promise((resolve, reject) => {
    const tx = db.transaction(STORE_SAVES, mode);
    const store = tx.objectStore(STORE_SAVES);
    const result = fn(store);
    tx.oncomplete = () => resolve(result?.result ?? result);
    tx.onerror = () => reject(tx.error || new Error('IndexedDB transaction failed'));
    tx.onabort = () => reject(tx.error || new Error('IndexedDB transaction aborted (possible storage quota)'));
  });
}

export async function listSaveSlots() {
  try {
    const all = await idbOp('readonly', (store) => store.getAll());
    return (all || [])
      .filter((s) => s.slotId !== '__autosave_backup__')
      .map((s) => ({
        ...s,
        challengeCompleted: isSaveCompleted(s),
        finalScore: getSaveFinalScore(s)
      }))
      .sort((a, b) => String(b.updatedAt).localeCompare(String(a.updatedAt)));
  } catch {
    return [];
  }
}

export async function saveToSlot(slotId, label, state) {
  const now = new Date().toISOString();
  const payload = {
    slotId,
    label: String(label || state.company?.name || slotId).slice(0, 48),
    updatedAt: now,
    week: state.week,
    day: state.day,
    difficulty: state.difficulty,
    mode: state.mode,
    gameMode: state.gameMode || 'challenge',
    challengeDuration: state.challengeDuration || null,
    challengeCompleted: Boolean(state.challengeCompleted),
    finalScore: state.challengeFinalSummary?.finalScore ?? null,
    finalGrade: state.challengeFinalSummary?.grade ?? null,
    companyName: state.company?.name || 'Hiko Hosting',
    treasuryCents: state.treasuryCents,
    lifetimeScore: state.scoreHistory?.lifetimeScore || 0,
    stateJson: JSON.stringify(state)
  };
  try {
    // Keep last-good backup before overwriting autosave
    if (slotId === 'autosave') {
      const prev = await idbOp('readonly', (s) => s.get('autosave')).catch(() => null);
      if (prev) {
        await idbOp('readwrite', (s) => s.put({ ...prev, slotId: '__autosave_backup__' }));
      }
    }
    await idbOp('readwrite', (s) => s.put(payload));
    return { ok: true, slot: payload };
  } catch (err) {
    return {
      ok: false,
      error: `Could not save to local storage (${err.message}). Export your save as JSON to avoid losing progress.`
    };
  }
}

export async function loadFromSlot(slotId) {
  try {
    const rec = await idbOp('readonly', (s) => s.get(slotId));
    if (!rec) return { ok: false, error: 'Save slot not found.' };
    const parsed = JSON.parse(rec.stateJson);
    const mig = migrateSaveState(parsed);
    if (!mig.ok) {
      // Attempt automatic backup recovery if autosave was corrupt
      if (slotId === 'autosave') {
        const bak = await idbOp('readonly', (s) => s.get('__autosave_backup__')).catch(() => null);
        if (bak) {
          const bakMig = migrateSaveState(JSON.parse(bak.stateJson));
          if (bakMig.ok) return { ok: true, state: bakMig.state, recoveredFromBackup: true };
        }
      }
      return { ok: false, error: mig.errors.join(' ') };
    }
    return { ok: true, state: mig.state, meta: rec };
  } catch (err) {
    return { ok: false, error: `Failed loading save slot: ${err.message}` };
  }
}

export async function deleteSaveSlot(slotId) {
  try {
    await idbOp('readwrite', (s) => s.delete(slotId));
    return { ok: true };
  } catch (err) {
    return { ok: false, error: err.message };
  }
}

export async function renameSaveSlot(slotId, newLabel) {
  try {
    const rec = await idbOp('readonly', (s) => s.get(slotId));
    if (!rec) return { ok: false, error: 'Slot not found.' };
    rec.label = String(newLabel || rec.label).trim().slice(0, 48) || rec.label;
    await idbOp('readwrite', (s) => s.put(rec));
    return { ok: true };
  } catch (err) {
    return { ok: false, error: err.message };
  }
}

export async function copySaveSlot(sourceSlotId, newSlotId, newLabel) {
  const loaded = await loadFromSlot(sourceSlotId);
  if (!loaded.ok) return loaded;
  return saveToSlot(newSlotId, newLabel, loaded.state);
}

export function downloadSaveJson(state, filenamePrefix = 'hiko-server-tycoon') {
  const json = exportSaveEnvelope(state);
  const blob = new Blob([json], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = `${filenamePrefix}-w${state.week}.json`;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export { importSaveJson };
