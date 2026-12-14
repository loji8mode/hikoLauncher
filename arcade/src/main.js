/**
 * Hiko Server Tycoon v0.3.0 — Main Application Controller & Redesigned Strategy Dashboard.
 *
 * Key v0.3.0 upgrades:
 * - Dynamic semantic status colors with readable status labels & icons on all 9 HUD stats
 * - Exact Weekly Balance Change ("Зміна за тиждень") + clickable Interactive Financial Breakdown
 * - Interactive Diagnostics Strip & Panel replacing passive "SERVER LOAD WARNING"
 * - Compact two-column Main Workspace: Interactive Clickable Hosts Canvas + Selected Host & Live Ops Card
 * - Permanent committed decisions (zero Undo / Rollback button)
 * - 100% complete live-switchable English & Ukrainian localization
 */

import { createNewGameState, getAvailableCashCents, getCompanyActiveMembers, getTotalServerMembers, isHostMaxed } from '../shared/state.js';
import { applyAction, canAdvanceWeek } from '../shared/actions.js';
import { advanceWeek, forecast } from '../shared/simulation.js';
import { evaluateHudStatuses, getUtilizationTone, getStabilityStatus } from '../shared/status.js';
import { RANDOM_EVENTS_BY_ID } from '../shared/events-catalog.js';
import { DIFFICULTIES, DEFAULT_SEASON_ID, STAFF_ROLES, getInfrastructureStage } from '../shared/config.js';
import { getContinueCandidate, syncExperiencedPlayerSetting, shouldEnableTutorialByDefault } from '../shared/saves.js';

import { el, clear, progressMeter } from './dom.js';
import { loadLocale, t, plural, fmtMoney, fmtSignedMoney, fmtNum, getLang, localizeError } from './i18n.js';
import {
  DEFAULT_SETTINGS, loadSettings, saveSettings, applySettingsToDocument,
  listSaveSlots, saveToSlot, loadFromSlot, deleteSaveSlot, downloadSaveJson, importSaveJson
} from './storage.js';
import { AudioController } from './audio.js';
import { OnlineApiClient } from './api.js';
import { CatalogStore } from './catalog.js';
import { InfrastructureScene } from './scene.js';

import { renderMenuView, renderLeaderboardsPanel } from './views/menu.js';
import { renderSettingsView } from './views/settings.js';
import { renderUpgradesPanel } from './panels/upgrades.js';
import { renderMinecraftPanel } from './panels/minecraft.js';
import { renderPromotionPanel } from './panels/promotion.js';
import { renderTeamPanel } from './panels/team.js';
import { renderDiagnosticsPanel } from './panels/diagnostics.js';
import { renderFinancePanel } from './panels/finance.js';
import { buildWeeklyReportBody, buildChallengeFinaleBody } from './panels/report.js';

const TUTORIAL_STEPS = [
  {
    en: '1/6: Welcome! You get 5 Action Points each week. Upgrade hardware, tune worlds, or promote — spend your AP and resolve any active event before clicking Next Week.',
    uk: '1/6: Вітаємо! У вас є 5 очок дій щотижня. Покращуйте залізо, світи чи промо — витратьте AP і розв’яжіть активну подію, щоб перейти до наступного тижня.'
  },
  {
    en: '2/6: Hardware upgrades apply immediately in the current week! Click your server or open "Upgrades" to relieve CPU, RAM, cooling, or power pressure right away.',
    uk: '2/6: Апгрейди заліза діють миттєво в поточному тижні! Натисніть на хост або «Апгрейди», щоб одразу зняти навантаження CPU, RAM чи охолодження.'
  },
  {
    en: '3/6: Open "Minecraft" → "Mods" to pick Content Mods (attract players) or Optimization Mods like Lithium & FerriteCore (cut lag). You can optimize each world once per week!',
    uk: '3/6: Відкрийте «Minecraft» → «Моди» для контентних або оптимізаційних модів (Lithium, FerriteCore). Кожен світ можна оптимізувати один раз на тиждень!'
  },
  {
    en: '4/6: Weekly Events often feature special Technician, Media Team, or Moderator choices. Hire a role in "Team" and its special option unlocks immediately this same week!',
    uk: '4/6: Події тижня часто мають спецваріанти для Техніка, Медіакоманди чи Модератора. Найміть роль у «Команді» — і варіант відкриється одразу в цьому ж тижні!'
  },
  {
    en: '5/6: Click "Weekly Balance Change" anytime to inspect exact cash flow, popularity-scaled service costs, and next-week operating forecasts.',
    uk: '5/6: Натисніть «Зміна за тиждень» у будь-який момент, щоб переглянути точний рух коштів, витрати від популярності та прогноз.'
  },
  {
    en: '6/6: Max all 8 parts on a host to buy the next machine. Max 10 hosts simultaneously to unlock Fictional Supertechnologies!',
    uk: '6/6: Прокачайте всі 8 частин хоста, щоб купити наступний. 10 максимальних хостів відкривають Фантастичні супертехнології!'
  }
];

class HikoServerTycoonApp {
  constructor() {
    this.appRoot = document.getElementById('app');
    this.modalRoot = document.getElementById('modal-root');
    this.toastRoot = document.getElementById('toast-root');

    this.settings = loadSettings();
    applySettingsToDocument(this.settings);

    this.audio = new AudioController(this.settings);
    this.api = new OnlineApiClient(this.settings.apiBaseUrl);
    this.catalog = new CatalogStore();

    this.screen = 'menu';
    this.menuSubView = 'new';
    this.openPanelId = null; // null | 'upgrades' | 'minecraft' | 'promotion' | 'team' | 'diagnostics' | 'finance' | 'menu' | 'settings' | 'leaderboards'
    this.mcPanelSub = 'worlds';
    this.state = null;
    this.onlineRoom = null;
    this.pollTimer = null;

    this.sceneCanvas = null;
    this.sceneRenderer = null;

    this.saveSlots = [];
    this.hasAutosave = false;
    this.continueSlot = null;
    this.selectedHostId = null;
    this.selectedServerId = null;
    this.selectedModIds = new Set();

    this.modsFilter = { query: '', tab: 'recommended', sort: 'popular', page: 1 };
    this.leaderboardState = { team: 'solo', diff: 'normal', dur: 104, entries: [], loading: false };
    this.pendingFloatReport = null;
    this.floatLayerEl = null;

    this.newGameDraft = {
      gameMode: 'challenge',
      challengeDuration: 104,
      mode: 'solo',
      difficulty: 'normal',
      companyName: 'Hiko Hosting',
      firstServerName: 'Hiko SMP',
      firstServerVersion: '1.21.1',
      firstServerLoader: 'fabric',
      firstServerStyle: 'smp',
      pseudonym: '',
      seed: '',
      tutorialEnabled: !this.settings.firstGameCompleted
    };
    this.joinDraft = { pseudonym: '', roomId: '', inviteCode: '' };
    this.newServerDraft = { name: 'Modded Frontier', version: '1.21.1', loader: 'fabric', style: 'modded' };
    this.eventDraft = { title: '', description: '', category: 'building', budgetDollars: 60, delegatedToStaff: false };

    window.addEventListener('keydown', (e) => {
      if (e.key === 'Escape' && this.modalRoot.firstChild) this.closeModal();
    });
    document.addEventListener('visibilitychange', () => {
      if (!document.hidden && this.onlineRoom) this.syncOnlineRoom(true);
    });
  }

  async init() {
    await loadLocale(this.settings.language);
    const params = new URLSearchParams(window.location.search);
    if (params.has('room') && params.has('invite')) {
      this.joinDraft.roomId = params.get('room') || '';
      this.joinDraft.inviteCode = params.get('invite') || '';
      this.menuSubView = 'join';
      window.history.replaceState({}, document.title, window.location.pathname);
    }
    await Promise.all([this.refreshSaves(), this.checkBackendHealth()]);
    this.newGameDraft.tutorialEnabled = shouldEnableTutorialByDefault(this.settings, this.saveSlots);
    this.render();
  }

  async checkBackendHealth() {
    await this.api.checkHealth();
    this.render();
  }

  async updateApiBaseUrl(url) {
    this.updateSettings({ apiBaseUrl: url });
    this.api.setBaseUrl(url);
    await this.checkBackendHealth();
  }

  async setLanguage(lang) {
    await loadLocale(lang);
    this.updateSettings({ language: lang });
  }

  cycleTheme() {
    const order = ['system', 'light', 'dark'];
    this.updateSettings({ theme: order[(order.indexOf(this.settings.theme) + 1) % order.length] });
  }

  updateSettings(patch) {
    this.settings = saveSettings({ ...this.settings, ...patch });
    this.audio.applySettings(this.settings);
    this.render();
    if (this.openPanelId) this.refreshOpenPanel();
  }

  resetPreferencesOnly() {
    this.settings = saveSettings({
      ...DEFAULT_SETTINGS,
      firstGameCompleted: Boolean(this.settings.firstGameCompleted)
    });
    this.audio.applySettings(this.settings);
    loadLocale(this.settings.language).then(() => {
      this.toast(t('toast.prefsReset'));
      this.render();
      if (this.openPanelId) this.refreshOpenPanel();
    });
  }

  markFirstGameCompleted() {
    if (!this.settings.firstGameCompleted) {
      this.settings = saveSettings({ ...this.settings, firstGameCompleted: true });
    }
    this.newGameDraft.tutorialEnabled = false;
  }

  async refreshSaves() {
    this.saveSlots = await listSaveSlots();
    const synced = syncExperiencedPlayerSetting(this.settings, this.saveSlots);
    if (synced.changed) {
      this.settings = saveSettings(synced.settings);
      this.newGameDraft.tutorialEnabled = false;
    }
    this.continueSlot = getContinueCandidate(this.saveSlots);
    this.hasAutosave = Boolean(this.continueSlot);
  }

  async archiveCompletedChallenge(state) {
    if (!state || !state.challengeCompleted) return;
    this.markFirstGameCompleted();
    const archiveId = `completed_${state.runId || Date.now()}`;
    const label = `${state.company?.name || 'Challenge'} (${state.challengeDuration || 104}w ★)`;
    await saveToSlot(archiveId, label, state);
    if (!this.onlineRoom) {
      await saveToSlot('autosave', `${state.company?.name || 'Challenge'} (Autosave)`, state);
    }
    await this.refreshSaves();
  }

  async refreshSavesAndRender() {
    await this.refreshSaves();
    this.render();
  }

  getCurrentActorId() {
    if (this.onlineRoom) return this.onlineRoom.yourActorId || 'admin_1';
    return this.state?.activeActorId || 'admin_1';
  }

  toast(message, tone = 'ok') {
    const node = el('div', { class: `toast ${tone}`, text: message });
    this.toastRoot.appendChild(node);
    setTimeout(() => node.remove(), 3800);
  }

  openModal(title, contentNode, panelId = null) {
    if (this.floatLayerEl) {
      this.floatLayerEl.remove();
      this.floatLayerEl = null;
    }
    this.openPanelId = panelId;
    clear(this.modalRoot);
    const closeBtn = el('button', { type: 'button', class: 'btn sm', onClick: () => this.closeModal(), text: t('common.close') });
    const card = el('div', { class: 'modal-card', role: 'dialog', 'aria-modal': 'true', 'aria-label': title },
      el('div', { class: 'card-header' }, el('h2', { text: title }), closeBtn),
      contentNode
    );
    const backdrop = el('div', { class: 'modal-backdrop', onClick: (e) => { if (e.target === backdrop) this.closeModal(); } }, card);
    this.modalRoot.appendChild(backdrop);
    closeBtn.focus();
  }

  closeModal() {
    const closingReport = this.pendingFloatReport;
    this.pendingFloatReport = null;
    this.openPanelId = null;
    clear(this.modalRoot);
    if (closingReport && this.screen === 'game') {
      this.spawnWeeklyFloatIndicators(closingReport);
    }
  }

  spawnWeeklyFloatIndicators(report) {
    if (!report) return;
    if (this.floatLayerEl) {
      this.floatLayerEl.remove();
      this.floatLayerEl = null;
    }

    const pills = [];
    const cashDelta = report.actualBalanceChangeCents ?? 0;
    if (cashDelta !== 0) {
      pills.push({
        label: t('float.cash'),
        val: fmtSignedMoney(cashDelta),
        tone: cashDelta > 0 ? 'good' : 'danger'
      });
    }
    const netPlayers = report.netMemberDelta ?? 0;
    if (netPlayers !== 0) {
      pills.push({
        label: t('float.players'),
        val: `${netPlayers > 0 ? '+' : '−'}${fmtNum(Math.abs(netPlayers), 0)}`,
        tone: netPlayers > 0 ? 'good' : 'danger'
      });
    }
    const popDelta = report.popularityDelta ?? 0;
    if (popDelta !== 0) {
      pills.push({
        label: t('float.pop'),
        val: `${popDelta > 0 ? '+' : '−'}${Math.abs(popDelta)}`,
        tone: popDelta > 0 ? 'good' : 'warn'
      });
    }
    const stabDelta = report.stabilityDelta ?? 0;
    if (stabDelta !== 0) {
      pills.push({
        label: t('float.stab'),
        val: `${stabDelta > 0 ? '+' : '−'}${Math.abs(stabDelta)}%`,
        tone: stabDelta > 0 ? 'good' : 'danger'
      });
    }
    const burnDelta = report.burnoutDelta ?? 0;
    if (burnDelta !== 0) {
      pills.push({
        label: t('float.burnout'),
        val: `${burnDelta > 0 ? '+' : '−'}${Math.abs(burnDelta)}`,
        tone: burnDelta < 0 ? 'good' : 'warn'
      });
    }

    if (pills.length === 0) return;

    const layer = el('div', { class: 'float-feedback-layer', id: 'weekly-float-indicators', role: 'status', 'aria-live': 'polite' },
      ...pills.map((p, idx) =>
        el('div', { class: `float-pill ${p.tone}`, style: `animation-delay:${idx * 90}ms` },
          el('span', { class: 'fp-lbl', text: p.label }),
          el('span', { class: 'fp-val', text: p.val })
        )
      )
    );
    document.body.appendChild(layer);
    this.floatLayerEl = layer;
    setTimeout(() => {
      if (this.floatLayerEl === layer) {
        layer.remove();
        this.floatLayerEl = null;
      }
    }, 3200);
  }

  confirmModal(title, message, onConfirm) {
    const prevPanel = this.openPanelId;
    const body = el('div', {},
      el('p', { class: 'small', text: message }),
      el('div', { class: 'btn-row mt-2' },
        el('button', {
          type: 'button',
          class: 'btn danger',
          onClick: async () => {
            this.closeModal();
            await onConfirm();
            if (prevPanel && prevPanel !== 'menu' && this.screen === 'game') {
              this.openGameplayPanel(prevPanel);
            }
          },
          text: t('common.confirm')
        }),
        el('button', { type: 'button', class: 'btn', onClick: () => { if (prevPanel) this.openGameplayPanel(prevPanel); else this.closeModal(); }, text: t('common.cancel') })
      )
    );
    this.openModal(title, body, null);
  }

  openGameplayPanel(panelId) {
    this.audio.playSfx('click');
    if (panelId === 'upgrades') this.openModal(t('panel.upgrades.title'), renderUpgradesPanel(this), 'upgrades');
    else if (panelId === 'minecraft') this.openModal(t('panel.minecraft.title'), renderMinecraftPanel(this), 'minecraft');
    else if (panelId === 'promotion') this.openModal(t('panel.promotion.title'), renderPromotionPanel(this), 'promotion');
    else if (panelId === 'team') this.openModal(t('panel.team.title'), renderTeamPanel(this), 'team');
    else if (panelId === 'diagnostics') this.openModal(t('diag.title'), renderDiagnosticsPanel(this), 'diagnostics');
    else if (panelId === 'finance') this.openModal(t('fin.title'), renderFinancePanel(this), 'finance');
    else if (panelId === 'settings') this.openModal(t('settings.title'), renderSettingsView(this), 'settings');
    else if (panelId === 'leaderboards') {
      this.openModal(t('menu.leaderboards'), renderLeaderboardsPanel(this), 'leaderboards');
      this.loadLeaderboard();
    } else if (panelId === 'menu') {
      this.openSecondaryMenuModal();
    }
  }

  refreshOpenPanel() {
    if (!this.openPanelId || !this.state) return;
    if (this.openPanelId === 'upgrades') this.openModal(t('panel.upgrades.title'), renderUpgradesPanel(this), 'upgrades');
    else if (this.openPanelId === 'minecraft') this.openModal(t('panel.minecraft.title'), renderMinecraftPanel(this), 'minecraft');
    else if (this.openPanelId === 'promotion') this.openModal(t('panel.promotion.title'), renderPromotionPanel(this), 'promotion');
    else if (this.openPanelId === 'team') this.openModal(t('panel.team.title'), renderTeamPanel(this), 'team');
    else if (this.openPanelId === 'diagnostics') this.openModal(t('diag.title'), renderDiagnosticsPanel(this), 'diagnostics');
    else if (this.openPanelId === 'finance') this.openModal(t('fin.title'), renderFinancePanel(this), 'finance');
    else if (this.openPanelId === 'settings') this.openModal(t('settings.title'), renderSettingsView(this), 'settings');
    else if (this.openPanelId === 'leaderboards') this.openModal(t('menu.leaderboards'), renderLeaderboardsPanel(this), 'leaderboards');
    else if (this.openPanelId === 'menu') this.openSecondaryMenuModal();
  }

  openSecondaryMenuModal() {
    const lastRep = this.state?.reports?.[this.state.reports.length - 1];
    const body = el('div', { class: 'menu-actions' },
      lastRep && el('button', { type: 'button', class: 'btn', onClick: () => this.openReportModal(lastRep), text: t('secMenu.lastReport', { week: lastRep.week }) }),
      el('button', { type: 'button', class: 'btn', onClick: () => this.openGameplayPanel('finance'), text: t('secMenu.finance') }),
      el('button', { type: 'button', class: 'btn', onClick: () => this.openGameplayPanel('diagnostics'), text: t('secMenu.diagnostics') }),
      el('button', { type: 'button', class: 'btn', onClick: () => this.openGameplayPanel('leaderboards'), text: t('menu.leaderboards') }),
      el('button', { type: 'button', class: 'btn', onClick: () => this.openGameplayPanel('settings'), text: t('settings.title') }),
      el('button', { type: 'button', class: 'btn', onClick: () => { this.dispatch({ type: 'update_tutorial', enabled: true, step: 0 }); this.closeModal(); }, text: t('secMenu.replayTutorial') }),
      !this.onlineRoom && el('button', { type: 'button', class: 'btn', onClick: () => this.exportCurrentSave(), text: t('settings.exportJson') }),
      this.onlineRoom && el('button', { type: 'button', class: 'btn danger', onClick: () => this.leaveOnlineRoomConfirm(), text: t('secMenu.leaveOnline') }),
      el('button', { type: 'button', class: 'btn pink', onClick: () => { this.closeModal(); this.returnToMenu('new'); }, text: t('secMenu.backToMenu') })
    );
    this.openModal(t('secMenu.title', { name: this.state.company.name }), body, 'menu');
  }

  openReportModal(report, { triggerFloatOnClose = false } = {}) {
    this.pendingFloatReport = triggerFloatOnClose ? report : null;
    this.openModal(t('report.titleWithWeek', { week: report.week }), buildWeeklyReportBody(report), null);
  }

  openChallengeFinaleModal(summary, { readOnly = false } = {}) {
    this.openModal(t('challenge.completeTitle'), buildChallengeFinaleBody(this, summary, { readOnly }), null);
  }

  async continueChallengeAsNewSandbox() {
    if (!this.state || !this.state.challengeCompleted) return;
    await this.archiveCompletedChallenge(this.state);
    const res = applyAction(this.state, { type: 'continue_as_sandbox' }, this.getCurrentActorId());
    if (!res.ok) { this.toast(localizeError(res), 'error'); return; }
    res.state.runId = `sandbox_${Date.now()}`;
    if (res.state.tutorial) res.state.tutorial.enabled = false;
    this.state = res.state;
    await saveToSlot('autosave', `${this.state.company.name} (Sandbox)`, this.state);
    await this.refreshSaves();
    this.render();
  }

  returnToMenu(sub = 'new') {
    this._stopOnlinePolling();
    if (this.sceneRenderer) this.sceneRenderer.stop();
    this.screen = 'menu';
    this.menuSubView = sub;
    if (this.settings.firstGameCompleted) {
      this.newGameDraft.tutorialEnabled = false;
    }
    this.refreshSavesAndRender();
  }

  // -------------------------------------------------------------------------
  // STARTUP, ONLINE ROOMS, SAVES, MODS
  // -------------------------------------------------------------------------
  async startNewGame(draft) {
    this.audio.playSfx('click');

    if (draft.mode === 'online_coop' || draft.mode === 'ranked_solo') {
      if (!this.api.online) { this.toast(t('err.backendUnreachable'), 'error'); return; }
      if (!this.api.session || (draft.pseudonym && draft.pseudonym !== this.api.session.account.pseudonym)) {
        const s = await this.api.createSession(draft.pseudonym || 'Player');
        if (!s.ok) { this.toast(localizeError(s), 'error'); return; }
      }
      const res = await this.api.createRoom({
        mode: draft.mode,
        gameMode: draft.gameMode,
        challengeDuration: draft.challengeDuration,
        difficulty: draft.difficulty,
        companyName: draft.companyName,
        firstServerName: draft.firstServerName,
        firstServerVersion: draft.firstServerVersion,
        firstServerLoader: draft.firstServerLoader,
        firstServerStyle: draft.firstServerStyle
      });
      if (!res.ok) { this.toast(localizeError(res), 'error'); return; }
      this._enterOnlineRoom(res.data);
      this.toast(t('toast.roomCreated', { roomId: res.data.roomId }));
      return;
    }

    const state = createNewGameState({
      runId: `local_${Date.now()}`,
      seed: draft.seed && String(draft.seed).trim() ? draft.seed : String(Date.now()),
      mode: draft.mode,
      gameMode: draft.gameMode,
      challengeDuration: draft.challengeDuration,
      difficulty: draft.difficulty,
      rankedStatus: 'unranked',
      companyName: draft.companyName,
      firstServerName: draft.firstServerName,
      firstServerVersion: draft.firstServerVersion,
      firstServerLoader: draft.firstServerLoader,
      firstServerStyle: draft.firstServerStyle,
      tutorialEnabled: draft.tutorialEnabled
    });

    this._stopOnlinePolling();
    this.onlineRoom = null;
    this.state = state;
    this.selectedHostId = state.hosts[0]?.id || null;
    this.selectedServerId = state.logicalServers[0]?.id || null;
    this.selectedModIds.clear();
    this.screen = 'game';
    await saveToSlot('autosave', `${state.company.name} (Autosave)`, state);
    await this.refreshSaves();
    this.render();
  }

  async joinOnlineRoom(joinDraft) {
    if (!this.api.online) { this.toast(t('err.backendUnreachable'), 'error'); return; }
    if (!this.api.session || (joinDraft.pseudonym && joinDraft.pseudonym !== this.api.session.account.pseudonym)) {
      const s = await this.api.createSession(joinDraft.pseudonym || 'Partner');
      if (!s.ok) { this.toast(localizeError(s), 'error'); return; }
    }
    const res = await this.api.joinRoom(joinDraft.roomId, joinDraft.inviteCode);
    if (!res.ok) { this.toast(localizeError(res), 'error'); return; }
    this._enterOnlineRoom(res.data);
    this.toast(t('toast.roomJoined', { roomId: res.data.roomId }));
  }

  _enterOnlineRoom(data) {
    this.onlineRoom = {
      roomId: data.roomId,
      mode: data.mode,
      status: data.status,
      yourActorId: data.yourActorId,
      inviteCode: data.inviteCode || null,
      members: data.members
    };
    this.state = data.state;
    this.selectedHostId = this.state.hosts[0]?.id || null;
    this.selectedServerId = this.state.logicalServers[0]?.id || null;
    this.screen = 'game';
    this._startOnlinePolling();
    this.render();
  }

  _startOnlinePolling() {
    this._stopOnlinePolling();
    this.pollTimer = setInterval(() => {
      if (!document.hidden && this.onlineRoom && this.screen === 'game') this.syncOnlineRoom(true);
    }, 3500);
  }

  _stopOnlinePolling() {
    if (this.pollTimer) { clearInterval(this.pollTimer); this.pollTimer = null; }
  }

  async syncOnlineRoom(silent = false) {
    if (!this.onlineRoom) return;
    const prevWeek = this.state?.week;
    const res = await this.api.getRoomState(this.onlineRoom.roomId);
    if (!res.ok) { if (!silent) this.toast(localizeError(res), 'error'); return; }
    const changed = res.data.revision !== this.state?.revision || res.data.status !== this.onlineRoom.status;
    this.onlineRoom.status = res.data.status;
    this.onlineRoom.members = res.data.members;
    this.state = res.data.state;
    if (changed) {
      this.render();
      if (this.openPanelId) this.refreshOpenPanel();
      if (this.state.challengeCompleted && this.state.challengeFinalSummary) {
        await this.archiveCompletedChallenge(this.state);
        this.openChallengeFinaleModal(this.state.challengeFinalSummary, { readOnly: true });
      } else if (prevWeek && this.state.week > prevWeek) {
        const latest = this.state.reports[this.state.reports.length - 1];
        if (latest) this.openReportModal(latest, { triggerFloatOnClose: true });
      }
    }
  }

  leaveOnlineRoomConfirm() {
    this.confirmModal(t('confirm.leaveRoomTitle'), t('confirm.leaveRoomMsg'), async () => {
      const res = await this.api.leaveRoom(this.onlineRoom.roomId);
      this._stopOnlinePolling();
      this.onlineRoom = null;
      if (res.ok && res.data?.unrankedSoloClone) {
        await saveToSlot(`clone_${Date.now()}`, `${res.data.unrankedSoloClone.company.name} (Clone)`, res.data.unrankedSoloClone);
        await this.refreshSaves();
      }
      this.returnToMenu('new');
    });
  }

  async continueMostRecentUnfinished() {
    await this.refreshSaves();
    if (!this.continueSlot) return;
    await this.loadSlot(this.continueSlot.slotId);
  }

  async continueAutosave() {
    await this.continueMostRecentUnfinished();
  }

  async reviewCompletedSave(slotId) {
    const res = await loadFromSlot(slotId);
    if (!res.ok) { this.toast(res.error, 'error'); return; }
    if (res.state.challengeCompleted) {
      this.markFirstGameCompleted();
      if (res.state.challengeFinalSummary) {
        this.openChallengeFinaleModal(res.state.challengeFinalSummary, { readOnly: true });
      }
      return;
    }
    await this.loadSlot(slotId);
  }

  async loadSlot(slotId) {
    const res = await loadFromSlot(slotId);
    if (!res.ok) { this.toast(res.error, 'error'); return; }
    // Completed challenges are strictly read-only archives: never resume gameplay or alter final scores!
    if (res.state.challengeCompleted) {
      this.markFirstGameCompleted();
      if (res.state.challengeFinalSummary) {
        this.openChallengeFinaleModal(res.state.challengeFinalSummary, { readOnly: true });
      }
      return;
    }
    this._stopOnlinePolling();
    this.onlineRoom = null;
    this.state = res.state;
    this.selectedHostId = this.state.hosts[0]?.id || null;
    this.selectedServerId = this.state.logicalServers[0]?.id || null;
    this.screen = 'game';
    this.render();
  }

  async saveManualSlot(label) {
    if (!this.state) return;
    const res = await saveToSlot(`slot_${Date.now()}`, label, this.state);
    this.toast(res.ok ? t('toast.savedSlot', { label }) : res.error, res.ok ? 'ok' : 'error');
    await this.refreshSaves();
    if (this.openPanelId) this.refreshOpenPanel();
  }

  deleteSlotConfirm(slotId, label) {
    this.confirmModal(t('confirm.deleteSlotTitle', { label }), t('confirm.deleteSlotMsg'), async () => {
      await deleteSaveSlot(slotId);
      await this.refreshSaves();
      this.render();
      if (this.openPanelId) this.refreshOpenPanel();
    });
  }

  exportCurrentSave() {
    if (!this.state) return;
    downloadSaveJson(this.state);
    this.toast(t('toast.exported'));
  }

  async importJsonFile(file) {
    const res = importSaveJson(await file.text());
    if (!res.ok) { this.toast(res.errors.join(' '), 'error'); return; }
    this._stopOnlinePolling();
    this.onlineRoom = null;
    if (res.state.challengeCompleted) {
      await this.archiveCompletedChallenge(res.state);
      this.toast(res.migratedFrom ? t('toast.importedMigrated', { from: res.migratedFrom }) : t('toast.imported'));
      this.render();
      if (res.state.challengeFinalSummary) {
        this.openChallengeFinaleModal(res.state.challengeFinalSummary, { readOnly: true });
      }
      return;
    }
    this.state = res.state;
    this.selectedHostId = this.state.hosts[0]?.id || null;
    this.selectedServerId = this.state.logicalServers[0]?.id || null;
    this.screen = 'game';
    await saveToSlot('autosave', `${this.state.company.name} (Imported)`, this.state);
    await this.refreshSaves();
    this.toast(res.migratedFrom ? t('toast.importedMigrated', { from: res.migratedFrom }) : t('toast.imported'));
    this.render();
  }

  async loadLeaderboard() {
    const lb = this.leaderboardState;
    const divKey = `${lb.team}_${lb.diff}_${lb.dur}`;
    lb.loading = true;
    if (this.screen === 'menu') this.render();
    else if (this.openPanelId === 'leaderboards') this.refreshOpenPanel();

    const res = await this.api.getLeaderboard(divKey, DEFAULT_SEASON_ID, 1);
    lb.entries = res.ok ? res.data.entries : [];
    lb.loading = false;
    if (this.screen === 'menu') this.render();
    else if (this.openPanelId === 'leaderboards') this.refreshOpenPanel();
  }

  async loadCatalogIndexAndRefreshPanel() {
    try {
      await this.catalog.ensureIndex();
      this.refreshOpenPanel();
    } catch (err) {
      this.toast(err.message, 'error');
    }
  }

  async installSingleMod(serverId, modId) {
    await this.catalog.ensureEntries([modId]);
    await this.dispatch({ type: 'install_mods_batch', serverId, modIds: [modId] });
  }

  async installSelectedModsBatch(serverId) {
    const ids = [...this.selectedModIds];
    if (ids.length === 0) return;
    await this.catalog.ensureEntries(ids);
    const ok = await this.dispatch({ type: 'install_mods_batch', serverId, modIds: ids });
    if (ok) {
      this.selectedModIds.clear();
      this.refreshOpenPanel();
    }
  }

  // -------------------------------------------------------------------------
  // DISPATCH & NEXT WEEK (ALL COMMITTED ACTIONS ARE PERMANENT)
  // -------------------------------------------------------------------------
  async dispatch(action) {
    if (!this.state) return false;
    this.audio.playSfx('click');

    if (this.onlineRoom) {
      const res = await this.api.submitAction(this.onlineRoom.roomId, this.state.revision, action);
      if (res.status === 409 && res.data?.latest) {
        this.state = res.data.latest.state;
        this.toast(t('toast.partnerUpdated'), 'warn');
        this.render();
        if (this.openPanelId) this.refreshOpenPanel();
        return false;
      }
      if (!res.ok) { this.toast(localizeError(res), 'error'); return false; }
      this.state = res.data.state;
      if (res.data.proposalCreated) this.toast(t('toast.proposalSent'));
      this.render();
      if (this.openPanelId) this.refreshOpenPanel();
      return true;
    }

    const res = applyAction(this.state, action, this.getCurrentActorId(), { catalogById: this.catalog.entriesById });
    if (!res.ok) { this.toast(localizeError(res), 'error'); return false; }
    this.state = res.state;
    if (res.proposalCreated) this.toast(t('toast.proposalQueued'));
    if (action.type !== 'update_tutorial') {
      await saveToSlot('autosave', `${this.state.company.name} (Autosave)`, this.state);
    }
    this.render();
    if (this.openPanelId) this.refreshOpenPanel();
    return true;
  }

  async decideProposal(proposalId, decision) {
    if (this.onlineRoom) {
      const res = await this.api.decideProposal(this.onlineRoom.roomId, proposalId, this.state.revision, decision);
      if (!res.ok) { this.toast(localizeError(res), 'error'); if (res.data?.latest) this.state = res.data.latest.state; }
      else {
        this.state = res.data.state;
        const msgKey = decision === 'approve' ? 'toast.proposalApproved' : decision === 'reject' ? 'toast.proposalRejected' : 'toast.proposalCancelled';
        this.toast(t(msgKey));
      }
      this.render();
      if (this.openPanelId) this.refreshOpenPanel();
      return;
    }
    await this.dispatch({ type: 'decide_proposal', proposalId, decision });
  }

  async handleNextWeekOrReady() {
    if (!this.state) return;
    if (this.state.challengeCompleted && this.state.challengeFinalSummary) {
      this.openChallengeFinaleModal(this.state.challengeFinalSummary);
      return;
    }

    const actorId = this.getCurrentActorId();
    const me = this.state.admins.find((a) => a.id === actorId);
    const isUnreadyToggle = (this.onlineRoom?.mode === 'online_coop' || this.state.mode === 'local_coop') && Boolean(me?.ready);

    // v0.3.1 Rule: Block Next Week if active random event is unresolved OR player has spendable AP remaining
    if (!isUnreadyToggle) {
      const check = canAdvanceWeek(this.state, actorId);
      if (!check.ok) {
        this.toast(localizeError(check), 'warn');
        if (check.reason === 'event' || check.reason === 'both') {
          document.querySelector('.event-decision-card')?.scrollIntoView({ behavior: 'smooth', block: 'center' });
        }
        return;
      }
    }

    this.audio.playSfx('click');

    if (this.onlineRoom) {
      const nextReady = this.onlineRoom.mode === 'ranked_solo' ? true : !me?.ready;
      const res = await this.api.setReady(this.onlineRoom.roomId, this.state.revision, nextReady);
      if (res.status === 409 && res.data?.latest) {
        this.state = res.data.latest.state;
        this.toast(t('toast.partnerUpdated'), 'warn');
        this.render();
        return;
      }
      if (!res.ok) { this.toast(localizeError(res), 'error'); return; }
      this.state = res.data.state;
      this.render();
      if (res.data.weekCommitted) {
        if (this.state.challengeCompleted && this.state.challengeFinalSummary) {
          await this.archiveCompletedChallenge(this.state);
          this.openChallengeFinaleModal(this.state.challengeFinalSummary, { readOnly: true });
          if (res.data.leaderboardRecorded) this.toast(t('toast.lbRecorded'));
        } else if (res.data.report) {
          this.openReportModal(res.data.report, { triggerFloatOnClose: true });
        }
      }
      return;
    }

    if (this.state.mode === 'local_coop') {
      this.state = applyAction(this.state, { type: 'set_ready', ready: !me.ready }, me.id).state;
      if (!this.state.admins.every((a) => a.ready)) {
        this.toast(t('toast.readySwitch', { name: me.name }));
        this.render();
        return;
      }
    }

    const { state: nextState, report } = advanceWeek(this.state);
    this.state = nextState;
    if (this.state.challengeCompleted && this.state.challengeFinalSummary) {
      await this.archiveCompletedChallenge(this.state);
      this.render();
      this.openChallengeFinaleModal(this.state.challengeFinalSummary, { readOnly: false });
      return;
    }

    await saveToSlot('autosave', `${this.state.company.name} (Autosave)`, this.state);
    await this.refreshSaves();
    this.render();

    if (report) {
      this.openReportModal(report, { triggerFloatOnClose: true });
    }
  }

  renderSettingsEmbedded() {
    return renderSettingsView(this, { embeddedInMenu: true });
  }

  // -------------------------------------------------------------------------
  // RENDER REDESIGNED SINGLE MAIN STRATEGY DASHBOARD
  // -------------------------------------------------------------------------
  render() {
    clear(this.appRoot);
    this.appRoot.dataset.screen = this.screen;

    if (this.screen === 'menu' || !this.state) {
      if (this.sceneRenderer) this.sceneRenderer.stop();
      this.appRoot.appendChild(renderMenuView(this));
      return;
    }

    const state = this.state;
    const lang = getLang();
    const actorId = this.getCurrentActorId();
    const myAdmin = state.admins.find((a) => a.id === actorId) || state.admins[0];
    const isCoop = state.admins.length === 2;
    const activeMembers = getCompanyActiveMembers(state);
    const availCash = getAvailableCashCents(state);
    const isReadyMode = this.onlineRoom?.mode === 'online_coop' || state.mode === 'local_coop';

    // Real semantic statuses, exact financial breakdown, and authentic diagnostics!
    const hudStatus = evaluateHudStatuses(state, actorId);
    const fin = hudStatus.finance;
    const diag = hudStatus.diagnostics;

    // Ensure valid selectedHostId
    if (!state.hosts.some((h) => h.id === this.selectedHostId)) {
      this.selectedHostId = state.hosts[0]?.id || null;
    }

    const shell = el('div', { class: 'game-shell' });

    // 1. Compact HUD Bar with Dynamic Status Colors & Clickable Financial Tiles
    const weekLabel = state.gameMode === 'challenge'
      ? `${Math.min(state.week, state.challengeDuration)}/${state.challengeDuration}`
      : String(state.week);

    const hud = el('header', { class: 'hud-bar' },
      el('div', { class: 'hud-row-top' },
        el('div', { class: 'btn-row' },
          el('strong', { style: 'font-size:1.05rem', text: state.company.name }),
          el('span', { class: `badge ${state.gameMode === 'challenge' ? 'pink' : 'good'}`, text: state.gameMode === 'challenge' ? t('hud.challengeBadge', { dur: state.challengeDuration }) : t('hud.sandboxBadge') }),
          el('span', { class: 'badge neutral', text: t(`menu.diff.${state.difficulty}`) }),
          state.rankedStatus === 'ranked' && el('span', { class: 'badge pink', text: t('common.ranked') }),
          state.liabilities.arrearsCents > 0 && el('button', {
            type: 'button',
            class: 'badge danger',
            style: 'cursor:pointer',
            onClick: () => this.openGameplayPanel('finance'),
            text: `⚠ ${t('hud.arrearsBadge', { amount: fmtMoney(state.liabilities.arrearsCents) })}`
          })
        ),
        el('div', { class: 'btn-row' },
          state.mode === 'local_coop' && el('button', {
            type: 'button', class: 'btn sm pink',
            onClick: () => {
              const other = state.admins.find((a) => a.id !== myAdmin.id);
              if (other) this.dispatch({ type: 'set_active_actor', targetActorId: other.id });
            },
            text: `${myAdmin.name} ⇄`
          }),
          el('button', { type: 'button', class: 'btn sm', onClick: () => this.setLanguage(lang === 'en' ? 'uk' : 'en'), text: lang === 'en' ? 'UA' : 'EN' }),
          el('button', { type: 'button', class: 'btn sm', onClick: () => this.openGameplayPanel('menu'), text: `☰ ${t('act.menu')}` })
        )
      ),
      el('div', { class: 'hud-stats' },
        hudTile(t('hud.week'), weekLabel, hudStatus.week),
        hudTile(t('hud.money'), fmtMoney(availCash), hudStatus.money, () => this.openGameplayPanel('finance'), true),
        hudTile(t('hud.members'), fmtNum(activeMembers, 0), hudStatus.members, diag.hasIssues ? () => this.openGameplayPanel('diagnostics') : null, diag.hasIssues),
        hudTile(t('hud.balanceChange'), fmtSignedMoney(fin.actualBalanceChangeCents), hudStatus.balanceChange, () => this.openGameplayPanel('finance'), true, 'hud-balance-change'),
        hudTile(t('hud.popularity'), `${state.company.popularity}/100`, hudStatus.popularity),
        hudTile(t('hud.stability'), `${state.company.stability}%`, hudStatus.stability, diag.hasIssues ? () => this.openGameplayPanel('diagnostics') : null, diag.hasIssues),
        hudTile(t('hud.burnout'), `${myAdmin.burnout}/100`, hudStatus.burnout, () => this.openGameplayPanel('team')),
        hudTile(t('hud.ap'), `${myAdmin.actionPoints}/${myAdmin.maxActionPoints}`, hudStatus.ap),
        hudTile(t('hud.score'), fmtNum(state.scoreHistory.lifetimeScore, 0), hudStatus.score)
      )
    );
    shell.appendChild(hud);

    // Online Room invite / partner banner
    if (this.onlineRoom) {
      const rm = this.onlineRoom;
      shell.appendChild(el('div', { class: 'banner good small', style: 'margin-bottom:0' },
        el('div', { class: 'btn-row', style: 'justify-content:space-between' },
          el('div', {},
            el('strong', { text: `${t('hud.onlineRoom', { roomId: rm.roomId, rev: state.revision, status: rm.status })} ` }),
            isCoop && el('span', { class: 'mono', text: state.admins.map((a) => `${a.name}:${a.ready ? '✓' : '…'}`).join(' | ') }),
            rm.inviteCode && el('div', { class: 'mono', text: t('hud.inviteCodeLabel', { code: rm.inviteCode }) })
          ),
          el('button', { type: 'button', class: 'btn sm', onClick: () => this.syncOnlineRoom(), text: t('hud.sync') })
        )
      ));
    }

    // 2. Interactive Diagnostics Strip (ONLY shown when actual problems exist; auto-clears when resolved!)
    if (diag.hasIssues && diag.topIssue) {
      const top = diag.topIssue;
      shell.appendChild(el('button', {
        type: 'button',
        id: 'diagnostics-alert-btn',
        class: `diag-strip ${diag.hasCritical ? 'critical' : ''}`,
        onClick: () => this.openGameplayPanel('diagnostics')
      },
        el('div', { class: 'btn-row', style: 'gap:8px' },
          el('span', { class: `badge ${diag.hasCritical ? 'danger' : 'warn'}`, text: diag.hasCritical ? `⚠ ${t('diag.sev.critical')}` : `! ${t('diag.sev.warn')}` }),
          el('strong', { class: 'small', text: t(top.titleKey, top.vars) }),
          el('span', { class: 'xs mono muted', text: top.metricText })
        ),
        el('span', { class: 'btn xs', text: t('stage.diagBtn', { count: diag.issues.length }) })
      ));
    }

    // 3. Optional Short Interactive Tutorial Pill
    if (state.tutorial?.enabled) {
      const stepIdx = Math.min(TUTORIAL_STEPS.length - 1, state.tutorial.step || 0);
      const stepCopy = TUTORIAL_STEPS[stepIdx][lang] || TUTORIAL_STEPS[stepIdx].en;
      shell.appendChild(el('div', { class: 'banner good small btn-row', style: 'margin-bottom:0;justify-content:space-between' },
        el('span', { text: stepCopy }),
        el('div', { class: 'btn-row' },
          stepIdx < TUTORIAL_STEPS.length - 1 && el('button', {
            type: 'button', class: 'btn sm primary',
            onClick: () => this.dispatch({ type: 'update_tutorial', step: stepIdx + 1 }),
            text: t('act.nextTip')
          }),
          el('button', {
            type: 'button', class: 'btn sm',
            onClick: () => this.dispatch({ type: 'update_tutorial', enabled: false }),
            text: t('act.hideTip')
          })
        )
      ));
    }

    // 4. Denser Two-Column Main Workspace: Integrated Stage Header + Rich Scene + Live Worlds/Team Strip + Selected Host Card
    if (!this.sceneCanvas) {
      this.sceneCanvas = el('canvas', {
        class: 'infra-canvas compact-stage',
        width: '960',
        height: '290',
        role: 'img',
        'aria-label': t('stage.canvasAria')
      });
      this.sceneRenderer = new InfrastructureScene(this.sceneCanvas, () => getLang(), (hostId) => {
        this.selectedHostId = hostId;
        this.render();
      });
    }
    this.sceneCanvas.className = `infra-canvas ${state.hosts.length >= 4 ? 'expanded-stage' : 'compact-stage'}`;
    this.sceneCanvas.setAttribute('aria-label', t('stage.canvasAria'));
    this.sceneRenderer.setState(state, {
      reducedMotion: this.settings.reducedMotion,
      selectedHostId: this.selectedHostId,
      diagnostics: diag
    });
    this.sceneRenderer.start();

    const selectedHostReport = diag.hosts.find((h) => h.hostId === this.selectedHostId) || diag.hosts[0];
    const selectedHostEntity = state.hosts.find((h) => h.id === selectedHostReport?.hostId) || state.hosts[0];
    const nextFc = forecast(state);
    const stageInfo = getInfrastructureStage(state);
    const stageName = lang === 'uk' ? stageInfo.uk : stageInfo.en;
    const activeWorlds = state.logicalServers.filter((s) => s.status !== 'archived');

    const stageCard = el('section', { class: 'stage-card', id: 'main-content', tabindex: '-1' },
      el('div', { class: 'stage-header-bar' },
        el('div', { class: 'stage-title-group' },
          el('div', { class: `stage-name-pill ${stageInfo.level >= 6 ? 'quantum' : ''}`, id: 'stage-indicator' },
            el('span', { class: 'stage-step', text: t('stage.stepShort', { cur: stageInfo.level + 1 }) }),
            el('span', { text: stageName })
          ),
          el('div', { class: 'stage-pips', 'aria-hidden': 'true' },
            ...[0, 1, 2, 3, 4, 5, 6].map((idx) =>
              el('span', { class: `stage-pip ${idx < stageInfo.level ? 'done' : idx === stageInfo.level ? 'current' : ''}` })
            )
          ),
          state.hosts.length > 10 && el('span', { class: 'badge pink', text: t('stage.moreNodes', { count: state.hosts.length - 10 }) })
        ),
        el('div', { class: 'btn-row' },
          !diag.hasIssues && el('span', { class: 'badge good', text: `✓ ${t('stage.allHealthy')}` }),
          el('button', {
            type: 'button',
            class: `btn xs ${diag.hasCritical ? 'danger' : diag.hasIssues ? 'warn' : ''}`,
            onClick: () => this.openGameplayPanel('diagnostics'),
            text: t('stage.diagBtn', { count: diag.issues.length })
          })
        )
      ),
      this.sceneCanvas,
      el('div', { class: 'stage-footer-strip' },
        el('div', { class: 'world-pill-row' },
          ...activeWorlds.slice(0, 3).map((srv) => {
            const m = srv.lastMetrics || {};
            const st = getStabilityStatus(m.stabilityScore ?? 95);
            return el('button', {
              type: 'button',
              class: 'world-mini-pill',
              onClick: () => { this.selectedServerId = srv.id; this.mcPanelSub = 'worlds'; this.openGameplayPanel('minecraft'); }
            },
              el('span', { class: `tone-${st.tone}`, text: '●' }),
              el('span', { text: srv.name }),
              el('span', { class: 'mono muted', text: `${m.tpsAvg ?? 20} TPS` }),
              el('span', { class: 'mono', text: `${fmtNum(getTotalServerMembers(srv), 0)}` })
            );
          })
        ),
        el('div', { class: 'team-pill-row' },
          state.staff.length === 0
            ? el('span', { class: 'xs muted', text: t('stage.noTeamYet') })
            : state.staff.map((emp) => {
                const rd = STAFF_ROLES[emp.role];
                const roleLabel = lang === 'uk' ? (rd?.ukName || emp.role) : (rd?.enName || emp.role);
                return el('button', {
                  type: 'button',
                  class: 'badge good',
                  style: 'cursor:pointer',
                  onClick: () => this.openGameplayPanel('team'),
                  text: `${roleLabel} · ${t('panel.team.hiredBadge', { lv: emp.level })}`
                });
              })
        )
      )
    );

    const hostInspector = this.renderSelectedHostInspector(selectedHostEntity, selectedHostReport, hudStatus, nextFc);

    shell.appendChild(el('div', { class: 'stage-grid' }, stageCard, hostInspector));

    // 5. Active Weekly Random Decision Event Card
    if (state.activeRandomEvent) {
      shell.appendChild(this.renderRandomEventCard(state.activeRandomEvent));
    }

    // 6. Four Primary Gameplay Action Buttons + One Prominent Next Week Button
    const hostCount = state.hosts.length;
    const maxedCount = state.hosts.filter(isHostMaxed).length;
    const srvCount = activeWorlds.length;
    const totalMods = state.logicalServers.reduce((a, s) => a + (s.mods?.length || 0), 0);
    const advanceCheck = canAdvanceWeek(state, actorId);
    const isNextBlocked = !state.challengeCompleted && !(isReadyMode && myAdmin.ready) && !advanceCheck.ok;
    const nextSub = isNextBlocked
      ? (advanceCheck.reason === 'both'
          ? t('act.nextWeekBlockedBoth', { ap: advanceCheck.ap })
          : advanceCheck.reason === 'event'
            ? t('act.nextWeekBlockedEvent')
            : t('act.nextWeekBlockedAp', { ap: advanceCheck.ap }))
      : state.challengeCompleted
        ? t('act.challengeDoneSub')
        : advanceCheck.apSkipped
          ? (advanceCheck.skipReason === 'no_money'
              ? t('act.nextWeekSkipNoCash', { ap: advanceCheck.skippedAp })
              : t('act.nextWeekSkipCantAfford', { ap: advanceCheck.skippedAp }))
          : t('act.nextWeekSub');

    const dock = el('nav', { class: 'action-dock', 'aria-label': t('act.menu') },
      dockButton(t('act.upgrades'), t('act.dockSub.upgrades', { hosts: plural(hostCount, 'pl.host'), maxed: maxedCount }), () => this.openGameplayPanel('upgrades'), 'dock-upgrades'),
      dockButton(t('act.minecraft'), t('act.dockSub.minecraft', { worlds: plural(srvCount, 'pl.world'), mods: plural(totalMods, 'pl.mod') }), () => this.openGameplayPanel('minecraft'), 'dock-minecraft'),
      dockButton(t('act.promotion'), t('act.dockSub.promotion', { count: state.activeCampaigns.length }), () => this.openGameplayPanel('promotion'), 'dock-promotion'),
      dockButton(t('act.team'), `${t('act.dockSub.team', { hired: state.staff.length })}${state.pendingProposals.length > 0 ? ` · ${state.pendingProposals.length}!` : ''}`, () => this.openGameplayPanel('team'), 'dock-team'),
      el('button', {
        type: 'button',
        id: 'next-week-btn',
        class: `dock-btn next-week${isNextBlocked ? ' blocked' : ''}`,
        'aria-disabled': isNextBlocked ? 'true' : 'false',
        title: isNextBlocked ? localizeError(advanceCheck) : (advanceCheck.apSkipped ? nextSub : ''),
        onClick: () => this.handleNextWeekOrReady()
      },
        el('span', { text: state.challengeCompleted ? t('act.viewResults') : isReadyMode ? (myAdmin.ready ? t('act.unready') : t('act.ready')) : `${isNextBlocked ? '🔒 ' : ''}${t('act.nextWeek')} →` }),
        el('span', { class: 'sub', text: nextSub })
      )
    );
    shell.appendChild(dock);

    this.appRoot.appendChild(shell);
  }

  renderSelectedHostInspector(host, hr, hudStatus, nextFc) {
    const condTone = !hr || hr.status !== 'running' ? 'danger' : hr.conditionPct < 50 ? 'danger' : hr.conditionPct < 75 ? 'warn' : 'good';
    const fcTone = nextFc.projectedOperatingProfitCents > 0 ? 'good' : nextFc.projectedOperatingProfitCents === 0 ? 'warn' : 'danger';
    const popScaleCents = hudStatus.recurring.serviceScalingCents || 0;

    const card = el('aside', { class: 'host-inspector-card', 'aria-label': t('stage.hostCardTitle') },
      el('div', {},
        el('div', { class: 'card-header', style: 'margin-bottom:6px' },
          el('div', {},
            el('div', { class: 'xs muted', text: t('stage.hostCardTitle') }),
            el('strong', { text: `${host?.name || ''}${host && isHostMaxed(host) ? ` ${t('panel.upgrades.maxedTag')}` : ''}` })
          ),
          el('span', { class: `badge ${condTone}`, text: `${t('stage.condition')}: ${hr?.conditionPct ?? 100}%` })
        ),
        this.state.hosts.length > 1 && el('div', { class: 'btn-row mb-1', style: 'gap:4px' },
          ...this.state.hosts.slice(0, 6).map((h) =>
            el('button', {
              type: 'button',
              class: `btn xs ${h.id === host?.id ? 'primary' : ''}`,
              onClick: () => { this.selectedHostId = h.id; this.render(); },
              text: h.name
            })
          )
        ),
        hr && el('div', { class: 'util-stack' },
          utilBar(t('stage.cpu'), hr.cpuExactPct ?? hr.cpuPct, `${hr.cpuPct}%`, hr.cpuPct, 'cpu'),
          utilBar(t('stage.ram'), hr.ramExactPct ?? hr.ramPct, `${hr.ramUsedGb}/${hr.ramCapGb}${getLang() === 'uk' ? ' ГБ' : ' GB'}`, hr.ramPct, 'ram'),
          utilBar(t('stage.storage'), hr.storageExactPct ?? hr.storagePct, `${hr.storagePct}%`, hr.storagePct, 'storage'),
          utilBar(t('stage.network'), hr.networkExactPct ?? hr.networkPct, `${hr.networkPct}%`, hr.networkPct, 'network'),
          utilBar(t('stage.power'), Math.min(100, hr.powerExactPct ?? hr.powerPct), `${hr.powerDrawW}/${hr.powerCapW}${getLang() === 'uk' ? ' Вт' : 'W'}`, hr.powerPct, 'power'),
          utilBar(t('stage.cooling'), Math.min(100, hr.coolingExactPct ?? hr.coolingPct), `${hr.coolingPct}%`, hr.coolingPct, 'cooling')
        ),
        el('div', { class: 'xs muted mt-1' },
          el('strong', { text: `${t('stage.hostedWorlds')}: ` }),
          hr?.serverNames?.length > 0 ? hr.serverNames.join(', ') : t('stage.noWorldsOnHost')
        )
      ),
      el('div', {},
        el('div', { class: 'ops-mini-grid mb-1' },
          el('div', { class: 'ops-mini-box' },
            el('div', { class: 'xs muted', text: t('stage.weeklyUpkeep') }),
            el('div', { class: 'small mono', style: 'font-weight:800', text: `${fmtMoney(hudStatus.recurring.totalCents)}${t('common.wkShort')}` }),
            popScaleCents > 0 && el('div', { class: 'xs muted mono', text: `${t('stage.popScaling')}: ${fmtMoney(popScaleCents)}` })
          ),
          el('div', { class: 'ops-mini-box' },
            el('div', { class: 'xs muted', text: t('stage.nextForecast') }),
            el('div', { class: `small mono tone-${fcTone}`, style: 'font-weight:800', text: fmtSignedMoney(nextFc.projectedOperatingProfitCents) })
          )
        ),
        el('div', { class: 'btn-row' },
          el('button', {
            type: 'button',
            class: 'btn sm primary',
            style: 'flex:1',
            onClick: () => { this.selectedHostId = host?.id; this.openGameplayPanel('upgrades'); },
            text: t('stage.upgradeHostBtn')
          }),
          el('button', {
            type: 'button',
            class: 'btn sm',
            style: 'flex:1',
            onClick: () => this.openGameplayPanel('finance'),
            text: t('stage.finDetailsBtn')
          })
        )
      )
    );
    return card;
  }

  renderRandomEventCard(activeEv) {
    const lang = getLang();
    const def = RANDOM_EVENTS_BY_ID.get(activeEv.id);
    if (!def) return el('div', {});
    const diff = DIFFICULTIES[this.state.difficulty] || DIFFICULTIES.normal;
    const availCash = getAvailableCashCents(this.state);
    const themeKey = `event.theme.${def.theme}`;

    const card = el('section', { class: 'event-decision-card', 'aria-label': t('event.decisionTitle') },
      el('div', { class: 'card-header', style: 'margin-bottom:5px' },
        el('div', {},
          el('span', { class: 'badge pink', text: activeEv.resolved ? t('event.resolved') : t('event.decisionTitle') }),
          el('h2', { style: 'margin:4px 0 0;font-size:1.06rem', text: lang === 'uk' ? def.uk.title : def.en.title })
        ),
        el('span', { class: 'badge info', text: t(themeKey) })
      ),
      el('p', { class: 'small', style: 'margin:0', text: lang === 'uk' ? def.uk.desc : def.en.desc })
    );

    if (activeEv.resolved) {
      card.appendChild(el('div', { class: `banner ${activeEv.succeeded ? 'good' : 'warn'} small mt-1`, style: 'margin-bottom:0' },
        el('strong', { text: `${t('event.outcome')} ` }),
        lang === 'uk' ? (activeEv.outcomeUk || activeEv.outcomeEn) : activeEv.outcomeEn
      ));
      return card;
    }

    const choicesWrap = el('div', { class: 'choice-grid' });
    for (const ch of def.choices) {
      const costCents = Math.round((ch.costCents || 0) * diff.costFactor);
      const canAfford = availCash >= costCents;
      const reqRole = ch.requiredRole || ch.needRole || null;
      const roleDef = reqRole ? STAFF_ROLES[reqRole] : null;
      const roleLabel = roleDef ? (lang === 'uk' ? roleDef.ukName : roleDef.enName) : reqRole;
      const hasRole = !reqRole || this.state.staff.some((s) => s.role === reqRole);
      const isRoleLocked = Boolean(reqRole && !hasRole);
      const isRoleReady = Boolean(reqRole && hasRole);

      const metaParts = [
        costCents > 0 ? fmtMoney(costCents) : t('common.free'),
        ch.burnout > 0 && !isRoleReady ? t('event.burnoutTag', { n: ch.burnout }) : null,
        t('event.zeroAp')
      ].filter(Boolean).join(' · ');

      choicesWrap.appendChild(el('button', {
        type: 'button',
        class: `choice-btn${isRoleLocked ? ' role-locked' : isRoleReady ? ' role-ready' : ''}`,
        disabled: !canAfford || isRoleLocked,
        'data-choice-id': ch.id,
        'data-required-role': reqRole || '',
        onClick: () => this.dispatch({ type: 'respond_random_event', choiceId: ch.id })
      },
        el('div', { class: 'btn-row', style: 'justify-content:space-between;width:100%' },
          el('strong', { text: lang === 'uk' ? ch.uk : ch.en }),
          isRoleLocked && el('span', { class: 'badge warn', text: `🔒 ${t('event.requiresRole', { role: roleLabel })}` }),
          isRoleReady && el('span', { class: 'badge good', text: t('event.roleUnlocked', { role: roleLabel }) })
        ),
        el('span', { class: 'xs muted', text: lang === 'uk' ? ch.hintUk : ch.hintEn }),
        el('span', { class: `xs mono ${isRoleLocked || !canAfford ? 'tone-warn' : 'tone-good'}`, text: metaParts })
      ));
    }
    card.appendChild(choicesWrap);
    return card;
  }
}

function hudTile(lbl, val, statusObj, onClick = null, showDetailHint = false, id = null) {
  const tone = statusObj?.tone || 'neutral';
  const subLabel = statusObj?.labelKey ? t(statusObj.labelKey) : '';
  const icon = statusObj?.icon || '';
  const tag = onClick ? 'button' : 'div';
  const attrs = {
    class: `hud-tile ${tone}${onClick ? ' clickable' : ''}`,
    ...(id ? { id } : {}),
    ...(onClick ? { type: 'button', onClick } : {})
  };
  return el(tag, attrs,
    el('div', { class: 'lbl-row' },
      el('span', { class: 'lbl', text: lbl }),
      showDetailHint && el('span', { class: 'xs muted', text: '↗' })
    ),
    el('div', { class: 'val', text: val }),
    subLabel && el('div', { class: 'stat-sub' },
      el('span', { text: icon ? `${icon} ${subLabel}` : subLabel })
    )
  );
}

function utilBar(label, pct, valText, tonePct = pct, metricId = '') {
  const tone = getUtilizationTone(tonePct);
  return el('div', { class: 'util-row', ...(metricId ? { 'data-metric': metricId } : {}) },
    el('span', { class: 'util-lbl', text: label }),
    progressMeter(Math.min(100, pct), tone),
    el('span', { class: `util-val tone-${tone}`, text: valText })
  );
}

function dockButton(label, sub, onClick, id) {
  return el('button', { type: 'button', id, class: 'dock-btn', onClick },
    el('span', { text: label }),
    el('span', { class: 'sub', text: sub })
  );
}

const app = new HikoServerTycoonApp();
window.__hikoApp = app;
app.init();
