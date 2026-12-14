/**
 * Complete Localization Engine (EN / UK), Ukrainian Pluralization,
 * Locale-Aware Formatting, Mod Benefit Translation, and Action/Backend Error Localization.
 */

const cache = {};
let activeLang = 'en';
let activeDict = {};

export async function loadLocale(lang = 'en') {
  const safeLang = lang === 'uk' ? 'uk' : 'en';
  if (!cache[safeLang]) {
    const res = await fetch(`./data/locales/${safeLang}.json`);
    if (!res.ok) throw new Error(`Failed loading locale ${safeLang}`);
    cache[safeLang] = await res.json();
  }
  activeLang = safeLang;
  activeDict = cache[safeLang];
  document.documentElement.lang = safeLang;
  return activeDict;
}

export function getLang() {
  return activeLang;
}

export function t(key, vars = null) {
  let str = activeDict[key] ?? cache.en?.[key] ?? key;
  if (vars) {
    for (const [k, v] of Object.entries(vars)) {
      str = str.replaceAll(`{${k}}`, String(v));
    }
  }
  return str;
}

/**
 * Proper Ukrainian & English pluralization helper.
 * Keys expected in locale dictionary:
 * - EN: `${baseKey}.one`, `${baseKey}.other`
 * - UK: `${baseKey}.one` (1, 21), `${baseKey}.few` (2-4, 22-24), `${baseKey}.many` (0, 5-20, 25-30)
 */
export function plural(n, baseKey) {
  const abs = Math.abs(Math.trunc(Number(n) || 0));
  if (activeLang === 'uk') {
    const mod10 = abs % 10;
    const mod100 = abs % 100;
    let form = 'many';
    if (mod10 === 1 && mod100 !== 11) form = 'one';
    else if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) form = 'few';
    return t(`${baseKey}.${form}`, { n: fmtNum(abs, 0) });
  }
  return t(`${baseKey}.${abs === 1 ? 'one' : 'other'}`, { n: fmtNum(abs, 0) });
}

export function fmtMoney(cents) {
  const dollars = (Number(cents) || 0) / 100;
  const locale = activeLang === 'uk' ? 'uk-UA' : 'en-US';
  return new Intl.NumberFormat(locale, {
    style: 'currency',
    currency: 'USD',
    maximumFractionDigits: Math.abs(dollars) >= 100 ? 0 : 2
  }).format(dollars);
}

export function fmtSignedMoney(cents) {
  const val = Math.round(Number(cents) || 0);
  if (val > 0) return `+${fmtMoney(val)}`;
  return fmtMoney(val);
}

export function fmtNum(n, maxDecimals = 1) {
  const locale = activeLang === 'uk' ? 'uk-UA' : 'en-US';
  return new Intl.NumberFormat(locale, { maximumFractionDigits: maxDecimals }).format(Number(n) || 0);
}

export function fmtPct(n, maxDecimals = 0) {
  const locale = activeLang === 'uk' ? 'uk-UA' : 'en-US';
  return new Intl.NumberFormat(locale, {
    style: 'percent',
    maximumFractionDigits: maxDecimals
  }).format((Number(n) || 0) / 100);
}

/**
 * Translate action/backend error results cleanly into active language.
 */
export function localizeError(res) {
  if (!res) return t('err.invalidAction');
  if (res.errorCode && (activeDict[res.errorCode] || cache.en?.[res.errorCode])) {
    const vars = res.errorVars ? { ...res.errorVars } : null;
    if (vars && vars.roleEn && vars.roleUk && !vars.role) {
      vars.role = activeLang === 'uk' ? vars.roleUk : vars.roleEn;
    }
    return t(res.errorCode, vars);
  }
  return res.error || t('err.invalidAction');
}

/**
 * Translate locally-generated English mod benefit descriptions into natural Ukrainian
 * while preserving official mod names untouched.
 */
const MOD_BENEFIT_UK = {
  'Accelerates world terrain noise generation (simulated)': 'Прискорює генерацію ландшафту світу (симуляція)',
  'Balances entity activation & raises player capacity (simulated)': 'Балансує активацію сутностей і збільшує ліміт гравців (симуляція)',
  'Boosts high-player-count server stability (simulated)': 'Підвищує стабільність сервера при великому онлайні (симуляція)',
  'Botanical magic-tech puzzles & automation': 'Ботанічна магія, головоломки й автоматизація',
  'Cozy farming, cooking & community feasts': 'Затишне фермерство, кулінарія та спільні застілля',
  'Creature collecting, battles & multiplayer adventures': 'Колекціонування істот, битви та мультиплеєрні пригоди',
  'Cuts lag from complex redstone circuits & farms (simulated)': 'Зменшує лаги від складних редстоун-схем і ферм (симуляція)',
  'Cuts server memory pressure significantly (simulated)': 'Помітно зменшує споживання RAM сервера (симуляція)',
  'Deep high-tech machinery, reactors & logistics': 'Складні механізми, реактори та промислова логістика',
  'Dozens of lively wildlife creatures across biomes': 'Десятки нових диких тварин у різних біомах',
  'Improves network packet efficiency (simulated)': 'Покращує ефективність мережевих пакетів (симуляція)',
  'Improves packet compression & lowers ping spikes (simulated)': 'Покращує стиснення пакетів і зменшує стрибки пінгу (симуляція)',
  'Kinetic contraptions, trains & factory automation': 'Кінетичні механізми, потяги та автоматизація фабрик',
  'Lowers memory footprint & speeds up server loads (simulated)': 'Зменшує обсяг пам’яті та прискорює запуск сервера (симуляція)',
  'Over 85 dramatic overworld biomes & landscapes': 'Понад 85 мальовничих біомів і ландшафтів світу',
  'Parallelizes chunk processing using multi-core CPUs (simulated)': 'Розпаралелює обробку чанків на багатоядерних CPU (симуляція)',
  'Proximity voice chat for lively SMP communities': 'Голосовий чат за відстанню для жвавих SMP-спільнот',
  'Reduces game-logic CPU tick load (simulated)': 'Знижує навантаження CPU на тіки гри (симуляція)',
  'Reduces memory usage under load (simulated)': 'Зменшує споживання пам’яті під навантаженням (симуляція)',
  'Reduces server tick CPU overhead (simulated)': 'Знижує навантаження процесора на серверні тіки (симуляція)',
  'Rich biome variety, woods & decorative blocks': 'Різноманіття біомів, деревини та декоративних блоків',
  'Smooths world exploration & chunk generation spikes (simulated)': 'Згладжує стрибки навантаження при генерації чанків (симуляція)',
  'Speeds up block lighting updates during building & travel (simulated)': 'Прискорює оновлення освітлення під час будівництва й подорожей (симуляція)',
  'Speeds up chunk loading & exploration (simulated)': 'Прискорює завантаження чанків і дослідження світу (симуляція)'
};

const MOD_TOPIC_UK = {
  'building & cozy life': 'будівництво та затишний побут',
  'creatures & combat': 'істот і бойові механіки',
  'multiplayer & community': 'мультиплеєр і спільноту',
  'storage systems': 'системи зберігання',
  'travel & vehicles': 'подорожі та транспорт',
  'exploration & worldgen': 'дослідження та генерацію світу',
  'magic progression': 'магію та розвиток',
  'tech & automation': 'технології й автоматизацію',
  'gameplay mechanics': 'нові ігрові механіки'
};

export function localizeModBenefit(benefitText) {
  if (activeLang !== 'uk' || !benefitText) return benefitText || '';
  if (MOD_BENEFIT_UK[benefitText]) return MOD_BENEFIT_UK[benefitText];
  if (benefitText.startsWith('Adds ')) {
    let rest = benefitText.slice(5);
    for (const [enPart, ukPart] of Object.entries(MOD_TOPIC_UK)) {
      rest = rest.replaceAll(enPart, ukPart);
    }
    rest = rest.replaceAll(' & ', ', ');
    return `Додає ${rest}`;
  }
  return benefitText;
}

export function localizeHardwareTierLabel(label) {
  if (activeLang !== 'uk' || !label) return label || '';
  return String(label)
    .replace('Basic Air', 'Базове повітряне')
    .replace('Tower Air', 'Баштовий кулер')
    .replace('High Airflow', 'Потужний обдув')
    .replace('Liquid Loop', 'Рідинне (СРО)')
    .replace('Rack Liquid', 'Стійкове рідинне')
    .replace('Immersion', 'Імерсійне')
    .replace('None', 'Немає')
    .replace('Basic UPS', 'Базовий ДБЖ')
    .replace('Extended UPS', 'Посилений ДБЖ')
    .replace('Redundant UPS', 'Резервний ДБЖ')
    .replace('Backup Generator', 'Резервний генератор')
    .replace('Resilient Grid', 'Автономна енергомережа')
    .replace('Entry GPU', 'Початковий GPU')
    .replace('Midrange GPU', 'Середній GPU')
    .replace('High GPU', 'Потужний GPU')
    .replace('Server GPU', 'Серверний GPU')
    .replace('4x Accelerators', '4× Прискорювачі')
    .replace(' GB', ' ГБ')
    .replace(' TB', ' ТБ')
    .replace(' Mbps', ' Мбіт/с')
    .replace(' Gbps', ' Гбіт/с')
    .replace(' W', ' Вт');
}
