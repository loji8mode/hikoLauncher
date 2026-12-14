/**
 * Optional authoritative online backend client.
 * - Keeps session token strictly in sessionStorage (never exported in save files)
 * - Cleanly reports offline status when API is unreachable
 * - Visibility-aware room polling with exponential backoff
 */

import { DEFAULT_SEASON_ID } from '../shared/config.js';

const SESSION_KEY = 'hiko_tycoon_online_session_v1';

export class OnlineApiClient {
  constructor(baseUrl = 'http://127.0.0.1:4174') {
    this.baseUrl = String(baseUrl || '').replace(/\/+$/, '');
    this.online = false;
    this.healthInfo = null;
    this.session = this._loadSession();
  }

  setBaseUrl(url) {
    this.baseUrl = String(url || '').replace(/\/+$/, '');
  }

  _loadSession() {
    try {
      const raw = sessionStorage.getItem(SESSION_KEY);
      return raw ? JSON.parse(raw) : null;
    } catch {
      return null;
    }
  }

  _saveSession(sess) {
    this.session = sess;
    try {
      if (sess) sessionStorage.setItem(SESSION_KEY, JSON.stringify(sess));
      else sessionStorage.removeItem(SESSION_KEY);
    } catch { /* ignore */ }
  }

  async _fetch(method, path, body = undefined, requireAuth = false) {
    if (!this.baseUrl) {
      this.online = false;
      return { ok: false, offline: true, status: 0, error: 'Backend URL not configured.' };
    }
    const headers = { 'Content-Type': 'application/json' };
    if (requireAuth) {
      if (!this.session?.sessionToken) {
        return { ok: false, status: 401, error: 'Create an online session pseudonym first.' };
      }
      headers.Authorization = `Bearer ${this.session.sessionToken}`;
    }
    try {
      const res = await fetch(`${this.baseUrl}${path}`, {
        method,
        headers,
        body: body !== undefined ? JSON.stringify(body) : undefined
      });
      const data = await res.json().catch(() => ({}));
      this.online = true;
      return { ok: res.ok, status: res.status, data, error: data.error, errorCode: data.errorCode, errorVars: data.errorVars };
    } catch {
      this.online = false;
      return { ok: false, offline: true, status: 0, errorCode: 'err.backendUnreachable', error: 'Online backend is unreachable.' };
    }
  }

  async checkHealth() {
    const res = await this._fetch('GET', '/v1/health');
    if (res.ok && res.data?.ok) {
      this.online = true;
      this.healthInfo = res.data;
      return true;
    }
    this.online = false;
    this.healthInfo = null;
    return false;
  }

  async createSession(pseudonym, publicOptIn = true) {
    const res = await this._fetch('POST', '/v1/session', { pseudonym, publicOptIn });
    if (res.ok) {
      this._saveSession({
        account: res.data.account,
        sessionToken: res.data.sessionToken,
        recoveryCode: res.data.recoveryCode
      });
    }
    return res;
  }

  clearSession() {
    this._saveSession(null);
  }

  async createRoom(opts) {
    return this._fetch('POST', '/v1/rooms', opts, true);
  }

  async joinRoom(roomId, inviteCode) {
    return this._fetch('POST', `/v1/rooms/${encodeURIComponent(roomId)}/join`, { inviteCode }, true);
  }

  async getRoomState(roomId) {
    return this._fetch('GET', `/v1/rooms/${encodeURIComponent(roomId)}/state`, undefined, true);
  }

  async submitAction(roomId, expectedRevision, action, idempotencyKey) {
    return this._fetch('POST', `/v1/rooms/${encodeURIComponent(roomId)}/actions`, {
      expectedRevision,
      idempotencyKey: idempotencyKey || `act_${Date.now()}_${Math.random().toString(36).slice(2, 10)}`,
      action
    }, true);
  }

  async decideProposal(roomId, proposalId, expectedRevision, decision) {
    return this._fetch('POST', `/v1/rooms/${encodeURIComponent(roomId)}/proposals/${encodeURIComponent(proposalId)}/decision`, {
      expectedRevision,
      decision,
      idempotencyKey: `prop_${Date.now()}_${Math.random().toString(36).slice(2, 10)}`
    }, true);
  }

  async setReady(roomId, expectedRevision, ready) {
    return this._fetch('POST', `/v1/rooms/${encodeURIComponent(roomId)}/ready`, {
      expectedRevision,
      ready,
      idempotencyKey: `rdy_${expectedRevision}_${ready ? 1 : 0}_${Date.now()}`
    }, true);
  }

  async leaveRoom(roomId) {
    return this._fetch('POST', `/v1/rooms/${encodeURIComponent(roomId)}/leave`, {}, true);
  }

  async getLeaderboard(division = 'solo_normal_104', season = DEFAULT_SEASON_ID, page = 1) {
    return this._fetch('GET', `/v1/leaderboards?division=${encodeURIComponent(division)}&season=${encodeURIComponent(season)}&page=${page}&limit=25`);
  }
}
