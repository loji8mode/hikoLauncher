/**
 * Interactive Infrastructure & Server Diagnostics Modal (v0.3.0 Section 2).
 *
 * Shows real simulation values (CPU, RAM, Storage, Network, Cooling, Power, Condition),
 * explains what is overloaded, why, which host/world is affected, gameplay impact,
 * and offers contextual direct navigation to exact hardware upgrades (with actual prices!) or worlds.
 */

import { HARDWARE_PARTS } from '../../shared/config.js';
import { computeDiagnostics } from '../../shared/diagnostics.js';
import { getUtilizationTone } from '../../shared/status.js';
import { el, progressMeter } from '../dom.js';
import { t, fmtMoney, getLang, localizeHardwareTierLabel } from '../i18n.js';

export function renderDiagnosticsPanel(app) {
  const state = app.state;
  const lang = getLang();
  const diag = computeDiagnostics(state);
  const wrap = el('div', {});

  // 1. Active Problems Section
  if (!diag.hasIssues) {
    wrap.appendChild(el('div', { class: 'banner good mb-2' },
      el('strong', { text: `✓ ${t('diag.allHealthy')}` })
    ));
  } else {
    wrap.appendChild(el('div', { class: 'btn-row mb-1', style: 'justify-content:space-between' },
      el('strong', { text: t('diag.activeCount', { count: diag.issues.length }) }),
      el('span', { class: `badge ${diag.hasCritical ? 'danger' : 'warn'}`, text: diag.hasCritical ? t('diag.sev.critical') : t('diag.sev.warn') })
    ));

    const issuesStack = el('div', { class: 'mb-2', style: 'display:flex;flex-direction:column;gap:8px' });
    for (const iss of diag.issues) {
      const rec = iss.recommendedAction;
      const partDef = rec?.partId ? HARDWARE_PARTS[rec.partId] : null;
      const partName = partDef ? (lang === 'uk' ? partDef.ukName : partDef.enName) : '';
      const buttons = [];

      if (rec?.targetPanel === 'upgrades') {
        if (rec.actionHint === 'repair') {
          buttons.push(el('button', {
            type: 'button',
            class: 'btn sm primary',
            onClick: () => {
              app.selectedHostId = rec.hostId;
              app.openGameplayPanel('upgrades');
            },
            text: t('diag.goRepair', { host: iss.hostName })
          }));
        } else if (rec.canUpgrade && partDef) {
          buttons.push(el('button', {
            type: 'button',
            class: 'btn sm primary',
            onClick: () => {
              app.selectedHostId = rec.hostId;
              app.openGameplayPanel('upgrades');
            },
            text: t('diag.goUpgrade', {
              part: partName,
              next: localizeHardwareTierLabel(rec.upgradeNextLabel),
              price: fmtMoney(rec.upgradePriceCents)
            })
          }));
        } else if (partDef) {
          buttons.push(el('span', { class: 'small muted', text: t('diag.maxedPartHint') }));
        }
      } else if (rec?.targetPanel === 'minecraft') {
        buttons.push(el('button', {
          type: 'button',
          class: 'btn sm primary',
          onClick: () => {
            app.selectedServerId = rec.serverId;
            app.mcPanelSub = rec.sub || 'worlds';
            app.openGameplayPanel('minecraft');
          },
          text: t('diag.goMinecraft', { server: iss.serverName || '' })
        }));
      } else if (rec?.targetPanel === 'finance') {
        buttons.push(el('button', {
          type: 'button',
          class: 'btn sm primary',
          onClick: () => app.openGameplayPanel('finance'),
          text: t('diag.goFinance')
        }));
      }

      if (iss.secondaryAction?.targetPanel === 'minecraft') {
        buttons.push(el('button', {
          type: 'button',
          class: 'btn sm pink',
          onClick: () => {
            app.selectedServerId = iss.secondaryAction.serverId;
            app.mcPanelSub = iss.secondaryAction.sub || 'mods';
            app.openGameplayPanel('minecraft');
          },
          text: iss.secondaryAction.sub === 'mods' ? t('diag.goMods') : t('diag.goMinecraft', { server: iss.serverName || '' })
        }));
      }

      issuesStack.appendChild(el('div', { class: `card compact ${iss.severity === 'critical' ? 'danger-accent' : 'warn-accent'}` },
        el('div', { class: 'card-header', style: 'margin-bottom:5px' },
          el('strong', { text: t(iss.titleKey, iss.vars) }),
          el('div', { class: 'btn-row' },
            el('span', { class: 'small mono', text: iss.metricText }),
            el('span', { class: `badge ${iss.severity === 'critical' ? 'danger' : 'warn'}`, text: t(`diag.sev.${iss.severity}`) })
          )
        ),
        el('div', { class: 'small' }, el('strong', { text: `${t('diag.why')} ` }), t(iss.whyKey, iss.vars)),
        el('div', { class: 'small muted' }, el('strong', { text: `${t('diag.impact')} ` }), t(iss.impactKey, iss.vars)),
        el('div', { class: 'small mt-1' }, el('strong', { text: `${t('diag.fix')} ` }), t(iss.fixKey, iss.vars)),
        buttons.length > 0 && el('div', { class: 'btn-row mt-1' }, ...buttons)
      ));
    }
    wrap.appendChild(issuesStack);
  }

  // 2. Real Per-Host Telemetry Meters
  wrap.appendChild(el('h3', { class: 'mb-1', text: t('diag.hostsTitle') }));
  const hostGrid = el('div', { class: 'cards-grid mb-2' });
  for (const hr of diag.hosts) {
    const condTone = hr.conditionPct < 50 ? 'danger' : hr.conditionPct < 75 ? 'warn' : 'good';
    hostGrid.appendChild(el('div', { class: 'card compact' },
      el('div', { class: 'card-header', style: 'margin-bottom:6px' },
        el('strong', { text: hr.hostName }),
        el('span', { class: `badge ${hr.status === 'running' ? condTone : 'danger'}`, text: `${t('stage.condition')}: ${hr.conditionPct}%` })
      ),
      el('div', { class: 'util-stack' },
        utilRow(t('stage.cpu'), hr.cpuExactPct ?? hr.cpuPct, `${hr.cpuPct}%`, hr.cpuPct, 'cpu'),
        utilRow(t('stage.ram'), hr.ramExactPct ?? hr.ramPct, `${hr.ramUsedGb}/${hr.ramCapGb}G`, hr.ramPct, 'ram'),
        utilRow(t('stage.storage'), hr.storageExactPct ?? hr.storagePct, `${hr.storageUsedGb}/${hr.storageCapGb}G`, hr.storagePct, 'storage'),
        utilRow(t('stage.network'), hr.networkExactPct ?? hr.networkPct, `${hr.maxPingMs}ms`, hr.networkPct, 'network'),
        utilRow(t('stage.power'), Math.min(100, hr.powerExactPct ?? hr.powerPct), `${hr.powerDrawW}/${hr.powerCapW}W`, hr.powerPct, 'power'),
        utilRow(t('stage.cooling'), Math.min(100, hr.coolingExactPct ?? hr.coolingPct), `${hr.coolingPct}%`, hr.coolingPct, 'cooling')
      )
    ));
  }
  wrap.appendChild(hostGrid);

  // 3. Per-Server Table
  wrap.appendChild(el('h3', { class: 'mb-1', text: t('diag.serversTitle') }));
  wrap.appendChild(el('div', { class: 'table-wrap' },
    el('table', {},
      el('thead', {}, el('tr', {},
        el('th', { text: t('report.colWorld') }),
        el('th', { text: t('stage.hostCardTitle') }),
        el('th', { text: t('report.colTps') }),
        el('th', { text: t('stage.ram') }),
        el('th', { text: t('report.colPing') }),
        el('th', { text: t('hud.stability') })
      )),
      el('tbody', {}, ...diag.servers.map((sr) => {
        const cpuTone = getUtilizationTone(sr.cpuPct);
        const ramTone = getUtilizationTone(sr.ramPct);
        const stabTone = sr.stabilityScore < 70 ? 'danger' : sr.stabilityScore < 90 ? 'warn' : 'good';
        return el('tr', {},
          el('td', { text: sr.serverName }),
          el('td', { class: 'small muted', text: sr.hostName }),
          el('td', { class: `mono tone-${cpuTone}`, text: `${sr.tpsAvg} (${sr.msptAvg}ms)` }),
          el('td', { class: `mono tone-${ramTone}`, text: `${sr.ramPeakGb}/${sr.allocatedRamGb} GB (${sr.ramPct}%)` }),
          el('td', { class: 'mono', text: `${sr.pingAvg} ms` }),
          el('td', { class: `mono tone-${stabTone}`, text: `${sr.stabilityScore}%` })
        );
      }))
    )
  ));

  return wrap;
}

function utilRow(label, barPct, valText, tonePct = barPct, metricId = '') {
  const tone = getUtilizationTone(tonePct);
  return el('div', { class: 'util-row', ...(metricId ? { 'data-metric': metricId } : {}) },
    el('span', { class: 'util-lbl', text: label }),
    progressMeter(Math.min(100, barPct), tone),
    el('span', { class: `util-val tone-${tone}`, text: valText })
  );
}
