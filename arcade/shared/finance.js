/**
 * Exact integer-cent Financial Accounting & Weekly Cash-Flow Reconciliation (v0.3.0).
 *
 * Guarantees that the dashboard's Weekly Balance Change and interactive Financial Details
 * reconcile to the exact cent with `state.treasuryCents`:
 *
 *   previousBalanceCents + totalIncomeCents - totalExpensesCents === currentBalanceCents
 *   actualBalanceChangeCents === currentBalanceCents - previousBalanceCents
 */

import { clampMoneyCents, createEmptyPeriodLedger } from './state.js';

export function ensureLedger(state) {
  if (!state.ledger || typeof state.ledger !== 'object') {
    state.ledger = {
      periodStartBalanceCents: state.treasuryCents || 0,
      currentPeriod: createEmptyPeriodLedger(),
      cumulativeRevenueCents: 0,
      cumulativeExpensesCents: 0
    };
  }
  if (typeof state.ledger.periodStartBalanceCents !== 'number' || !Number.isInteger(state.ledger.periodStartBalanceCents)) {
    state.ledger.periodStartBalanceCents = state.treasuryCents || 0;
  }
  if (!state.ledger.currentPeriod || typeof state.ledger.currentPeriod !== 'object') {
    state.ledger.currentPeriod = createEmptyPeriodLedger();
  }
  const defaults = createEmptyPeriodLedger();
  for (const k of Object.keys(defaults)) {
    if (typeof state.ledger.currentPeriod[k] !== 'number' || !Number.isInteger(state.ledger.currentPeriod[k])) {
      state.ledger.currentPeriod[k] = 0;
    }
  }
  return state.ledger;
}

export function recordLedgerDelta(state, field, amountCents) {
  const amt = Math.round(Number(amountCents) || 0);
  if (amt === 0) return;
  const ledger = ensureLedger(state);
  if (!(field in ledger.currentPeriod)) return;
  ledger.currentPeriod[field] = clampMoneyCents(ledger.currentPeriod[field] + amt);
}

/**
 * Pure read-only reconciliation snapshot of the active weekly financial period.
 */
export function computeFinancialBreakdown(state, recurringBreakdown = null) {
  const ledger = state?.ledger || {};
  const p = { ...createEmptyPeriodLedger(), ...(ledger.currentPeriod || {}) };
  const previousBalanceCents = Number.isInteger(ledger.periodStartBalanceCents)
    ? ledger.periodStartBalanceCents
    : (state?.treasuryCents || 0);
  const currentBalanceCents = state?.treasuryCents || 0;
  const actualBalanceChangeCents = clampMoneyCents(currentBalanceCents - previousBalanceCents);

  const totalIncomeCents = clampMoneyCents(
    p.playerRevenueCents + p.hardwareSaleCents + p.eventIncomeCents
  );

  const totalExpensesCents = clampMoneyCents(
    p.hardwarePurchaseCents +
    p.modPurchaseCents +
    p.marketingSpendCents +
    p.staffHireUpgradeCents +
    p.salariesPaidCents +
    p.upkeepPaidCents +
    p.serviceScalingPaidCents +
    p.eventSpendCents +
    p.debtRepaidCents
  );

  const reconciledBalanceCents = clampMoneyCents(previousBalanceCents + totalIncomeCents - totalExpensesCents);
  const discrepancyCents = clampMoneyCents(currentBalanceCents - reconciledBalanceCents);
  const lastRep = state?.reports?.[state.reports.length - 1] || null;

  return {
    previousBalanceCents,
    currentBalanceCents,
    actualBalanceChangeCents,
    totalIncomeCents,
    totalExpensesCents,
    playerRevenueCents: p.playerRevenueCents,
    hardwareSaleCents: p.hardwareSaleCents,
    hardwarePurchaseCents: p.hardwarePurchaseCents,
    hardwareNetCents: clampMoneyCents(p.hardwareSaleCents - p.hardwarePurchaseCents),
    modPurchaseCents: p.modPurchaseCents,
    marketingSpendCents: p.marketingSpendCents,
    staffHireUpgradeCents: p.staffHireUpgradeCents,
    salariesPaidCents: p.salariesPaidCents,
    upkeepPaidCents: p.upkeepPaidCents,
    serviceScalingPaidCents: p.serviceScalingPaidCents,
    eventIncomeCents: p.eventIncomeCents,
    eventSpendCents: p.eventSpendCents,
    eventsNetCents: clampMoneyCents(p.eventIncomeCents - p.eventSpendCents),
    debtRepaidCents: p.debtRepaidCents,
    outstandingDebtCents: state?.liabilities?.arrearsCents || 0,
    lastCompletedOperatingProfitCents: lastRep ? (lastRep.operatingProfitCents ?? 0) : null,
    upcomingRecurringCents: recurringBreakdown ? recurringBreakdown.totalCents : null,
    reconcilesExact: discrepancyCents === 0,
    discrepancyCents
  };
}
