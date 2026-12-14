/**
 * Interactive Weekly Financial Breakdown Modal (v0.3.0 Additional Requirement).
 *
 * Reconciles every cent of actual recorded cash flow against `state.treasuryCents`,
 * clearly separating actual cash flow from next-week forecast operating profit and debt.
 */

import { computeFinancialBreakdown } from '../../shared/finance.js';
import { computeRecurringCostBreakdown, forecast } from '../../shared/simulation.js';
import { getBalanceChangeStatus } from '../../shared/status.js';
import { el } from '../dom.js';
import { t, fmtMoney, fmtSignedMoney } from '../i18n.js';

export function renderFinancePanel(app) {
  const state = app.state;
  const recurring = computeRecurringCostBreakdown(state);
  const fin = computeFinancialBreakdown(state, recurring);
  const fc = forecast(state);
  const changeStatus = getBalanceChangeStatus(fin.actualBalanceChangeCents);

  const wrap = el('div', {});

  // Top Summary KPIs
  wrap.appendChild(el('div', { class: 'kpi-grid' },
    kpi(t('fin.prevBalance'), fmtMoney(fin.previousBalanceCents), 'neutral'),
    kpi(t('fin.totalIncome'), `+${fmtMoney(fin.totalIncomeCents)}`, fin.totalIncomeCents > 0 ? 'good' : 'neutral'),
    kpi(t('fin.totalExpenses'), `−${fmtMoney(fin.totalExpensesCents)}`, fin.totalExpensesCents > 0 ? 'danger' : 'neutral'),
    kpi(t('fin.currentBalance'), fmtMoney(fin.currentBalanceCents), fin.outstandingDebtCents > 0 ? 'danger' : 'good'),
    kpi(t('fin.actualChange'), fmtSignedMoney(fin.actualBalanceChangeCents), changeStatus.tone)
  ));

  // Two-column itemized Income & Expenses (exact actual transactions only!)
  wrap.appendChild(el('div', { class: 'two-col mb-2' },
    el('div', { class: 'card compact' },
      el('h3', { class: 'mb-1 tone-good', text: t('fin.incomeSection') }),
      finRow(t('fin.playerRevenue'), fin.playerRevenueCents, 'good'),
      finRow(t('fin.hardwareSales'), fin.hardwareSaleCents, 'good'),
      finRow(t('fin.eventIncome'), fin.eventIncomeCents, 'good'),
      finRow(t('fin.totalIncome'), fin.totalIncomeCents, 'good', true)
    ),
    el('div', { class: 'card compact' },
      el('h3', { class: 'mb-1 tone-danger', text: t('fin.expenseSection') }),
      finRow(t('fin.hardwarePurchases'), -fin.hardwarePurchaseCents, 'danger'),
      finRow(t('fin.modSetup'), -fin.modPurchaseCents, 'danger'),
      finRow(t('fin.marketing'), -fin.marketingSpendCents, 'danger'),
      finRow(t('fin.staffHiring'), -fin.staffHireUpgradeCents, 'danger'),
      finRow(t('fin.salaries'), -fin.salariesPaidCents, 'danger'),
      finRow(t('fin.upkeep'), -fin.upkeepPaidCents, 'danger'),
      finRow(t('fin.serviceScaling'), -fin.serviceScalingPaidCents, 'danger'),
      finRow(t('fin.eventSpend'), -fin.eventSpendCents, 'danger'),
      finRow(t('fin.debtRepaid'), -fin.debtRepaidCents, 'danger'),
      finRow(t('fin.totalExpenses'), -fin.totalExpensesCents, 'danger', true)
    )
  ));

  // Reconciliation Check + Net Category Totals
  wrap.appendChild(el('div', { class: 'card compact mb-2' },
    finRow(t('fin.hardwareNet'), fin.hardwareNetCents, fin.hardwareNetCents >= 0 ? 'good' : 'danger', false, true),
    finRow(t('fin.eventsNet'), fin.eventsNetCents, fin.eventsNetCents >= 0 ? 'good' : 'danger', false, true),
    el('div', { class: 'fin-row total' },
      el('span', { text: `${t('fin.prevBalance')} + ${t('fin.totalIncome')} − ${t('fin.totalExpenses')} = ${t('fin.currentBalance')}` }),
      el('span', {
        class: `mono ${fin.reconcilesExact ? 'tone-good' : 'tone-danger'}`,
        text: `${fmtMoney(fin.currentBalanceCents)} (${fin.reconcilesExact ? '✓' : '!'})`
      })
    ),
    fin.reconcilesExact && el('div', { class: 'xs tone-good mt-1', text: `✓ ${t('fin.reconciled')}` })
  ));

  // Separate Outlook & Debt Card (clearly distinguished from actual cash flow!)
  wrap.appendChild(el('div', { class: `card compact ${fin.outstandingDebtCents > 0 ? 'danger-accent' : ''}` },
    el('h3', { class: 'mb-1', text: t('fin.outlookSection') }),
    finRow(t('fin.upcomingBills'), -recurring.totalCents, 'warn', false, false),
    recurring.serviceScalingCents > 0 && finRow(`↳ ${t('fin.serviceScaling')}`, -recurring.serviceScalingCents, 'warn', false, false),
    finRow(
      t('fin.forecastProfit'),
      fc.projectedOperatingProfitCents,
      fc.projectedOperatingProfitCents > 0 ? 'good' : fc.projectedOperatingProfitCents === 0 ? 'warn' : 'danger',
      false,
      true
    ),
    fin.lastCompletedOperatingProfitCents !== null && finRow(
      t('fin.lastOpProfit'),
      fin.lastCompletedOperatingProfitCents,
      fin.lastCompletedOperatingProfitCents > 0 ? 'good' : fin.lastCompletedOperatingProfitCents === 0 ? 'warn' : 'danger',
      false,
      true
    ),
    finRow(
      t('fin.outstandingDebt'),
      fin.outstandingDebtCents,
      fin.outstandingDebtCents > 0 ? 'danger' : 'good',
      true,
      false
    )
  ));

  return wrap;
}

function kpi(label, val, tone) {
  return el('div', { class: `kpi-card ${tone}` },
    el('div', { class: 'kpi-label', text: label }),
    el('div', { class: `kpi-val tone-${tone}`, text: val })
  );
}

function finRow(label, cents, tone, isTotal = false, signed = false) {
  const valStr = signed
    ? fmtSignedMoney(cents)
    : cents === 0
      ? fmtMoney(0)
      : cents > 0
        ? (tone === 'danger' ? fmtMoney(cents) : `+${fmtMoney(cents)}`)
        : fmtMoney(cents);
  const effectiveTone = cents === 0 ? 'neutral' : tone;
  return el('div', { class: `fin-row ${isTotal ? 'total' : ''}` },
    el('span', { text: label }),
    el('span', { class: `mono tone-${effectiveTone}`, text: valStr })
  );
}
