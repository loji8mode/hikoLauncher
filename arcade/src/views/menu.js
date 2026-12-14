/**
 * Main Menu for Hiko Server Tycoon v0.3.0:
 * - 100% Localized EN / UK
 * - Only supported server types: Vanilla, Fabric, Forge, NeoForge
 * - 12 Independent Authoritative Leaderboard Divisions (v0.3.0 Ruleset 3.0.0)
 */

import { GAME_VERSIONS, SERVER_LOADERS, SERVER_STYLES, DEFAULT_SEASON_ID } from '../../shared/config.js';
import { isSaveCompleted } from '../../shared/saves.js';
import { el } from '../dom.js';
import { t, fmtMoney, fmtNum, getLang } from '../i18n.js';

export function renderMenuView(app) {
  const sub = app.menuSubView || 'new';
  const shell = el('div', { class: 'menu-shell' });

  const logoGrid = el('div', { class: 'pixel-logo-mark', 'aria-hidden': 'true' },
    ...[1,1,1,1, 1,0,0,2, 1,0,0,2, 1,2,2,2].map((c) => el('span', { class: c === 2 ? 'p' : c === 0 ? 'e' : '' }))
  );

  shell.appendChild(el('header', { class: 'menu-hero' },
    el('div', { class: 'menu-title-row' },
      el('div', { class: 'btn-row' },
        logoGrid,
        el('div', {},
          el('h1', { style: 'margin:0;font-size:1.55rem;letter-spacing:-0.03em' },
            t('app.title'), ' ', el('span', { class: 'badge pink', text: t('app.version') })
          ),
          el('div', { class: 'muted small', text: t('app.subtitle') })
        )
      ),
      el('div', { class: 'btn-row' },
        el('button', { type: 'button', class: 'btn sm', onClick: () => app.setLanguage(getLang() === 'en' ? 'uk' : 'en'), text: getLang() === 'en' ? 'UA' : 'EN' }),
        el('button', { type: 'button', class: 'btn sm', onClick: () => app.cycleTheme(), text: `${t('settings.theme')}: ${t(`settings.theme.${app.settings.theme}`)}` }),
        el('a', { class: 'btn sm pink', href: '../', text: t('menu.backToSite') })
      )
    ),
    el('p', { class: 'xs muted mt-1', style: 'margin-bottom:0', text: t('app.disclaimer') })
  ));

  shell.appendChild(el('div', { class: `banner ${app.api.online ? 'good' : 'warn'}`, role: 'status' },
    app.api.online ? `${t('menu.backendOnline')} (${app.api.baseUrl})` : t('menu.backendOffline')
  ));

  const leftNav = el('nav', { class: 'card compact menu-actions', 'aria-label': t('act.menu') },
    Boolean(app.continueSlot) && el('button', {
      type: 'button',
      id: 'menu-continue-btn',
      class: 'btn primary',
      onClick: () => app.continueMostRecentUnfinished(),
      text: t('menu.continue')
    }),
    el('button', { type: 'button', class: `btn ${sub === 'new' ? 'primary' : ''}`, onClick: () => { app.menuSubView = 'new'; app.render(); }, text: t('menu.newGame') }),
    el('button', { type: 'button', class: `btn ${sub === 'join' ? 'primary' : ''}`, onClick: () => { app.menuSubView = 'join'; app.render(); }, text: t('menu.joinRoom') }),
    el('button', { type: 'button', class: `btn ${sub === 'saves' ? 'primary' : ''}`, onClick: () => { app.menuSubView = 'saves'; app.refreshSavesAndRender(); }, text: t('menu.loadSaves') }),
    el('button', { type: 'button', class: `btn ${sub === 'leaderboards' ? 'primary' : ''}`, onClick: () => { app.menuSubView = 'leaderboards'; app.loadLeaderboard(); }, text: t('menu.leaderboards') }),
    el('button', { type: 'button', class: `btn ${sub === 'how' ? 'primary' : ''}`, onClick: () => { app.menuSubView = 'how'; app.render(); }, text: t('menu.howToPlay') }),
    el('button', { type: 'button', class: `btn ${sub === 'settings' ? 'primary' : ''}`, onClick: () => { app.menuSubView = 'settings'; app.render(); }, text: t('menu.settings') })
  );

  let rightPanel;
  if (sub === 'new') rightPanel = renderNewGameForm(app);
  else if (sub === 'join') rightPanel = renderJoinOnlineForm(app);
  else if (sub === 'saves') rightPanel = renderLoadSavesPanel(app);
  else if (sub === 'leaderboards') rightPanel = renderLeaderboardsPanel(app);
  else if (sub === 'how') rightPanel = renderHowToPlayPanel();
  else rightPanel = app.renderSettingsEmbedded();

  shell.appendChild(el('div', { class: 'menu-grid' }, leftNav, rightPanel));
  return shell;
}

function renderNewGameForm(app) {
  const f = app.newGameDraft;
  const lang = getLang();
  if (!SERVER_LOADERS[f.firstServerLoader]) f.firstServerLoader = 'fabric';
  const isOnline = f.mode === 'online_coop' || f.mode === 'ranked_solo';
  if (f.mode === 'ranked_solo') f.gameMode = 'challenge';

  const form = el('form', {
    class: 'card pixel-accent',
    onSubmit: (e) => { e.preventDefault(); app.startNewGame(f); }
  },
    el('h2', { class: 'mb-1', text: t('menu.newGame') }),

    // Challenge vs Sandbox selector cards
    el('div', { class: 'two-col mb-1' },
      modeCard(f.gameMode === 'challenge', t('menu.gameMode.challenge'), t('menu.gameMode.challenge.desc'), () => { f.gameMode = 'challenge'; app.render(); }),
      modeCard(f.gameMode === 'sandbox', t('menu.gameMode.sandbox'), t('menu.gameMode.sandbox.desc'), () => {
        if (f.mode === 'ranked_solo') f.mode = 'solo';
        f.gameMode = 'sandbox';
        app.render();
      })
    ),

    // Difficulty selector cards
    el('div', { class: 'form-grid mb-1' },
      ...['easy', 'normal', 'hard'].map((d) =>
        el('button', {
          type: 'button',
          class: `card compact ${f.difficulty === d ? 'pixel-accent' : ''}`,
          style: `text-align:left;cursor:pointer;border-color:${f.difficulty === d ? 'var(--green)' : 'var(--border)'}`,
          onClick: () => { f.difficulty = d; app.render(); }
        },
          el('div', { class: 'btn-row' }, el('strong', { text: t(`menu.diff.${d}`) }), f.difficulty === d && el('span', { class: 'badge good', text: '✓' })),
          el('div', { class: 'xs muted mt-1', text: t(`menu.diff.${d}.desc`) })
        )
      )
    ),

    el('div', { class: 'form-grid' },
      f.gameMode === 'challenge' && el('div', { class: 'field' },
        el('label', { for: 'ng-dur', text: t('menu.duration') }),
        el('select', { id: 'ng-dur', onChange: (e) => { f.challengeDuration = Number(e.target.value); app.render(); } },
          el('option', { value: '104', selected: f.challengeDuration === 104, text: t('menu.duration.104') }),
          el('option', { value: '208', selected: f.challengeDuration === 208, text: t('menu.duration.208') })
        )
      ),
      el('div', { class: 'field' },
        el('label', { for: 'ng-mode', text: t('menu.playMode') }),
        el('select', { id: 'ng-mode', onChange: (e) => { f.mode = e.target.value; if (f.mode === 'ranked_solo') f.gameMode = 'challenge'; app.render(); } },
          el('option', { value: 'solo', selected: f.mode === 'solo', text: t('menu.mode.solo') }),
          el('option', { value: 'local_coop', selected: f.mode === 'local_coop', text: t('menu.mode.local_coop') }),
          el('option', { value: 'online_coop', selected: f.mode === 'online_coop', disabled: !app.api.online, text: `${t('menu.mode.online_coop')}${app.api.online ? '' : ` ${t('menu.apiOfflineTag')}`}` }),
          el('option', { value: 'ranked_solo', selected: f.mode === 'ranked_solo', disabled: !app.api.online, text: `${t('menu.mode.ranked_solo')}${app.api.online ? '' : ` ${t('menu.apiOfflineTag')}`}` })
        )
      ),
      el('div', { class: 'field' },
        el('label', { for: 'ng-company', text: t('menu.companyName') }),
        el('input', { id: 'ng-company', type: 'text', maxlength: '32', required: true, value: f.companyName, onInput: (e) => { f.companyName = e.target.value; } })
      ),
      el('div', { class: 'field' },
        el('label', { for: 'ng-server', text: t('menu.firstServerName') }),
        el('input', { id: 'ng-server', type: 'text', maxlength: '32', required: true, value: f.firstServerName, onInput: (e) => { f.firstServerName = e.target.value; } })
      ),
      el('div', { class: 'field' },
        el('label', { for: 'ng-style', text: t('menu.style') }),
        el('select', { id: 'ng-style', onChange: (e) => { f.firstServerStyle = e.target.value; } },
          ...Object.values(SERVER_STYLES).map((st) => el('option', { value: st.id, selected: f.firstServerStyle === st.id, text: lang === 'uk' ? st.uk : st.en }))
        )
      ),
      el('div', { class: 'field' },
        el('label', { for: 'ng-loader', text: t('menu.loader') }),
        el('select', { id: 'ng-loader', onChange: (e) => { f.firstServerLoader = e.target.value; } },
          ...Object.values(SERVER_LOADERS).map((l) => el('option', { value: l.id, selected: f.firstServerLoader === l.id, text: l.label }))
        )
      ),
      el('div', { class: 'field' },
        el('label', { for: 'ng-version', text: t('menu.version') }),
        el('select', { id: 'ng-version', onChange: (e) => { f.firstServerVersion = e.target.value; } },
          ...GAME_VERSIONS.map((v) => el('option', { value: v, selected: f.firstServerVersion === v, text: v }))
        )
      ),
      isOnline
        ? el('div', { class: 'field' },
            el('label', { for: 'ng-pseudo', text: t('menu.pseudonym') }),
            el('input', { id: 'ng-pseudo', type: 'text', required: true, maxlength: '24', value: f.pseudonym || app.api.session?.account?.pseudonym || '', onInput: (e) => { f.pseudonym = e.target.value; } })
          )
        : el('div', { class: 'field' },
            el('label', { for: 'ng-seed', text: t('menu.seed') }),
            el('input', { id: 'ng-seed', type: 'text', placeholder: t('menu.seedPlaceholder'), value: f.seed || '', onInput: (e) => { f.seed = e.target.value; } })
          )
    ),

    !isOnline && el('label', { class: 'btn-row mt-1 small', style: 'cursor:pointer' },
      el('input', {
        id: 'ng-tutorial',
        type: 'checkbox',
        checked: Boolean(f.tutorialEnabled),
        onChange: (e) => { f.tutorialEnabled = e.target.checked; }
      }),
      t('menu.tutorialToggle')
    ),

    el('div', { class: 'btn-row mt-2' },
      el('button', { type: 'submit', class: 'btn primary', disabled: isOnline && !app.api.online, text: t('menu.startBtn') })
    )
  );
  return form;
}

function modeCard(active, title, sub, onClick) {
  return el('button', {
    type: 'button',
    class: `card compact ${active ? 'pixel-accent' : ''}`,
    style: `text-align:left;cursor:pointer;border-color:${active ? 'var(--green)' : 'var(--border)'}`,
    onClick
  },
    el('div', { class: 'btn-row' }, el('strong', { text: title }), active && el('span', { class: 'badge good', text: '✓' })),
    el('div', { class: 'xs muted mt-1', text: sub })
  );
}

function renderJoinOnlineForm(app) {
  const j = app.joinDraft;
  return el('section', { class: 'card pixel-accent' },
    el('h2', { class: 'mb-1', text: t('menu.joinRoom') }),
    !app.api.online && el('div', { class: 'banner warn', text: t('menu.backendOffline') }),
    el('form', { onSubmit: (e) => { e.preventDefault(); app.joinOnlineRoom(j); } },
      el('div', { class: 'form-grid' },
        el('div', { class: 'field' },
          el('label', { for: 'jn-pseudo', text: t('menu.yourPseudonym') }),
          el('input', { id: 'jn-pseudo', type: 'text', required: true, maxlength: '24', value: j.pseudonym || app.api.session?.account?.pseudonym || '', onInput: (e) => { j.pseudonym = e.target.value; } })
        ),
        el('div', { class: 'field' },
          el('label', { for: 'jn-room', text: t('menu.roomId') }),
          el('input', { id: 'jn-room', type: 'text', required: true, value: j.roomId, onInput: (e) => { j.roomId = e.target.value.trim(); } })
        ),
        el('div', { class: 'field' },
          el('label', { for: 'jn-inv', text: t('menu.inviteCode') }),
          el('input', { id: 'jn-inv', type: 'text', required: true, value: j.inviteCode, onInput: (e) => { j.inviteCode = e.target.value.trim(); } })
        )
      ),
      el('div', { class: 'btn-row mt-2' },
        el('button', { type: 'submit', class: 'btn primary', disabled: !app.api.online, text: t('menu.joinBtn') })
      )
    )
  );
}

function renderLoadSavesPanel(app) {
  const card = el('section', { class: 'card' },
    el('div', { class: 'card-header' },
      el('h2', { text: t('menu.loadSaves') }),
      el('label', { class: 'btn sm', style: 'cursor:pointer' },
        t('settings.importJson'),
        el('input', { type: 'file', accept: '.json,application/json', style: 'display:none', onChange: (e) => { if (e.target.files?.[0]) app.importJsonFile(e.target.files[0]); e.target.value = ''; } })
      )
    ),
    el('p', { class: 'small muted', text: t('menu.savesMigrationNote') })
  );

  if (!app.saveSlots || app.saveSlots.length === 0) {
    card.appendChild(el('p', { class: 'muted', text: t('menu.noSaves') }));
    return card;
  }

  card.appendChild(el('div', { class: 'table-wrap' },
    el('table', {},
      el('thead', {}, el('tr', {},
        el('th', { text: t('menu.slotCol') }),
        el('th', { text: t('menu.weekCol') }),
        el('th', { text: t('menu.modeCol') }),
        el('th', { text: t('menu.cashCol') }),
        el('th', { text: t('menu.actionsCol') })
      )),
      el('tbody', {}, ...app.saveSlots.map((sl) => {
        const completed = isSaveCompleted(sl);
        return el('tr', {},
          el('td', {},
            el('div', { class: 'btn-row', style: 'gap:6px' },
              el('strong', { text: sl.label }),
              completed && el('span', { class: 'badge pink', text: t('menu.saveCompletedBadge') })
            ),
            el('div', { class: 'xs muted', text: completed && Number.isFinite(sl.finalScore) ? `${sl.slotId} · ${t('challenge.pts', { pts: fmtNum(sl.finalScore, 0) })}` : sl.slotId })
          ),
          el('td', { class: 'mono', text: `${sl.week}` }),
          el('td', { text: t(`menu.diff.${sl.difficulty || 'normal'}`) }),
          el('td', { class: 'mono', text: fmtMoney(sl.treasuryCents) }),
          el('td', {}, el('div', { class: 'btn-row' },
            completed
              ? el('button', { type: 'button', class: 'btn sm pink', onClick: () => app.reviewCompletedSave(sl.slotId), text: t('menu.reviewResults') })
              : el('button', { type: 'button', class: 'btn sm primary', onClick: () => app.loadSlot(sl.slotId), text: t('menu.load') }),
            el('button', { type: 'button', class: 'btn sm danger', onClick: () => app.deleteSlotConfirm(sl.slotId, sl.label), text: t('common.delete') })
          ))
        );
      }))
    )
  ));
  return card;
}

export function renderLeaderboardsPanel(app) {
  const lb = app.leaderboardState;
  const card = el('section', { class: 'card' },
    el('div', { class: 'card-header' },
      el('h2', { text: t('menu.lbTitle') }),
      el('span', { class: `badge ${app.api.online ? 'good' : 'warn'}`, text: app.api.online ? t('menu.lbSeason', { season: DEFAULT_SEASON_ID }) : t('menu.lbOffline') })
    ),
    el('p', { class: 'small muted', text: t('menu.lbSubtitle') })
  );

  card.appendChild(el('div', { class: 'form-grid mb-2' },
    el('select', { 'aria-label': t('menu.playMode'), onChange: (e) => { lb.team = e.target.value; app.loadLeaderboard(); } },
      el('option', { value: 'solo', selected: lb.team === 'solo', text: t('menu.lbSolo') }),
      el('option', { value: 'duo', selected: lb.team === 'duo', text: t('menu.lbDuo') })
    ),
    el('select', { 'aria-label': t('menu.difficulty'), onChange: (e) => { lb.diff = e.target.value; app.loadLeaderboard(); } },
      el('option', { value: 'easy', selected: lb.diff === 'easy', text: t('menu.diff.easy') }),
      el('option', { value: 'normal', selected: lb.diff === 'normal', text: t('menu.diff.normal') }),
      el('option', { value: 'hard', selected: lb.diff === 'hard', text: t('menu.diff.hard') })
    ),
    el('select', { 'aria-label': t('menu.duration'), onChange: (e) => { lb.dur = Number(e.target.value); app.loadLeaderboard(); } },
      el('option', { value: '104', selected: lb.dur === 104, text: t('menu.lb104') }),
      el('option', { value: '208', selected: lb.dur === 208, text: t('menu.lb208') })
    )
  ));

  const divKey = `${lb.team}_${lb.diff}_${lb.dur}`;
  if (!app.api.online) {
    card.appendChild(el('div', { class: 'banner warn', text: t('menu.lbBackendHint') }));
    return card;
  }
  if (lb.loading) {
    card.appendChild(el('p', { class: 'muted', text: t('menu.lbLoading') }));
    return card;
  }
  if (!lb.entries || lb.entries.length === 0) {
    card.appendChild(el('div', { class: 'banner', text: t('menu.lbEmpty', { division: divKey, dur: lb.dur }) }));
    return card;
  }

  card.appendChild(el('div', { class: 'table-wrap' },
    el('table', {},
      el('thead', {}, el('tr', {},
        el('th', { text: '#' }),
        el('th', { text: t('menu.lbPlayerCol') }),
        el('th', { text: t('menu.lbScoreCol') }),
        el('th', { text: t('menu.lbUptimeCol') }),
        el('th', { text: t('menu.lbOutagesCol') })
      )),
      el('tbody', {}, ...lb.entries.map((row) =>
        el('tr', {},
          el('td', { class: 'mono', text: String(row.rank) }),
          el('td', { text: row.displayName }),
          el('td', { class: 'mono', text: fmtNum(row.finalScore, 0) }),
          el('td', { class: 'mono', text: `${(row.uptimeAvg * 100).toFixed(1)}%` }),
          el('td', { class: 'mono', text: String(row.outageDays) })
        )
      ))
    )
  ));
  return card;
}

function renderHowToPlayPanel() {
  return el('section', { class: 'card' },
    el('h2', { class: 'mb-1', text: t('menu.howToPlay') }),
    el('ul', { class: 'small', style: 'display:flex;flex-direction:column;gap:7px;padding-left:18px' },
      el('li', {}, el('strong', { text: `${t('menu.how1Title')} ` }), t('menu.how1Body')),
      el('li', {}, el('strong', { text: `${t('menu.how2Title')} ` }), t('menu.how2Body')),
      el('li', {}, el('strong', { text: `${t('menu.how3Title')} ` }), t('menu.how3Body')),
      el('li', {}, el('strong', { text: `${t('menu.how4Title')} ` }), t('menu.how4Body')),
      el('li', {}, el('strong', { text: `${t('menu.how5Title')} ` }), t('menu.how5Body'))
    )
  );
}
