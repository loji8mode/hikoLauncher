/**
 * Panel 2: Minecraft Worlds, Simplified Large Mod Catalog (batch install, zero dependencies!)
 * and Permanent Custom Community Events (30-day per-server cooldown) — v0.3.0.
 *
 * - Supports ONLY Vanilla, Fabric, Forge, NeoForge (Paper & Spigot removed).
 * - Improved compact mod catalog layout with clear Installed & Selected indicators.
 * - 100% localized EN / UK (preserving official mod & loader names).
 */

import {
  GAME_VERSIONS,
  SERVER_LOADERS,
  SERVER_STYLES,
  CUSTOM_EVENT_PRESETS,
  EVENT_COOLDOWN_DAYS
} from '../../shared/config.js';
import { getTotalServerMembers, getAvailableCashCents } from '../../shared/state.js';
import { getStabilityStatus } from '../../shared/status.js';
import { evaluateCustomEvent } from '../../shared/heuristic.js';
import { el } from '../dom.js';
import { t, fmtMoney, fmtNum, getLang, localizeModBenefit } from '../i18n.js';

export function renderMinecraftPanel(app) {
  const state = app.state;
  const lang = getLang();
  const sub = app.mcPanelSub || 'worlds';
  const activeSrvs = state.logicalServers.filter((s) => s.status !== 'archived');
  const srv = activeSrvs.find((s) => s.id === app.selectedServerId) || activeSrvs[0];
  if (srv) app.selectedServerId = srv.id;

  const wrap = el('div', {});

  // Compact sub-switcher inside the Minecraft modal
  wrap.appendChild(el('div', { class: 'btn-row mb-2', style: 'justify-content:space-between' },
    el('div', { class: 'btn-row' },
      el('button', { type: 'button', class: `btn sm ${sub === 'worlds' ? 'primary' : ''}`, onClick: () => { app.mcPanelSub = 'worlds'; app.refreshOpenPanel(); }, text: t('panel.minecraft.tabWorlds', { count: activeSrvs.length }) }),
      el('button', { type: 'button', class: `btn sm ${sub === 'mods' ? 'primary' : ''}`, onClick: () => { app.mcPanelSub = 'mods'; app.refreshOpenPanel(); }, text: t('panel.minecraft.tabMods', { count: srv?.mods?.length || 0 }) }),
      el('button', { type: 'button', class: `btn sm ${sub === 'events' ? 'primary' : ''}`, onClick: () => { app.mcPanelSub = 'events'; app.refreshOpenPanel(); }, text: t('panel.minecraft.tabEvents') })
    ),
    activeSrvs.length > 1 && el('select', {
      style: 'width:auto;min-width:170px',
      'aria-label': t('panel.minecraft.selectServer'),
      onChange: (e) => { app.selectedServerId = e.target.value; app.selectedModIds.clear(); app.refreshOpenPanel(); }
    }, ...activeSrvs.map((s) => el('option', { value: s.id, selected: s.id === srv?.id, text: `${s.name} (${SERVER_LOADERS[s.loader]?.label || s.loader})` })))
  ));

  if (sub === 'worlds') wrap.appendChild(renderWorldsSub(app, activeSrvs, lang));
  else if (sub === 'mods') wrap.appendChild(renderModsSub(app, srv, lang));
  else wrap.appendChild(renderCustomEventSub(app, srv, lang));

  return wrap;
}

function renderWorldsSub(app, activeSrvs, lang) {
  const state = app.state;
  const draft = app.newServerDraft;
  if (!SERVER_LOADERS[draft.loader]) draft.loader = 'fabric';
  const box = el('div', {});

  const grid = el('div', { class: 'cards-grid mb-2' });
  for (const s of activeSrvs) {
    const m = s.lastMetrics || {};
    const members = getTotalServerMembers(s);
    const host = state.hosts.find((h) => h.id === s.hostId);
    const styleDef = SERVER_STYLES[s.style] || SERVER_STYLES.smp;
    const stabStat = getStabilityStatus(m.stabilityScore ?? 95);

    grid.appendChild(el('div', { class: `card compact ${s.id === app.selectedServerId ? 'pixel-accent' : ''}` },
      el('div', { class: 'card-header', style: 'margin-bottom:4px' },
        el('div', {},
          el('strong', { text: s.name }),
          el('div', { class: 'xs muted', text: `${s.version} · ${SERVER_LOADERS[s.loader]?.label || s.loader} · ${lang === 'uk' ? styleDef.uk : styleDef.en}` })
        ),
        el('span', { class: `badge ${s.status === 'running' ? stabStat.tone : 'danger'}`, text: s.status === 'running' ? t('common.running') : t('common.stopped') })
      ),
      el('div', { class: 'xs mono mb-1', text: t('panel.minecraft.playersLine', { members: fmtNum(members, 0), peak: m.onlinePeak ?? 0, stab: m.stabilityScore ?? 95, mods: s.mods.length }) }),
      el('div', { class: 'btn-row' },
        el('button', {
          type: 'button',
          class: `btn sm ${s.optimizedThisWeek ? '' : 'primary'}`,
          disabled: Boolean(s.optimizedThisWeek),
          onClick: () => app.dispatch({ type: 'optimize_server', serverId: s.id }),
          text: s.optimizedThisWeek ? t('panel.minecraft.optimizedThisWeek') : t('panel.minecraft.optimizeBtn')
        }),
        s.loader !== 'vanilla' && el('button', {
          type: 'button', class: 'btn sm pink',
          onClick: () => { app.selectedServerId = s.id; app.mcPanelSub = 'mods'; app.refreshOpenPanel(); },
          text: t('panel.minecraft.browseMods')
        }),
        el('button', {
          type: 'button', class: 'btn sm',
          onClick: () => app.dispatch({ type: 'toggle_server', serverId: s.id }),
          text: s.status === 'running' ? t('panel.minecraft.pause') : t('panel.minecraft.start')
        }),
        activeSrvs.length > 1 && el('button', {
          type: 'button', class: 'btn sm danger',
          onClick: () => app.confirmModal(
            t('panel.minecraft.deleteTitle', { name: s.name }),
            t('panel.minecraft.deleteMsg'),
            () => app.dispatch({ type: 'delete_server', serverId: s.id })
          ),
          text: t('common.delete')
        })
      ),
      el('details', { class: 'mt-1' },
        el('summary', { class: 'xs muted', style: 'cursor:pointer', text: t('panel.minecraft.techDetails') }),
        el('div', { class: 'xs mono muted mt-1', text: t('panel.minecraft.techLine', { host: host?.name || '?', tps: m.tpsAvg ?? 20, mspt: m.msptAvg ?? 11, ping: m.pingAvg ?? 40, ram: m.ramPeakGb ?? 0.8, alloc: s.allocatedRamGb, disk: m.diskUsedGb ?? 1 }) })
      )
    ));
  }
  box.appendChild(grid);

  // Create New Minecraft Server (Vanilla / Fabric / Forge / NeoForge ONLY!)
  box.appendChild(el('form', {
    class: 'card compact',
    onSubmit: (e) => {
      e.preventDefault();
      app.dispatch({
        type: 'create_server',
        name: draft.name,
        version: draft.version,
        loader: draft.loader,
        style: draft.style
      });
    }
  },
    el('h3', { class: 'mb-1', text: t('panel.minecraft.createTitle') }),
    el('p', { class: 'xs muted', style: 'margin:0 0 8px', text: t('panel.minecraft.createHint') }),
    el('div', { class: 'form-grid' },
      el('input', { type: 'text', maxlength: '32', required: true, placeholder: t('panel.minecraft.serverNamePh'), value: draft.name, onInput: (e) => { draft.name = e.target.value; } }),
      el('select', { 'aria-label': t('menu.style'), onChange: (e) => { draft.style = e.target.value; } },
        ...Object.values(SERVER_STYLES).map((st) => el('option', { value: st.id, selected: draft.style === st.id, text: lang === 'uk' ? st.uk : st.en }))
      ),
      el('select', { 'aria-label': t('menu.loader'), onChange: (e) => { draft.loader = e.target.value; } },
        ...Object.values(SERVER_LOADERS).map((l) => el('option', { value: l.id, selected: draft.loader === l.id, text: l.label }))
      ),
      el('select', { 'aria-label': t('menu.version'), onChange: (e) => { draft.version = e.target.value; } },
        ...GAME_VERSIONS.map((v) => el('option', { value: v, selected: draft.version === v, text: v }))
      ),
      el('button', { type: 'submit', class: 'btn primary', text: t('panel.minecraft.createBtn') })
    )
  ));
  return box;
}

function renderModsSub(app, srv) {
  const box = el('div', {});
  if (!srv) return box;

  const loaderDef = SERVER_LOADERS[srv.loader] || SERVER_LOADERS.vanilla;
  if (!loaderDef.acceptsMods) {
    box.appendChild(el('div', { class: 'banner good' },
      t('panel.minecraft.vanillaNotice', { name: srv.name })
    ));
    box.appendChild(el('button', {
      type: 'button', class: 'btn primary',
      onClick: () => app.dispatch({ type: 'change_server_loader', serverId: srv.id, version: srv.version, loader: 'fabric' }),
      text: t('panel.minecraft.switchFabric', { name: srv.name })
    }));
    return box;
  }

  if (!app.catalog.index) {
    box.appendChild(el('p', { class: 'muted', text: t('panel.minecraft.loadingCatalog') }));
    app.loadCatalogIndexAndRefreshPanel();
    return box;
  }

  const mf = app.modsFilter;
  const installedIds = new Set((srv.mods || []).map((m) => m.id));
  const res = app.catalog.search({
    query: mf.query,
    version: srv.version,
    loader: srv.loader,
    tab: mf.tab,
    sort: mf.sort,
    installedIds,
    page: mf.page,
    pageSize: 12
  });

  // Attribution & verified count
  box.appendChild(el('div', { class: 'btn-row mb-1', style: 'justify-content:space-between' },
    el('span', { class: 'xs muted', text: t('panel.minecraft.catalogHeader', { ver: srv.version, loader: loaderDef.label }) }),
    el('span', { class: 'badge good', text: t('panel.minecraft.verifiedBadge', { count: fmtNum(app.catalog.index.stats.totalVerifiedEntries, 0) }) })
  ));

  // Category filter tabs
  const tabs = [
    ['recommended', t('panel.minecraft.catRecommended')],
    ['content', t('panel.minecraft.catContent')],
    ['optimization', t('panel.minecraft.catOpt')],
    ['installed', t('panel.minecraft.catInstalled', { count: srv.mods.length })]
  ];
  box.appendChild(el('div', { class: 'btn-row mb-1' },
    ...tabs.map(([id, label]) =>
      el('button', {
        type: 'button',
        class: `btn sm ${mf.tab === id ? 'primary' : ''}`,
        onClick: () => { mf.tab = id; mf.page = 1; app.refreshOpenPanel(); },
        text: label
      })
    )
  ));

  // Search + Sort + Batch Install Bar
  const selCount = app.selectedModIds.size;
  box.appendChild(el('div', { class: 'form-grid mb-1' },
    el('input', {
      type: 'search',
      placeholder: t('panel.minecraft.searchPh'),
      value: mf.query,
      onInput: (e) => { mf.query = e.target.value; mf.page = 1; app.refreshOpenPanel(); }
    }),
    el('select', {
      'aria-label': t('panel.minecraft.sortPopular'),
      onChange: (e) => { mf.sort = e.target.value; mf.page = 1; app.refreshOpenPanel(); }
    },
      el('option', { value: 'popular', selected: mf.sort === 'popular', text: t('panel.minecraft.sortPopular') }),
      el('option', { value: 'cheap', selected: mf.sort === 'cheap', text: t('panel.minecraft.sortCheap') }),
      el('option', { value: 'name', selected: mf.sort === 'name', text: t('panel.minecraft.sortName') })
    ),
    selCount > 0 && el('button', {
      type: 'button',
      class: 'btn primary',
      onClick: () => app.installSelectedModsBatch(srv.id),
      text: t('panel.minecraft.installSelected', { count: selCount, discount: selCount >= 3 ? t('panel.minecraft.batchDiscount') : '' })
    })
  ));

  if (res.items.length === 0) {
    box.appendChild(el('div', { class: 'banner small', text: t('panel.minecraft.noModsMatch') }));
    return box;
  }

  // Compact Mod Cards Grid with crisp Installed & Selected differentiation
  const grid = el('div', { class: 'cards-grid' });
  for (const item of res.items) {
    const isInst = installedIds.has(item.id);
    const isSel = app.selectedModIds.has(item.id);
    const accent = isInst ? 'pixel-accent' : isSel ? 'pink-accent' : '';

    grid.appendChild(el('div', {
      class: `card compact ${accent}`,
      style: 'display:flex;flex-direction:column;justify-content:space-between;gap:5px'
    },
      el('div', {},
        el('div', { class: 'card-header', style: 'margin-bottom:3px' },
          el('strong', { style: 'font-size:0.9rem', text: item.title }),
          el('div', { class: 'btn-row', style: 'gap:4px' },
            isInst && el('span', { class: 'badge good', text: t('panel.minecraft.badgeInstalled') }),
            el('span', { class: `badge ${item.category === 'optimization' ? 'good' : 'pink'}`, text: item.category === 'optimization' ? t('panel.minecraft.badgeOpt') : t('panel.minecraft.badgeContent') })
          )
        ),
        el('div', { class: 'xs muted', text: localizeModBenefit(item.benefitText) })
      ),
      el('div', { class: 'btn-row', style: 'justify-content:space-between;margin-top:2px' },
        el('span', { class: 'xs mono', text: fmtMoney(item.costCents) }),
        isInst
          ? el('button', {
              type: 'button', class: 'btn xs danger',
              onClick: () => app.dispatch({ type: 'remove_mod', serverId: srv.id, modId: item.id }),
              text: t('common.remove')
            })
          : el('div', { class: 'btn-row', style: 'gap:5px' },
              el('button', {
                type: 'button', class: `btn xs ${isSel ? 'pink' : ''}`,
                onClick: () => {
                  if (isSel) app.selectedModIds.delete(item.id);
                  else app.selectedModIds.add(item.id);
                  app.refreshOpenPanel();
                },
                text: isSel ? t('panel.minecraft.selected') : t('panel.minecraft.select')
              }),
              el('button', {
                type: 'button', class: 'btn xs primary',
                onClick: () => app.installSingleMod(srv.id, item.id),
                text: t('common.install')
              })
            )
      )
    ));
  }
  box.appendChild(grid);

  if (res.totalPages > 1) {
    box.appendChild(el('div', { class: 'btn-row mt-2', style: 'justify-content:space-between' },
      el('span', { class: 'xs mono muted', text: t('panel.minecraft.compatibleCount', { count: fmtNum(res.total, 0) }) }),
      el('div', { class: 'btn-row' },
        el('button', { type: 'button', class: 'btn sm', disabled: res.page <= 1, onClick: () => { mf.page--; app.refreshOpenPanel(); }, text: t('panel.minecraft.prev') }),
        el('span', { class: 'xs mono', text: `${res.page} / ${res.totalPages}` }),
        el('button', { type: 'button', class: 'btn sm', disabled: res.page >= res.totalPages, onClick: () => { mf.page++; app.refreshOpenPanel(); }, text: t('panel.minecraft.next') })
      )
    ));
  }
  return box;
}

function renderCustomEventSub(app, srv, lang) {
  const state = app.state;
  const d = app.eventDraft;
  const box = el('div', {});
  if (!srv) return box;

  const earliestDay = Math.max(state.day, (srv.lastEventStartDay ?? -100) + EVENT_COOLDOWN_DAYS);
  const daysWait = Math.max(0, earliestDay - state.day);
  const hasMod = state.staff.some((s) => s.role === 'moderator');
  if (hasMod && !d._delegateManualOverride) d.delegatedToStaff = true;
  if (!hasMod) {
    d.delegatedToStaff = false;
    d._delegateManualOverride = false;
  }

  box.appendChild(el('div', { class: `banner ${daysWait === 0 ? 'good' : 'warn'} small` },
    daysWait === 0
      ? t('panel.minecraft.eventReady', { name: srv.name })
      : t('panel.minecraft.eventCooldown', { name: srv.name, day: earliestDay, week: Math.floor(earliestDay / 7) + 1 })
  ));

  // Scheduled events are permanent (no free cancellation/refund!)
  if (srv.pendingEvent) {
    box.appendChild(el('div', { class: 'card compact pixel-accent mb-2' },
      el('strong', { text: t('panel.minecraft.eventScheduled', { title: srv.pendingEvent.title, day: srv.pendingEvent.startDay }) }),
      el('p', { class: 'xs muted mt-1', style: 'margin-bottom:0', text: srv.pendingEvent.description })
    ));
    return box;
  }

  // Preset Event Idea Chips
  box.appendChild(el('div', { class: 'btn-row mb-2' },
    ...CUSTOM_EVENT_PRESETS.map((pr) =>
      el('button', {
        type: 'button',
        class: 'btn sm',
        onClick: () => {
          d.title = lang === 'uk' ? pr.uk : pr.en;
          d.description = lang === 'uk' ? pr.descUk : pr.descEn;
          d.category = pr.id === 'boss' || pr.id === 'survival' ? 'exploration' : pr.id === 'opening' ? 'social' : pr.id;
          app.refreshOpenPanel();
        },
        text: lang === 'uk' ? pr.uk : pr.en
      })
    )
  ));

  const preview = evaluateCustomEvent({
    title: d.title,
    description: d.description,
    category: d.category,
    budgetCents: Math.round((Number(d.budgetDollars) || 0) * 100),
    server: srv,
    recentEvents: state.eventHistory,
    delegatedToStaff: d.delegatedToStaff && hasMod
  });

  const bandLabel = t(`panel.minecraft.band.${preview.interestBand || 'medium'}`);

  box.appendChild(el('form', {
    class: 'card compact',
    onSubmit: (e) => {
      e.preventDefault();
      app.dispatch({
        type: 'schedule_event',
        serverId: srv.id,
        title: d.title,
        description: d.description,
        category: d.category,
        budgetCents: Math.round((Number(d.budgetDollars) || 0) * 100),
        startDay: earliestDay,
        delegatedToStaff: Boolean(d.delegatedToStaff && hasMod)
      });
    }
  },
    el('div', { class: 'form-grid mb-1' },
      el('div', { class: 'field' },
        el('label', { text: t('panel.minecraft.eventTitleLbl') }),
        el('input', { type: 'text', maxlength: '80', required: true, placeholder: t('panel.minecraft.eventTitlePh'), value: d.title, onInput: (e) => { d.title = e.target.value; } })
      ),
      el('div', { class: 'field' },
        el('label', { text: t('panel.minecraft.eventBudgetLbl') }),
        el('input', { type: 'number', min: '0', max: '2000', step: '20', value: d.budgetDollars, onInput: (e) => { d.budgetDollars = Number(e.target.value); } })
      )
    ),
    el('div', { class: 'field mb-1' },
      el('label', { text: t('panel.minecraft.eventDescLbl') }),
      el('textarea', { maxlength: '600', value: d.description, onInput: (e) => { d.description = e.target.value; } })
    ),
    el('div', { class: 'xs muted mb-1' },
      t('panel.minecraft.eventForecast', { score: preview.score, band: bandLabel, min: preview.expectedTurnoutRange[0], max: preview.expectedTurnoutRange[1] })
    ),
    el('label', { class: 'btn-row xs mb-1', style: 'cursor:pointer' },
      el('input', { type: 'checkbox', disabled: !hasMod, checked: Boolean(d.delegatedToStaff && hasMod), onChange: (e) => { d.delegatedToStaff = e.target.checked; d._delegateManualOverride = true; app.refreshOpenPanel(); } }),
      hasMod ? t('panel.minecraft.eventDelegateYes') : t('panel.minecraft.eventDelegateNo')
    ),
    el('button', {
      type: 'submit',
      class: 'btn primary',
      disabled: daysWait > 0 || getAvailableCashCents(state) < (d.budgetDollars * 100),
      text: daysWait > 0
        ? t('panel.minecraft.eventCooldownBtn', { days: daysWait })
        : t('panel.minecraft.eventScheduleBtn', { ap: d.delegatedToStaff && hasMod ? 1 : 3 })
    })
  ));

  return box;
}
