/**
 * Panel 1: Compact Hardware & Infrastructure Upgrades with Live Status Indicators (v0.3.3).
 *
 * - Reuses `evaluateHostHardwareStatuses` (`shared/status.js` + `shared/diagnostics.js`) for
 *   consistent green (<70%), yellow (70–89%), red (>=90%), and neutral (N/A) component status indicators.
 * - Displays real utilization %, compact progress bars, colored card borders, localized status labels,
 *   and exact diagnostic warning reasons for CPU, RAM, Storage, Network, Cooling, Power, and Host Condition.
 * - Never fabricates percentages for non-metered parts (GPU, UPS).
 * - Updates immediately on upgrade, sell, repair, mod install, world optimization, or host switching.
 */

import {
  DIFFICULTIES,
  HARDWARE_PARTS,
  REQUIRED_PART_IDS,
  MAX_PART_TIER,
  SUPERTECHS,
  getPartUpgradeCostCents,
  getNewHostCostCents,
  MAX_HOSTS_FOR_SUPERTECH_GATE
} from '../../shared/config.js';
import { isHostMaxed, getAvailableCashCents } from '../../shared/state.js';
import {
  canBuyNewHost,
  getHostRamCapacityGb,
  getHostStorageCapacityGb,
  getHostPowerDrawWatts,
  getHostPowerCapacityWatts,
  getHostResaleValueCents,
  getPartDowngradeRefundCents,
  getSupertechUpgradeCost
} from '../../shared/actions.js';
import { evaluateHostHardwareStatuses } from '../../shared/status.js';
import { getHostWeeklyUpkeepCents } from '../../shared/simulation.js';
import { el, tierPips, progressMeter } from '../dom.js';
import { t, fmtMoney, getLang, localizeHardwareTierLabel } from '../i18n.js';

function formatPartTelemetryDetail(st, lang) {
  const d = st?.detail;
  if (!d || d.type === 'none') return '';
  const gbUnit = lang === 'uk' ? 'ГБ' : 'GB';
  const wUnit = lang === 'uk' ? 'Вт' : 'W';
  const mbpsUnit = lang === 'uk' ? 'Мбіт/с' : 'Mbps';
  const msUnit = lang === 'uk' ? 'мс' : 'ms';

  if (d.type === 'cpu') {
    return d.activeWorlds > 0 ? `${d.tps} TPS · ${d.mspt} ${msUnit}` : t('hwStatus.idle');
  }
  if (d.type === 'ram' || d.type === 'storage') {
    return `${d.usedGb}/${d.capGb} ${gbUnit}`;
  }
  if (d.type === 'network') {
    if (d.activeWorlds <= 0) return t('hwStatus.idle');
    return d.pingMs > 0 ? `${d.estMbps}/${d.capMbps} ${mbpsUnit} · ${d.pingMs} ${msUnit}` : `${d.estMbps}/${d.capMbps} ${mbpsUnit}`;
  }
  if (d.type === 'cooling' || d.type === 'power') {
    return `${d.drawW}/${d.capW} ${wUnit}`;
  }
  return '';
}

export function renderUpgradesPanel(app) {
  const state = app.state;
  const lang = getLang();
  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  const availCash = getAvailableCashCents(state);
  const gate = canBuyNewHost(state);
  const nextHostCost = getNewHostCostCents(state.hosts.length, diff.costFactor);
  const maxedCount = state.hosts.filter(isHostMaxed).length;

  const host = state.hosts.find((h) => h.id === app.selectedHostId) || state.hosts[state.hosts.length - 1] || state.hosts[0];
  app.selectedHostId = host.id;

  // Single authoritative source of truth shared with main dashboard diagnostics
  const hwEval = evaluateHostHardwareStatuses(state, host.id);
  const diag = hwEval.diagnostics;
  const cond = hwEval.condition;

  const wrap = el('div', {});

  // Compact Host Selector, Hardware Condition Strip & Expansion Bar
  const gateText = gate.ok
    ? ''
    : t('panel.upgrades.gateReason', { hosts: (gate.unmaxedHosts || []).slice(0, 2).join(', ') });

  const issueCountByHost = new Map();
  for (const iss of diag.issues) {
    if (!iss.hostId) continue;
    issueCountByHost.set(iss.hostId, (issueCountByHost.get(iss.hostId) || 0) + 1);
  }

  wrap.appendChild(el('div', { class: 'card compact mb-2' },
    el('div', { class: 'card-header', style: 'margin-bottom:6px' },
      el('div', { class: 'btn-row' },
        state.hosts.length > 1
          ? el('select', {
              id: 'upgrades-host-select',
              style: 'width:auto;min-width:185px',
              'aria-label': t('panel.upgrades.selectHost'),
              onChange: (e) => { app.selectedHostId = e.target.value; app.refreshOpenPanel(); }
            }, ...state.hosts.map((h) => {
              const cnt = issueCountByHost.get(h.id) || 0;
              const suffix = `${isHostMaxed(h) ? ` ${t('panel.upgrades.maxedTag')}` : ''}${cnt > 0 ? ` (⚠ ${cnt})` : ''}`;
              return el('option', { value: h.id, selected: h.id === host.id, text: `${h.name}${suffix}` });
            }))
          : el('strong', { text: `${host.name}${isHostMaxed(host) ? ` ${t('panel.upgrades.maxedTag')}` : ''}` }),
        el('span', { class: 'badge info', text: t('panel.upgrades.hostsBadge', { count: state.hosts.length, maxed: maxedCount, gate: MAX_HOSTS_FOR_SUPERTECH_GATE }) })
      ),
      el('div', { class: 'btn-row' },
        el('button', {
          type: 'button',
          class: 'btn sm primary',
          disabled: !gate.ok || availCash < nextHostCost,
          title: gate.ok ? t('common.ap', { n: 1 }) : gateText,
          onClick: () => app.dispatch({ type: 'buy_host' }),
          text: t('panel.upgrades.buyHost', { price: fmtMoney(nextHostCost) })
        }),
        (host.condition < 90 || host.status === 'failed') && el('button', {
          type: 'button',
          id: 'upgrades-repair-btn',
          class: `btn sm ${cond?.tone === 'danger' ? 'danger' : 'warn'}`,
          onClick: () => app.dispatch({ type: 'repair_host', hostId: host.id }),
          text: t('panel.upgrades.repair', { pct: Math.round(host.condition) })
        })
      )
    ),

    // Live Hardware Condition Status Bar for the currently selected host (warning details via hover tooltip)
    cond && (() => {
      const condReason = cond.reasonIssue ? t(cond.reasonIssue.whyKey, cond.reasonIssue.vars) : '';
      return el('div', {
        class: `hw-cond-strip ${cond.tone}`,
        id: 'upgrades-host-condition',
        'data-status-tone': cond.tone,
        ...(condReason ? { title: condReason } : {})
      },
        el('div', { class: 'hw-status-top' },
          el('div', { class: 'btn-row', style: 'gap:6px' },
            el('strong', { text: t('hwStatus.conditionTitle') }),
            el('span', { class: `badge ${cond.tone}`, ...(condReason ? { title: condReason } : {}), text: `${cond.icon} ${t(cond.labelKey)}` })
          ),
          el('span', { class: `mono tone-${cond.tone}`, style: 'font-weight:800', text: `${cond.pct}%` })
        ),
        progressMeter(cond.pct, cond.tone)
      );
    })(),

    !gate.ok && el('div', { class: 'xs muted mt-1', text: gateText }),
    el('div', { class: 'mt-1' },
      el('div', { class: 'xs muted mb-1', text: state.research.supertechUnlocked
        ? t('panel.upgrades.supertechUnlocked')
        : t('panel.upgrades.supertechProgress', { maxed: maxedCount, gate: MAX_HOSTS_FOR_SUPERTECH_GATE }) }),
      progressMeter((maxedCount / MAX_HOSTS_FOR_SUPERTECH_GATE) * 100, 'pink')
    )
  ));

  // Compact 8-Component Upgrade Comparison Grid with Live Semantic Status Indicators
  const grid = el('div', { class: 'cards-grid' });
  for (const partId of REQUIRED_PART_IDS) {
    const def = HARDWARE_PARTS[partId];
    const partName = lang === 'uk' ? def.ukName : def.enName;
    const curTier = host.parts[partId] || 0;
    const curSpec = def.tiers[curTier];
    const prevSpec = curTier > 0 ? def.tiers[curTier - 1] : null;
    const nextSpec = curTier < MAX_PART_TIER ? def.tiers[curTier + 1] : null;
    const cost = nextSpec ? getPartUpgradeCostCents(partId, curTier + 1, diff.costFactor) : 0;
    const refund = curTier > 0 ? getPartDowngradeRefundCents(host, partId, state.week, diff.costFactor) : 0;
    const curLbl = localizeHardwareTierLabel(curSpec.label);
    const nextLbl = nextSpec ? localizeHardwareTierLabel(nextSpec.label) : null;
    const prevLbl = prevSpec ? localizeHardwareTierLabel(prevSpec.label) : null;

    const pStat = hwEval.parts[partId] || {
      hasUtilization: false, utilizationPct: null, tone: 'neutral', icon: '•', labelKey: 'hwStatus.notApplicable', reasonIssue: null
    };
    const detailText = formatPartTelemetryDetail(pStat, lang);
    const reasonTip = pStat.reasonIssue ? t(pStat.reasonIssue.whyKey, pStat.reasonIssue.vars) : '';

    grid.appendChild(el('div', {
      class: `card compact hw-card tone-${pStat.tone}`,
      'data-part-id': partId,
      'data-status-tone': pStat.tone,
      ...(reasonTip ? { title: reasonTip } : {})
    },
      el('div', { class: 'hw-card-top' },
        el('div', { class: 'hw-title-row' },
          el('strong', { class: 'hw-part-name', text: partName }),
          tierPips(curTier, MAX_PART_TIER)
        ),
        el('div', { class: 'hw-sub-row' },
          el('span', { class: 'xs mono muted hw-tier-text', text: nextLbl ? `${curLbl} → ${nextLbl}` : `${curLbl} (${t('common.max')})` }),
          el('span', {
            class: `badge ${pStat.tone}`,
            ...(reasonTip ? { title: reasonTip } : {}),
            text: `${pStat.icon} ${t(pStat.labelKey)}`
          })
        ),

        // Compact live utilization indicator (percentage + bar only; diagnostic explanation on hover tooltip)
        pStat.hasUtilization && el('div', {
          class: 'hw-status-block',
          ...(reasonTip ? { title: reasonTip } : {})
        },
          el('div', { class: 'hw-status-top' },
            el('span', { class: 'muted mono', text: detailText }),
            el('span', { class: `mono tone-${pStat.tone}`, style: 'font-weight:800', text: `${pStat.utilizationPct}%` })
          ),
          progressMeter(pStat.barPct, pStat.tone)
        ),

        el('p', { class: 'xs muted hw-benefit', text: lang === 'uk' ? def.ukBenefit : def.enBenefit })
      ),
      el('div', { class: 'btn-row' },
        nextSpec
          ? el('button', {
              type: 'button',
              class: 'btn sm primary',
              disabled: availCash < cost,
              onClick: () => app.dispatch({ type: 'upgrade_part', hostId: host.id, partId }),
              text: t('panel.upgrades.upgradeBtn', { price: fmtMoney(cost) })
            })
          : el('span', { class: 'badge green', text: t('common.maxTier') }),
        curTier > 0 && el('button', {
          type: 'button',
          class: 'btn sm',
          onClick: () => app.confirmModal(
            t('panel.upgrades.sellTitle', { part: partName, tier: curTier }),
            t('panel.upgrades.sellMsg', { part: partName, cur: curLbl, prev: prevLbl, refund: fmtMoney(refund) }),
            () => app.dispatch({ type: 'downgrade_part', hostId: host.id, partId })
          ),
          text: t('panel.upgrades.sellBtn', { refund: fmtMoney(refund) })
        })
      )
    ));
  }
  wrap.appendChild(grid);

  // Fictional Supertechnology Lab (unlocked after 10 maxed hosts)
  if (state.research?.supertechUnlocked) {
    wrap.appendChild(el('hr', { class: 'divider' }));
    wrap.appendChild(el('div', { class: 'btn-row mb-1' },
      el('span', { class: 'badge pink', text: t('common.fictional') }),
      el('strong', { text: t('panel.upgrades.supertechTitle') })
    ));
    const stGrid = el('div', { class: 'cards-grid' });
    for (const tech of Object.values(SUPERTECHS)) {
      const lvl = state.research.supertechLevels?.[tech.id] || 0;
      const { moneyCents } = getSupertechUpgradeCost(tech.id, lvl, diff.costFactor);
      const missingPrereq = tech.prereq
        .filter((p) => (state.research.supertechLevels?.[p] || 0) < 1)
        .map((p) => lang === 'uk' ? (SUPERTECHS[p]?.ukName || p) : (SUPERTECHS[p]?.enName || p));

      stGrid.appendChild(el('div', { class: 'card compact pink-accent' },
        el('div', { class: 'card-header', style: 'margin-bottom:4px' },
          el('strong', { text: lang === 'uk' ? tech.ukName : tech.enName }),
          el('span', { class: 'badge pink', text: `Lv ${lvl}` })
        ),
        el('p', { class: 'xs muted', style: 'margin:2px 0 8px', text: lang === 'uk' ? tech.ukDesc : tech.enDesc }),
        el('button', {
          type: 'button',
          class: 'btn sm primary',
          disabled: availCash < moneyCents || missingPrereq.length > 0,
          onClick: () => app.dispatch({ type: 'research_supertech', techId: tech.id }),
          text: missingPrereq.length > 0
            ? t('panel.upgrades.needsPrereq', { req: missingPrereq.join(', ') })
            : t('panel.upgrades.unlockLv', { lv: lvl + 1, price: fmtMoney(moneyCents) })
        })
      ));
    }
    wrap.appendChild(stGrid);
  }

  // Optional Host Specs & Depreciated Host Sale
  const upkeep = getHostWeeklyUpkeepCents(host, state);
  const resale = getHostResaleValueCents(host, state.week, diff.costFactor);

  wrap.appendChild(el('details', { class: 'mt-2' },
    el('summary', { class: 'small', style: 'cursor:pointer;font-weight:700', text: t('panel.upgrades.techDetails') }),
    el('div', { class: 'card compact mt-1 xs mono' },
      el('div', {
        text: t('panel.upgrades.techSpecsLine', {
          name: host.name,
          ram: getHostRamCapacityGb(host),
          disk: getHostStorageCapacityGb(host, state),
          draw: getHostPowerDrawWatts(host),
          cap: getHostPowerCapacityWatts(host),
          cond: Math.round(host.condition),
          upkeep: fmtMoney(upkeep.totalCents)
        })
      }),
      state.hosts.length > 1 && el('div', { class: 'btn-row mt-1' },
        el('button', {
          type: 'button',
          class: 'btn sm danger',
          onClick: () => app.confirmModal(
            t('panel.upgrades.sellHostTitle', { name: host.name }),
            t('panel.upgrades.sellHostMsg', { resale: fmtMoney(resale) }),
            () => app.dispatch({ type: 'sell_host', hostId: host.id })
          ),
          text: t('panel.upgrades.sellHostBtn', { name: host.name, resale: fmtMoney(resale) })
        })
      )
    )
  ));

  return wrap;
}
