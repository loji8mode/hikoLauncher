/**
 * Settings, Audio Controls, Accessibility, Online API Base URL, and Local Save Management (v0.3.0).
 * 100% localized EN / UK; live language switching without game restart.
 */

import { el } from '../dom.js';
import { t, fmtMoney } from '../i18n.js';

export function renderSettingsView(app, { embeddedInMenu = false } = {}) {
  const s = app.settings;
  const audioStatus = app.audio.getStatus();
  const root = el('div', {});

  // 1. Appearance & Accessibility
  root.appendChild(el('section', { class: 'card compact mb-2' },
    el('h2', { class: 'mb-1', text: t('settings.title') }),
    el('div', { class: 'form-grid' },
      el('div', { class: 'field' },
        el('label', { for: 'set-lang', text: t('settings.language') }),
        el('select', {
          id: 'set-lang',
          onChange: (e) => app.setLanguage(e.target.value)
        },
          el('option', { value: 'en', selected: s.language === 'en', text: 'English (EN)' }),
          el('option', { value: 'uk', selected: s.language === 'uk', text: 'Українська (UK)' })
        )
      ),
      el('div', { class: 'field' },
        el('label', { for: 'set-theme', text: t('settings.theme') }),
        el('select', {
          id: 'set-theme',
          onChange: (e) => app.updateSettings({ theme: e.target.value })
        },
          el('option', { value: 'system', selected: s.theme === 'system', text: t('settings.theme.system') }),
          el('option', { value: 'light', selected: s.theme === 'light', text: t('settings.theme.light') }),
          el('option', { value: 'dark', selected: s.theme === 'dark', text: t('settings.theme.dark') })
        )
      ),
      el('div', { class: 'field' },
        el('label', { for: 'set-font', text: t('settings.fontSize') }),
        el('select', {
          id: 'set-font',
          onChange: (e) => app.updateSettings({ fontSize: e.target.value })
        },
          el('option', { value: 'small', selected: s.fontSize === 'small', text: t('settings.font.small') }),
          el('option', { value: 'normal', selected: s.fontSize === 'normal', text: t('settings.font.normal') }),
          el('option', { value: 'large', selected: s.fontSize === 'large', text: t('settings.font.large') })
        )
      ),
      el('div', { class: 'field' },
        el('label', { for: 'set-api', text: t('settings.apiUrl') }),
        el('div', { class: 'btn-row' },
          el('input', {
            id: 'set-api', type: 'text', value: s.apiBaseUrl,
            onChange: (e) => app.updateApiBaseUrl(e.target.value.trim())
          }),
          el('button', { type: 'button', class: 'btn sm', onClick: () => app.checkBackendHealth(), text: t('settings.testApi') })
        )
      )
    ),
    el('label', { class: 'btn-row mt-1 small', style: 'cursor:pointer' },
      el('input', {
        type: 'checkbox',
        checked: Boolean(s.reducedMotion),
        onChange: (e) => app.updateSettings({ reducedMotion: e.target.checked })
      }),
      t('settings.reducedMotion')
    )
  ));

  // 2. Audio & Music Controls
  root.appendChild(el('section', { class: 'card compact mb-2' },
    el('h2', { class: 'mb-1', text: t('settings.audioTitle') }),
    el('div', { class: 'banner warn small', text: t('settings.audioBlocker') }),
    el('div', { class: 'form-grid' },
      volumeSlider('masterVolume', t('settings.masterVol'), s.masterVolume, (v) => app.updateSettings({ masterVolume: v })),
      volumeSlider('musicVolume', t('settings.musicVol'), s.musicVolume, (v) => app.updateSettings({ musicVolume: v })),
      volumeSlider('sfxVolume', t('settings.sfxVol'), s.sfxVolume, (v) => app.updateSettings({ sfxVolume: v }))
    ),
    el('div', { class: 'btn-row mt-1' },
      el('label', { class: 'btn-row small', style: 'cursor:pointer' },
        el('input', { type: 'checkbox', checked: Boolean(s.muted), onChange: (e) => app.updateSettings({ muted: e.target.checked }) }),
        t('settings.mute')
      ),
      el('label', { class: 'btn-row small', style: 'cursor:pointer' },
        el('input', { type: 'checkbox', checked: Boolean(s.pauseAudioOnHide), onChange: (e) => app.updateSettings({ pauseAudioOnHide: e.target.checked }) }),
        t('settings.pauseHidden')
      )
    ),
    el('div', { class: 'btn-row mt-2' },
      el('label', { class: 'btn sm', style: 'cursor:pointer' },
        audioStatus.hasMusicTrack ? t('settings.musicLoaded', { name: audioStatus.musicTrackName }) : t('settings.loadMusic'),
        el('input', {
          type: 'file', accept: 'audio/*', style: 'display:none',
          onChange: (e) => {
            if (e.target.files?.[0]) {
              app.audio.loadLocalMusicFile(e.target.files[0]);
              app.toast(t('toast.musicLoaded', { name: e.target.files[0].name }));
              app.render();
              if (app.openPanelId) app.refreshOpenPanel();
            }
          }
        })
      ),
      audioStatus.hasMusicTrack && el('button', {
        type: 'button', class: 'btn sm primary',
        onClick: () => { app.audio.toggleMusicPlayback(); app.render(); if (app.openPanelId) app.refreshOpenPanel(); },
        text: audioStatus.playing ? t('settings.pauseMusic') : t('settings.playMusic')
      }),
      el('label', { class: 'btn sm', style: 'cursor:pointer' },
        t('settings.loadSfx'),
        el('input', {
          type: 'file', accept: 'audio/*', style: 'display:none',
          onChange: (e) => {
            if (e.target.files?.[0]) {
              app.audio.loadLocalSfxFile('click', e.target.files[0]);
              app.audio.playSfx('click');
              app.toast(t('toast.sfxLoaded', { name: e.target.files[0].name }));
            }
          }
        })
      )
    )
  ));

  // 3. Save Management & Export/Import (when inside a run)
  if (!embeddedInMenu && app.state) {
    let slotName = `${app.state.company.name} W${app.state.week}`;
    const saveCard = el('section', { class: 'card compact mb-2' },
      el('h2', { class: 'mb-1', text: t('settings.savesTitle') }),
      el('div', { class: 'btn-row mb-2' },
        el('input', {
          type: 'text', maxlength: '48', style: 'max-width:240px', value: slotName,
          onInput: (e) => { slotName = e.target.value; }
        }),
        el('button', {
          type: 'button', class: 'btn primary',
          onClick: () => app.saveManualSlot(slotName),
          text: t('settings.saveNewSlot')
        }),
        el('button', {
          type: 'button', class: 'btn',
          onClick: () => app.exportCurrentSave(),
          text: t('settings.exportJson')
        }),
        el('label', { class: 'btn', style: 'cursor:pointer' },
          t('settings.importJson'),
          el('input', {
            type: 'file', accept: '.json,application/json', style: 'display:none',
            onChange: (e) => {
              if (e.target.files?.[0]) app.importJsonFile(e.target.files[0]);
              e.target.value = '';
            }
          })
        )
      )
    );

    if (app.saveSlots?.length > 0) {
      saveCard.appendChild(el('div', { class: 'table-wrap' },
        el('table', {},
          el('thead', {}, el('tr', {},
            el('th', { text: t('menu.slotCol') }),
            el('th', { text: t('menu.weekCol') }),
            el('th', { text: t('menu.cashCol') }),
            el('th', { text: t('menu.actionsCol') })
          )),
          el('tbody', {}, ...app.saveSlots.map((sl) =>
            el('tr', {},
              el('td', { text: `${sl.label} (${sl.slotId})` }),
              el('td', { class: 'mono', text: String(sl.week) }),
              el('td', { class: 'mono', text: fmtMoney(sl.treasuryCents) }),
              el('td', {},
                el('div', { class: 'btn-row' },
                  el('button', { class: 'btn sm primary', type: 'button', onClick: () => app.loadSlot(sl.slotId), text: t('menu.load') }),
                  el('button', { class: 'btn sm danger', type: 'button', onClick: () => app.deleteSlotConfirm(sl.slotId, sl.label), text: t('common.delete') })
                )
              )
            )
          ))
        )
      ));
    }
    root.appendChild(saveCard);
  }

  // 4. Reset UI Preferences Only
  root.appendChild(el('section', { class: 'card compact' },
    el('button', {
      type: 'button',
      class: 'btn danger',
      onClick: () => app.resetPreferencesOnly(),
      text: t('settings.resetPrefs')
    })
  ));

  return root;
}

function volumeSlider(id, label, value, onChange) {
  const numSpan = el('span', { class: 'mono xs', text: `${value}%` });
  return el('div', { class: 'field' },
    el('div', { class: 'btn-row', style: 'justify-content:space-between' },
      el('label', { for: `vol-${id}`, text: label }),
      numSpan
    ),
    el('input', {
      id: `vol-${id}`, type: 'range', min: '0', max: '100', value: String(value),
      onInput: (e) => {
        const v = Number(e.target.value);
        numSpan.textContent = `${v}%`;
        onChange(v);
      }
    })
  );
}
