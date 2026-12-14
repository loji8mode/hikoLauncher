/**
 * Safe DOM builder utilities — never uses innerHTML for untrusted/user strings.
 */

export function el(tag, attrs = {}, ...children) {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k === 'class' || k === 'className') node.className = v;
    else if (k === 'text') node.textContent = String(v);
    else if (k.startsWith('on') && typeof v === 'function') {
      node.addEventListener(k.slice(2).toLowerCase(), v);
    } else if (k === 'dataset' && typeof v === 'object') {
      for (const [dk, dv] of Object.entries(v)) node.dataset[dk] = String(dv);
    } else if (k === 'checked' || k === 'disabled' || k === 'selected' || k === 'open') {
      node[k] = Boolean(v);
    } else if (k === 'value') {
      node.value = String(v);
    } else {
      node.setAttribute(k, String(v));
    }
  }
  for (const child of children.flat()) {
    if (child === undefined || child === null || child === false) continue;
    if (typeof child === 'string' || typeof child === 'number') {
      node.appendChild(document.createTextNode(String(child)));
    } else {
      node.appendChild(child);
    }
  }
  return node;
}

export function clear(node) {
  while (node.firstChild) node.removeChild(node.firstChild);
  return node;
}

export function tierPips(current, max = 5) {
  const wrap = el('span', { class: 'tier-pips', 'aria-label': `Tier ${current} of ${max}` });
  for (let i = 1; i <= max; i++) {
    wrap.appendChild(el('span', { class: `tier-pip${i <= current ? ' filled' : ''}` }));
  }
  return wrap;
}

export function progressMeter(percent, tone = '') {
  const pct = Math.max(0, Math.min(100, Number(percent) || 0));
  return el('div', { class: 'meter', role: 'progressbar', 'aria-valuenow': Math.round(pct), 'aria-valuemin': 0, 'aria-valuemax': 100 },
    el('div', { class: `meter-fill ${tone}`, style: `width:${pct}%` })
  );
}
