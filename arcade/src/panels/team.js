/**
 * Panel 4: Compact 3-Role Team, Administrator Burnout & Co-op Coordination (v0.3.0 Section 5).
 *
 * - Removed redundant "Hire Fee: $X" line above the Hire button!
 * - Uses dynamic semantic burnout status colors (0-29 green, 30-59 amber, 60-100 red).
 * - Compact 3-column comparison layout with zero wasted vertical space; 100% localized EN/UK.
 */

import { DIFFICULTIES, STAFF_ROLES, getMediaTeamWeeklyCapacity } from '../../shared/config.js';
import { getAvailableCashCents } from '../../shared/state.js';
import { getEmployeeUpgradeCostCents, getEmployeeWeeklySalaryCents } from '../../shared/actions.js';
import { getBurnoutStatus } from '../../shared/status.js';
import { el, progressMeter, tierPips } from '../dom.js';
import { t, fmtMoney, getLang } from '../i18n.js';

export function renderTeamPanel(app) {
  const state = app.state;
  const lang = getLang();
  const diff = DIFFICULTIES[state.difficulty] || DIFFICULTIES.normal;
  const availCash = getAvailableCashCents(state);
  const totalPayroll = state.staff.reduce((a, s) => a + s.weeklySalaryCents, 0);
  const wrap = el('div', {});

  // 1. Admin Burnout & Weekly AP Summary
  const adminGrid = el('div', { class: 'cards-grid mb-2' });
  for (const a of state.admins) {
    const bStat = getBurnoutStatus(a.burnout);
    const roleLabel = a.role === 'both'
      ? t('panel.team.roleFounder')
      : a.role === 'infra'
        ? t('panel.team.roleInfra')
        : t('panel.team.roleCommunity');
    const displayName = (a.name === 'Founder' && lang === 'uk')
      ? roleLabel
      : (a.name === 'Tech Director' && lang === 'uk')
        ? roleLabel
        : (a.name === 'Community Director' && lang === 'uk')
          ? roleLabel
          : `${a.name} (${roleLabel})`;
    adminGrid.appendChild(el('div', { class: 'card compact' },
      el('div', { class: 'card-header', style: 'margin-bottom:5px' },
        el('strong', { text: displayName }),
        el('span', { class: `badge ${bStat.tone}`, text: `${t('hud.burnout')} ${a.burnout}/100 · ${t(bStat.labelKey)}` })
      ),
      progressMeter(a.burnout, bStat.tone),
      el('div', { class: 'xs muted mt-1 mono', text: t('panel.team.apLine', { cur: a.actionPoints, max: a.maxActionPoints, rec: diff.burnoutRecoveryPerWeek }) }),
      a.burnout >= 100 && el('div', { class: 'xs tone-danger mt-1', text: t('panel.team.burnoutLocked') })
    ));
  }
  wrap.appendChild(adminGrid);

  // 2. Co-op Shared Proposals (2-player mode only)
  if (state.admins.length === 2) {
    const me = app.getCurrentActorId();
    wrap.appendChild(el('div', { class: 'card compact mb-2' },
      el('div', { class: 'card-header', style: 'margin-bottom:6px' },
        el('strong', { text: t('panel.team.coopTitle', { count: state.pendingProposals.length }) }),
        el('button', { type: 'button', class: 'btn sm pink', onClick: () => app.dispatch({ type: 'swap_roles' }), text: t('panel.team.swapRoles') })
      ),
      state.pendingProposals.length === 0
        ? el('div', { class: 'xs muted', text: t('panel.team.noProposals') })
        : el('div', {}, ...state.pendingProposals.map((p) =>
            el('div', { class: 'banner warn btn-row', style: 'justify-content:space-between;margin-bottom:6px' },
              el('span', { class: 'small', text: `${p.proposerName}: ${p.action.type} (${fmtMoney(p.estCostCents)})` }),
              el('div', { class: 'btn-row' },
                p.proposerId === me
                  ? el('button', { type: 'button', class: 'btn sm', onClick: () => app.decideProposal(p.id, 'cancel'), text: t('common.cancel') })
                  : [
                      el('button', { type: 'button', class: 'btn sm primary', onClick: () => app.decideProposal(p.id, 'approve'), text: t('panel.team.approve') }),
                      el('button', { type: 'button', class: 'btn sm danger', onClick: () => app.decideProposal(p.id, 'reject'), text: t('panel.team.reject') })
                    ]
              )
            )
          ))
    ));
  }

  // 3. Three Streamlined Employee Roles — compact 3-column comparison, ZERO duplicate Hire Fee text!
  wrap.appendChild(el('div', { class: 'btn-row mb-1', style: 'justify-content:space-between' },
    el('strong', { text: t('panel.team.rolesHeading') }),
    el('span', { class: 'badge pink mono', text: t('panel.team.payroll', { amount: fmtMoney(totalPayroll) }) })
  ));

  const rolesGrid = el('div', { class: 'cards-grid three-col' });
  for (const role of Object.values(STAFF_ROLES)) {
    const roleName = lang === 'uk' ? role.ukName : role.enName;
    const hired = state.staff.find((s) => s.role === role.id);
    const hireFee = Math.round(role.hireCostCents * diff.costFactor);
    const lv1Salary = getEmployeeWeeklySalaryCents(role.id, 1, diff.salaryFactor);
    const upCost = hired && hired.level < role.maxLevel ? getEmployeeUpgradeCostCents(role.id, hired.level, diff.costFactor) : 0;
    const nextSal = hired && hired.level < role.maxLevel ? getEmployeeWeeklySalaryCents(role.id, hired.level + 1, diff.salaryFactor) : 0;
    const activeSalary = hired ? hired.weeklySalaryCents : lv1Salary;

    rolesGrid.appendChild(el('div', { class: `card compact ${hired ? 'pixel-accent' : ''}`, style: 'display:flex;flex-direction:column;justify-content:space-between;gap:6px' },
      el('div', {},
        el('div', { class: 'card-header', style: 'margin-bottom:4px' },
          el('strong', { text: roleName }),
          hired ? tierPips(hired.level, role.maxLevel) : el('span', { class: 'badge neutral', text: t('panel.team.notHired') })
        ),
        el('p', { class: 'xs muted', style: 'margin:0 0 6px', text: lang === 'uk' ? role.ukDesc : role.enDesc }),
        el('div', { class: 'xs mono' },
          hired
            ? `${t('common.level', { n: hired.level, max: role.maxLevel })} · ${t('panel.team.salaryLine', { salary: fmtMoney(activeSalary) })}`
            : t('panel.team.salaryLine', { salary: fmtMoney(activeSalary) })
        ),
        role.id === 'media_team' && el('div', { class: 'xs tone-good mt-1' },
          t('panel.team.mediaCapNote', { cap: getMediaTeamWeeklyCapacity(hired ? hired.level : 1) })
        )
      ),
      el('div', { class: 'btn-row mt-1' },
        !hired
          ? el('button', {
              type: 'button',
              class: 'btn sm primary',
              disabled: availCash < hireFee,
              onClick: () => app.dispatch({ type: 'hire_employee', role: role.id }),
              text: t('panel.team.hireBtn', { fee: fmtMoney(hireFee) })
            })
          : [
              hired.level < role.maxLevel
                ? el('button', {
                    type: 'button',
                    class: 'btn sm primary',
                    disabled: availCash < upCost,
                    onClick: () => app.dispatch({ type: 'upgrade_employee', role: role.id }),
                    text: t('panel.team.upgradeBtn', { lv: hired.level + 1, cost: fmtMoney(upCost), salary: fmtMoney(nextSal) })
                  })
                : el('span', { class: 'badge green', text: t('common.maxLv') }),
              el('button', {
                type: 'button',
                class: 'btn sm danger',
                onClick: () => app.confirmModal(
                  t('panel.team.dismissTitle', { role: roleName }),
                  t('panel.team.dismissMsg'),
                  () => app.dispatch({ type: 'dismiss_employee', role: role.id })
                ),
                text: t('common.dismiss')
              })
            ]
      )
    ));
  }
  wrap.appendChild(rolesGrid);
  return wrap;
}
