/**
 * Compact Weekly Report Modal + Final Challenge Results Screen (v0.3.0).
 * - Uses dynamic semantic status colors & exact reconciled Weekly Balance Change
 * - 100% localized EN / UK
 */

import { getPopularityStatus, getStabilityStatus, getBalanceChangeStatus } from '../../shared/status.js';
import { el } from '../dom.js';
import { t, plural, fmtMoney, fmtSignedMoney, fmtNum, getLang } from '../i18n.js';

function signed(n) {
  const v = Math.round(Number(n) || 0);
  return v > 0 ? `+${v}` : String(v);
}

export function buildWeeklyReportBody(report) {
  const lang = getLang();
  const highlights = lang === 'uk' ? (report.highlightsUk || report.highlightsEn || []) : (report.highlightsEn || []);
  const wrap = el('div', {});

  const cashDelta = report.actualBalanceChangeCents ?? (report.closingBalanceCents - report.openingBalanceCents);
  const cashStatus = getBalanceChangeStatus(cashDelta);
  const popStatus = getPopularityStatus(report.popularity);
  const stabStatus = getStabilityStatus(report.stability);
  const growthTone = report.netMemberGrowth > 0 ? 'good' : report.netMemberGrowth === 0 ? 'warn' : 'danger';

  wrap.appendChild(el('div', { class: 'kpi-grid' },
    tile(
      t('report.kpiGrowth'),
      signed(report.netMemberGrowth),
      t('report.kpiGrowthSub', { joined: report.totalArrivals, left: report.totalDepartures }),
      growthTone
    ),
    tile(
      t('report.kpiCashChange'),
      fmtSignedMoney(cashDelta),
      t('report.kpiCashChangeSub', { open: fmtMoney(report.openingBalanceCents), close: fmtMoney(report.closingBalanceCents) }),
      cashStatus.tone
    ),
    tile(
      t('report.kpiPop'),
      `${report.popularity}/100`,
      t('report.kpiThisWeek', { delta: signed(report.popularityDelta) }),
      popStatus.tone
    ),
    tile(
      t('report.kpiStab'),
      `${report.stability}%`,
      t('report.kpiThisWeek', { delta: `${signed(report.stabilityDelta)}%` }),
      stabStatus.tone
    ),
    tile(
      t('report.kpiScore'),
      `+${fmtNum(report.scoreDelta, 0)}`,
      t('report.kpiScoreTotal', { total: fmtNum(report.lifetimeScore, 0) }),
      'neutral'
    )
  ));

  // What Happened This Week
  wrap.appendChild(el('div', { class: 'card compact mb-2' },
    el('h3', { class: 'mb-1', text: t('report.highlights') }),
    highlights.length === 0
      ? el('p', { class: 'small muted', style: 'margin:0', text: t('report.calmWeek') })
      : el('ul', { class: 'small', style: 'margin:0;padding-left:18px' },
          ...highlights.map((h) => el('li', { class: 'mb-1', text: h }))
        )
  ));

  // Optional expandable technical & financial breakdown
  const burnoutSummary = Object.entries(report.burnoutBefore || {})
    .map(([id, b]) => `${id}: ${b}→${report.burnoutAfter?.[id] ?? b}`)
    .join(' | ');

  wrap.appendChild(el('details', {},
    el('summary', { class: 'small', style: 'cursor:pointer;font-weight:700', text: t('report.details') }),
    el('div', { class: 'table-wrap mt-1' },
      el('table', {},
        el('thead', {}, el('tr', {},
          el('th', { text: t('report.colWorld') }),
          el('th', { text: t('report.colMembers') }),
          el('th', { text: t('report.colPeak') }),
          el('th', { text: t('report.colTps') }),
          el('th', { text: t('report.colPing') }),
          el('th', { text: t('report.colRamDisk') })
        )),
        el('tbody', {}, ...(report.servers || []).map((s) =>
          el('tr', {},
            el('td', { text: s.name }),
            el('td', { class: 'mono', text: `${s.endMembers} (+${s.arrivals + s.returning}/−${s.departures})` }),
            el('td', { class: 'mono', text: String(s.onlinePeak) }),
            el('td', { class: 'mono', text: `${s.tpsAvg} (${s.msptAvg} ms)` }),
            el('td', { class: 'mono', text: `${s.pingAvg} ms` }),
            el('td', { class: 'mono', text: `${s.ramPeakGb} / ${s.diskUsedGb} GB` })
          )
        ))
      )
    ),
    el('div', { class: 'xs mono muted mt-1' },
      `${t('report.kpiOpProfit')}: ${fmtSignedMoney(report.operatingProfitCents)} (${t('report.kpiOpProfitSub', { rev: fmtMoney(report.totalRevenueCents), exp: fmtMoney(report.operatingExpensesCents) })})`
    ),
    el('div', { class: 'xs mono muted' },
      t('report.cashBurnoutLine', { open: fmtMoney(report.openingBalanceCents), close: fmtMoney(report.closingBalanceCents), burnout: burnoutSummary })
    )
  ));

  return wrap;
}

export function buildChallengeFinaleBody(app, summary, { readOnly = false } = {}) {
  const wrap = el('div', {});
  const diffLabel = t(`menu.diff.${summary.difficulty}`);

  wrap.appendChild(el('div', { class: 'banner good', style: 'text-align:center' },
    el('div', { class: 'small muted', text: t('challenge.subtitle', { dur: summary.durationWeeks, diff: diffLabel }) }),
    el('div', { style: 'font-size:2.3rem;font-weight:900;font-family:var(--font-mono);color:var(--green)', text: t('challenge.pts', { pts: fmtNum(summary.finalScore, 0) }) }),
    el('span', { class: 'badge pink', style: 'font-size:0.95rem', text: t('challenge.grade', { grade: summary.grade }) })
  ));

  if (readOnly) {
    wrap.appendChild(el('div', { class: 'banner info small mb-2', text: t('challenge.readOnlyNotice') }));
  }

  wrap.appendChild(el('div', { class: 'kpi-grid' },
    tile(t('challenge.avgPlayers'), fmtNum(summary.stats.avgActiveMembers, 1), t('challenge.finalPlayers', { n: summary.stats.finalActiveMembers }), 'good'),
    tile(t('challenge.peakOnline'), fmtNum(summary.stats.peakConcurrentOnline, 0), t('challenge.avgStab', { pct: summary.stats.avgStability }), getStabilityStatus(summary.stats.avgStability).tone),
    tile(t('challenge.avgPop'), `${summary.stats.avgPopularity}/100`, t('challenge.goodDecisions', { n: summary.stats.goodDecisions }), getPopularityStatus(summary.stats.avgPopularity).tone),
    tile(t('challenge.infra'), plural(summary.stats.hostsOwned, 'pl.host'), t('challenge.infraSub', { maxed: summary.stats.maxedHosts, cash: fmtMoney(summary.stats.finalTreasuryCents) }), 'neutral')
  ));

  wrap.appendChild(el('div', { class: 'card compact small mono mb-2' },
    el('div', { text: t('challenge.breakWeekly', { pts: fmtNum(summary.breakdown.historicalScore, 0) }) }),
    el('div', { text: t('challenge.breakGrowth', { pts: fmtNum(summary.breakdown.growthBonus, 0) }) }),
    el('div', { text: t('challenge.breakInfra', { pts: fmtNum(summary.breakdown.retainedInfraBonus, 0) }) }),
    el('div', { text: t('challenge.breakDec', { pts: fmtNum(summary.breakdown.decisionBonus + summary.breakdown.sustainabilityBonus, 0) }) }),
    el('div', { text: t('challenge.breakCash', { pts: fmtNum(summary.breakdown.cashBonus, 0) }) })
  ));

  wrap.appendChild(el('div', { class: 'btn-row' },
    !readOnly && el('button', {
      type: 'button',
      class: 'btn primary',
      onClick: () => { app.closeModal(); app.continueChallengeAsNewSandbox(); },
      text: t('challenge.continueSandbox')
    }),
    el('button', {
      type: 'button',
      class: 'btn pink',
      onClick: () => { app.closeModal(); app.returnToMenu('new'); },
      text: t('challenge.newChallenge')
    })
  ));

  return wrap;
}

function tile(label, val, sub, tone = 'neutral') {
  return el('div', { class: `kpi-card ${tone}` },
    el('div', { class: 'kpi-label', text: label }),
    el('div', { class: `kpi-val tone-${tone}`, text: val }),
    el('div', { class: 'kpi-sub', text: sub })
  );
}
