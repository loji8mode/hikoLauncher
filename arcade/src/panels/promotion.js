/**
 * Panel 3: Unified Promotion & Automated Media Team Production (v0.3.0 Section 4).
 *
 * - Removed redundant delegation checkbox & explanatory clutter!
 * - When Media Team is hired, TikTok/Shorts & YouTube videos ALWAYS run at 0 Founder AP & 0 Burnout,
 *   bounded by transparent weekly production capacity (`remaining / capacity`).
 * - Clearly distinguishes Founder activities, Automated Media Team productions, and Marketing Campaigns.
 */

import { DIFFICULTIES, PROMOTION_OPTIONS } from '../../shared/config.js';
import { getAvailableCashCents } from '../../shared/state.js';
import { getMediaProductionStatus } from '../../shared/actions.js';
import { el, progressMeter } from '../dom.js';
import { t, plural, fmtMoney, fmtNum, getLang } from '../i18n.js';

export function renderPromotionPanel(app) {
  const state = app.state;
  const lang = getLang();
  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  const availCash = getAvailableCashCents(state);
  const mediaCap = getMediaProductionStatus(state);
  const wrap = el('div', {});

  // Compact Media Team Weekly Production Capacity Banner (only when hired!)
  if (mediaCap.hasMediaTeam) {
    const usedPct = mediaCap.capacity > 0 ? Math.round((mediaCap.used / mediaCap.capacity) * 100) : 100;
    const tone = mediaCap.remaining === 0 ? 'warn' : 'good';
    wrap.appendChild(el('div', { class: `card compact mb-2 ${mediaCap.remaining > 0 ? 'pixel-accent' : 'warn-accent'}` },
      el('div', { class: 'card-header', style: 'margin-bottom:4px' },
        el('strong', { text: t('panel.promotion.mediaCapacityTitle', { level: mediaCap.level }) }),
        el('span', { class: `badge ${tone}`, text: `${mediaCap.remaining} / ${mediaCap.capacity}` })
      ),
      el('div', { class: 'xs muted mb-1', text: t('panel.promotion.mediaCapacitySub', { remaining: mediaCap.remaining, cap: mediaCap.capacity }) }),
      progressMeter(usedPct, mediaCap.remaining === 0 ? 'warn' : 'good')
    ));
  }

  // 6 Streamlined Promotion Cards
  const grid = el('div', { class: 'cards-grid' });
  for (const opt of Object.values(PROMOTION_OPTIONS)) {
    const cost = Math.round(opt.costCents * diff.costFactor);
    const autoByMediaTeam = Boolean(opt.canDelegate && mediaCap.hasMediaTeam);
    const capExhausted = autoByMediaTeam && mediaCap.remaining <= 0;
    const apCost = autoByMediaTeam ? 0 : opt.apCost;
    const burnCost = autoByMediaTeam ? 0 : opt.burnoutCost;

    const categoryBadge = autoByMediaTeam
      ? el('span', { class: 'badge good', text: t('panel.promotion.mediaTeamTag') })
      : opt.kind === 'media' || opt.burnoutCost > 0
        ? el('span', { class: 'badge info', text: t('panel.promotion.founderOnlyTag') })
        : el('span', { class: 'badge pink', text: t('panel.promotion.campaignTag') });

    const costLine = t('panel.promotion.costLine', {
      ap: t('common.ap', { n: apCost }),
      burnout: burnCost > 0 ? t('event.burnoutTag', { n: burnCost }) : t('panel.promotion.zeroBurnout'),
      duration: opt.durationWeeks > 1 ? t('panel.promotion.durationPart', { weeks: plural(opt.durationWeeks, 'pl.week') }) : ''
    });

    const btnText = autoByMediaTeam
      ? (capExhausted
          ? t('panel.promotion.launchCapFull', { used: mediaCap.used, cap: mediaCap.capacity })
          : t('panel.promotion.launchMediaAuto', { remaining: mediaCap.remaining, cap: mediaCap.capacity }))
      : t('panel.promotion.launchFounder', { ap: apCost });

    grid.appendChild(el('div', { class: `card compact ${autoByMediaTeam ? 'pixel-accent' : ''}` },
      el('div', { class: 'card-header', style: 'margin-bottom:4px' },
        el('strong', { text: lang === 'uk' ? opt.ukName : opt.enName }),
        el('span', { class: `badge ${cost === 0 ? 'good' : 'pink'}`, text: cost === 0 ? t('common.free') : fmtMoney(cost) })
      ),
      el('div', { class: 'mb-1' }, categoryBadge),
      el('p', { class: 'xs muted', style: 'margin:0 0 7px', text: lang === 'uk' ? opt.ukDesc : opt.enDesc }),
      el('div', { class: 'xs mono muted mb-1', text: costLine }),
      el('button', {
        type: 'button',
        class: 'btn sm primary',
        disabled: availCash < cost || capExhausted,
        onClick: () => app.dispatch({
          type: 'launch_promotion',
          optionId: opt.id,
          targetServerId: 'network'
        }),
        text: btnText
      })
    ));
  }
  wrap.appendChild(grid);

  // Active campaigns & recent videos
  if (state.activeCampaigns.length > 0 || state.mediaHistory.length > 0) {
    wrap.appendChild(el('hr', { class: 'divider' }));
    if (state.activeCampaigns.length > 0) {
      wrap.appendChild(el('div', { class: 'btn-row mb-1' },
        el('strong', { class: 'small', text: t('panel.promotion.activeCampaigns') }),
        ...state.activeCampaigns.map((c) => {
          const def = PROMOTION_OPTIONS[c.packageId];
          const label = def ? (lang === 'uk' ? def.ukName : def.enName) : c.packageId;
          return el('span', { class: 'badge pink', text: `${label} (${t('panel.promotion.weeksLeft', { n: c.weeksRemaining })})` });
        })
      ));
    }
    if (state.mediaHistory.length > 0) {
      wrap.appendChild(el('div', { class: 'small muted mt-1' },
        el('strong', { text: `${t('panel.promotion.recentVideos')} ` }),
        [...state.mediaHistory].reverse().slice(0, 4).map((m) =>
          `[${m.format.toUpperCase()}] ${t('panel.promotion.viewsLabel', { views: fmtNum(m.views, 0) })}${m.viral ? ` 🔥 ${t('panel.promotion.viralTag')}` : ''}`
        ).join(' · ')
      ));
    }
  }

  return wrap;
}
