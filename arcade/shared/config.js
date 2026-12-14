/**
 * Versioned game ruleset and balance configuration for Hiko Server Tycoon v0.3.0.
 *
 * NOTE: All prices, performance figures, appeal weights, and scoring constants are
 * illustrative game simulation parameters — NOT real-world hardware benchmarks or market prices.
 */

export const SCHEMA_VERSION = 3;
export const RULESET_VERSION = '3.2.0';
export const DEFAULT_SEASON_ID = '2026-S5-v034';
export const DEFAULT_CATALOG_VERSION = '2026.12.14-modrinth-v3';
export const DAYS_PER_WEEK = 7;
export const EVENT_COOLDOWN_DAYS = 30;
export const CHALLENGE_DURATIONS = [104, 208];
export const MAX_HOSTS_FOR_SUPERTECH_GATE = 10;
export const MAX_SAFE_MONEY_CENTS = 9_000_000_000_000_00;

export const HARDWARE_DEPRECIATION = {
  maxFactor: 0.65,   // Maximum immediate resale value: 65% of actual paid purchase price
  weeklyDrop: 0.02,  // 2 percentage points per completed week of ownership
  minFactor: 0.25    // Minimum resale factor floor: 25%
};

export function getMediaTeamWeeklyCapacity(level) {
  const lvl = Math.max(0, Math.floor(Number(level) || 0));
  if (lvl <= 0) return 0;
  return 1 + lvl; // Lv1: 2, Lv2: 3, Lv3: 4, Lv4: 5, Lv5: 6 delegated productions per week
}

export const ACTION_POINTS = {
  soloBase: 5,
  duoBasePerAdmin: 3, // Balanced Duo: 3 AP each (6 combined across specialized roles), not double unrestricted Solo
  costs: {
    upgradePart: 1,
    buyHost: 1,
    researchSupertech: 1,
    createServer: 1,
    installModsBatch: 1,
    optimizeServer: 1,
    hireEmployee: 1,
    upgradeEmployee: 1,
    promotionCampaign: 1,
    personalMedia: 2,
    delegatedMedia: 0, // Automatic 0-AP Media Team production (bounded by weekly capacity)
    personalEvent: 3,
    delegatedEvent: 1
  }
};

export const DIFFICULTIES = {
  easy: {
    id: 'easy',
    startingCashCents: 260000, // $2,600
    startingRamTier: 1,        // 4 GB
    startingNetworkTier: 2,    // 100 Mbps
    initialMembers: 14,
    revenueFactor: 1.18,
    costFactor: 0.85,
    salaryFactor: 0.82,
    churnSensitivity: 0.72,
    incidentFactor: 0.58,
    competitionPressure: 0.75,
    burnoutGainFactor: 0.72,
    burnoutRecoveryPerWeek: 14,
    eventRiskBonus: 8
  },
  normal: {
    id: 'normal',
    startingCashCents: 120000, // $1,200
    startingRamTier: 0,        // 2 GB
    startingNetworkTier: 1,    // 50 Mbps
    initialMembers: 10,
    revenueFactor: 1.0,
    costFactor: 1.0,
    salaryFactor: 1.0,
    churnSensitivity: 1.0,
    incidentFactor: 1.0,
    competitionPressure: 1.0,
    burnoutGainFactor: 1.0,
    burnoutRecoveryPerWeek: 10,
    eventRiskBonus: 0
  },
  hard: {
    id: 'hard',
    startingCashCents: 65000,  // $650
    startingRamTier: 0,        // 2 GB
    startingNetworkTier: 0,    // 10 Mbps
    initialMembers: 7,
    revenueFactor: 0.86,
    costFactor: 1.14,
    salaryFactor: 1.18,
    churnSensitivity: 1.24,
    incidentFactor: 1.32,
    competitionPressure: 1.24,
    burnoutGainFactor: 1.22,
    burnoutRecoveryPerWeek: 6,
    eventRiskBonus: -7
  }
};

/**
 * Re-tuned hardware pricing & scaling for v0.2.0:
 * - Tier 1–2 affordable early (Weeks 1–10) for immediate satisfying progress
 * - Tier 4–5 and Hosts 5–10 require sustained growth so 26w/52w Challenges & Sandbox feel genuinely earned
 */
export const HARDWARE_PARTS = {
  cpu: {
    id: 'cpu',
    baseCostCents: 32000,
    tierMultiplier: 2.35,
    enName: 'Faster Processor',
    ukName: 'Швидший процесор',
    enBenefit: 'Lowers tick lag (MSPT) and keeps TPS smooth as player count grows.',
    ukBenefit: 'Знижує затримку тіків (MSPT) і тримає плавні 20 TPS при зростанні онлайну.',
    tiers: [
      { tier: 0, label: '2c / 1.0x', cores: 2, mainThread: 1.0, watts: 65, weeklyUpkeepCents: 800 },
      { tier: 1, label: '4c / 1.45x', cores: 4, mainThread: 1.45, watts: 95, weeklyUpkeepCents: 1300 },
      { tier: 2, label: '8c / 2.05x', cores: 8, mainThread: 2.05, watts: 140, weeklyUpkeepCents: 2200 },
      { tier: 3, label: '16c / 2.85x', cores: 16, mainThread: 2.85, watts: 220, weeklyUpkeepCents: 3800 },
      { tier: 4, label: '32c / 3.6x', cores: 32, mainThread: 3.6, watts: 340, weeklyUpkeepCents: 6500 },
      { tier: 5, label: '128c / 4.6x', cores: 128, mainThread: 4.6, watts: 580, weeklyUpkeepCents: 11500 }
    ]
  },
  ram: {
    id: 'ram',
    baseCostCents: 22000,
    tierMultiplier: 2.30,
    enName: 'More Memory (RAM)',
    ukName: 'Більше пам’яті (RAM)',
    enBenefit: 'Reduces memory pressure, supports more mods & raises player/world capacity.',
    ukBenefit: 'Зменшує навантаження на пам’ять, підтримує більше модів і додаткових серверів.',
    tiers: [
      { tier: 0, label: '2 GB', gb: 2, watts: 10, weeklyUpkeepCents: 200 },
      { tier: 1, label: '4 GB', gb: 4, watts: 15, weeklyUpkeepCents: 400 },
      { tier: 2, label: '8 GB', gb: 8, watts: 22, weeklyUpkeepCents: 750 },
      { tier: 3, label: '32 GB', gb: 32, watts: 40, weeklyUpkeepCents: 1600 },
      { tier: 4, label: '256 GB', gb: 256, watts: 85, weeklyUpkeepCents: 3600 },
      { tier: 5, label: '2048 GB', gb: 2048, watts: 160, weeklyUpkeepCents: 7500 }
    ]
  },
  storage: {
    id: 'storage',
    baseCostCents: 16000,
    tierMultiplier: 2.25,
    enName: 'Faster Storage',
    ukName: 'Швидший накопичувач',
    enBenefit: 'Expands world/backup space and cuts chunk-saving pauses.',
    ukBenefit: 'Додає місце для світів та бекапів і прискорює збереження чанків.',
    tiers: [
      { tier: 0, label: '20 GB HDD', gb: 20, ioSpeed: 1.0, mediaType: 'HDD', watts: 12, weeklyUpkeepCents: 200 },
      { tier: 1, label: '100 GB HDD', gb: 100, ioSpeed: 1.25, mediaType: 'HDD', watts: 16, weeklyUpkeepCents: 450 },
      { tier: 2, label: '500 GB SSD', gb: 500, ioSpeed: 2.5, mediaType: 'SATA SSD', watts: 14, weeklyUpkeepCents: 900 },
      { tier: 3, label: '2 TB NVMe', gb: 2000, ioSpeed: 5.0, mediaType: 'NVMe', watts: 20, weeklyUpkeepCents: 1800 },
      { tier: 4, label: '20 TB NVMe', gb: 20000, ioSpeed: 7.5, mediaType: 'NVMe', watts: 45, weeklyUpkeepCents: 4000 },
      { tier: 5, label: '100 TB NVMe', gb: 100000, ioSpeed: 10.0, mediaType: 'NVMe', watts: 90, weeklyUpkeepCents: 8000 }
    ]
  },
  network: {
    id: 'network',
    baseCostCents: 18000,
    tierMultiplier: 2.25,
    enName: 'Better Internet Link',
    ukName: 'Швидший інтернет-канал',
    enBenefit: 'Lowers player ping and prevents evening congestion spikes.',
    ukBenefit: 'Знижує пінг гравців і прибирає мережеві затримки ввечері.',
    tiers: [
      { tier: 0, label: '10 Mbps', mbps: 10, basePingMs: 65, watts: 10, weeklyUpkeepCents: 1200 },
      { tier: 1, label: '50 Mbps', mbps: 50, basePingMs: 48, watts: 12, weeklyUpkeepCents: 2000 },
      { tier: 2, label: '100 Mbps', mbps: 100, basePingMs: 38, watts: 15, weeklyUpkeepCents: 3200 },
      { tier: 3, label: '1 Gbps', mbps: 1000, basePingMs: 26, watts: 25, weeklyUpkeepCents: 6000 },
      { tier: 4, label: '10 Gbps', mbps: 10000, basePingMs: 18, watts: 50, weeklyUpkeepCents: 12000 },
      { tier: 5, label: '100 Gbps', mbps: 100000, basePingMs: 12, watts: 110, weeklyUpkeepCents: 24000 }
    ]
  },
  cooling: {
    id: 'cooling',
    baseCostCents: 16000,
    tierMultiplier: 2.20,
    enName: 'Improved Cooling',
    ukName: 'Краще охолодження',
    enBenefit: 'Prevents thermal throttling and slows hardware wear under heavy load.',
    ukBenefit: 'Запобігає перегріву й сповільнює знос обладнання під навантаженням.',
    tiers: [
      { tier: 0, label: 'Basic Air', thermalWatts: 220, watts: 15, weeklyUpkeepCents: 200 },
      { tier: 1, label: 'Tower Air', thermalWatts: 380, watts: 25, weeklyUpkeepCents: 450 },
      { tier: 2, label: 'High Airflow', thermalWatts: 620, watts: 45, weeklyUpkeepCents: 900 },
      { tier: 3, label: 'Liquid Loop', thermalWatts: 1020, watts: 70, weeklyUpkeepCents: 1800 },
      { tier: 4, label: 'Rack Liquid', thermalWatts: 1700, watts: 120, weeklyUpkeepCents: 3600 },
      { tier: 5, label: 'Immersion', thermalWatts: 2900, watts: 180, weeklyUpkeepCents: 7000 }
    ]
  },
  power: {
    id: 'power',
    baseCostCents: 14000,
    tierMultiplier: 2.15,
    enName: 'Stronger Power Supply',
    ukName: 'Потужніше живлення (PSU)',
    enBenefit: 'Supplies headroom for high-tier CPUs, RAM, and accelerators.',
    ukBenefit: 'Забезпечує запас потужності для топових CPU, RAM та прискорювачів.',
    tiers: [
      { tier: 0, label: '350 W', capacityWatts: 350, weeklyUpkeepCents: 300 },
      { tier: 1, label: '550 W', capacityWatts: 550, weeklyUpkeepCents: 550 },
      { tier: 2, label: '850 W', capacityWatts: 850, weeklyUpkeepCents: 950 },
      { tier: 3, label: '1300 W', capacityWatts: 1300, weeklyUpkeepCents: 1700 },
      { tier: 4, label: '2100 W', capacityWatts: 2100, weeklyUpkeepCents: 3000 },
      { tier: 5, label: '3200 W', capacityWatts: 3200, weeklyUpkeepCents: 5000 }
    ]
  },
  ups: {
    id: 'ups',
    baseCostCents: 16000,
    tierMultiplier: 2.15,
    enName: 'Backup Power (Reliability)',
    ukName: 'Резервне живлення (UPS)',
    enBenefit: 'Protects server uptime during neighborhood power outages.',
    ukBenefit: 'Захищає аптайм серверів під час відключень світла.',
    tiers: [
      { tier: 0, label: 'None', outageMitigation: 0.0, weeklyUpkeepCents: 0 },
      { tier: 1, label: 'Basic UPS', outageMitigation: 0.32, weeklyUpkeepCents: 300 },
      { tier: 2, label: 'Extended UPS', outageMitigation: 0.55, weeklyUpkeepCents: 650 },
      { tier: 3, label: 'Redundant UPS', outageMitigation: 0.74, weeklyUpkeepCents: 1200 },
      { tier: 4, label: 'Backup Generator', outageMitigation: 0.88, weeklyUpkeepCents: 2500 },
      { tier: 5, label: 'Resilient Grid', outageMitigation: 0.96, weeklyUpkeepCents: 4800 }
    ]
  },
  gpu: {
    id: 'gpu',
    baseCostCents: 20000,
    tierMultiplier: 2.20,
    enName: 'Media & Map Accelerator (GPU)',
    ukName: 'Прискорювач медіа і мап (GPU)',
    enBenefit: 'Boosts video/media quality & map rendering (does NOT directly boost Vanilla TPS).',
    ukBenefit: 'Покращує якість медіа та рендер мап (НЕ підвищує Vanilla TPS напряму).',
    tiers: [
      { tier: 0, label: 'iGPU', auxScore: 1.0, watts: 15, weeklyUpkeepCents: 150 },
      { tier: 1, label: 'Entry GPU', auxScore: 2.0, watts: 75, weeklyUpkeepCents: 550 },
      { tier: 2, label: 'Midrange GPU', auxScore: 3.5, watts: 150, weeklyUpkeepCents: 1200 },
      { tier: 3, label: 'High GPU', auxScore: 6.0, watts: 240, weeklyUpkeepCents: 2400 },
      { tier: 4, label: 'Server GPU', auxScore: 10.0, watts: 340, weeklyUpkeepCents: 4200 },
      { tier: 5, label: '4x Accelerators', auxScore: 18.0, watts: 620, weeklyUpkeepCents: 8200 }
    ]
  }
};

export const REQUIRED_PART_IDS = ['cpu', 'ram', 'storage', 'network', 'cooling', 'power', 'ups', 'gpu'];
export const MAX_PART_TIER = 5;

export function getPartUpgradeCostCents(partId, targetTier, costFactor = 1.0) {
  const part = HARDWARE_PARTS[partId];
  if (!part || targetTier <= 0 || targetTier > MAX_PART_TIER) return 0;
  const raw = part.baseCostCents * Math.pow(part.tierMultiplier, targetTier - 1);
  return Math.round((raw * costFactor) / 100) * 100;
}

export function getNewHostCostCents(existingHostCount, costFactor = 1.0) {
  // Meaningful scaling: Host #2 ~$4,500, Host #5 ~$15k, Host #10 ~$75k
  const factor = existingHostCount < 10
    ? Math.pow(1.42, existingHostCount - 1)
    : Math.pow(1.42, 9) * (1 + (existingHostCount - 10) * 0.25);
  return Math.round((450000 * factor * costFactor) / 100) * 100;
}

export const HOST_BASE_WEEKLY_UPKEEP_CENTS = {
  electricityBase: 2200,
  maintenanceBase: 1600,
  idleRatio: 0.35
};

/**
 * Fictional late-game supertechnologies unlocked after 10 simultaneously maxed hosts.
 */
export const SUPERTECHS = {
  quantum_core: {
    id: 'quantum_core',
    isFictional: true,
    prereq: [],
    baseCostCents: 12000000, // $120,000
    weeklyUpkeepCents: 65000,
    costScale: 1.75,
    enName: 'Quantum Tick Core',
    ukName: 'Квантове ядро тіків',
    enDesc: 'Fictional accelerator: massively multiplies main-thread simulation capacity.',
    ukDesc: 'Вигаданий прискорювач: кратно збільшує пропускну здатність головного потоку.'
  },
  neural_admin: {
    id: 'neural_admin',
    isFictional: true,
    prereq: [],
    baseCostCents: 9500000,
    weeklyUpkeepCents: 48000,
    costScale: 1.7,
    enName: 'Neural Ops Core',
    ukName: 'Нейро-адміністратор',
    enDesc: 'Fictional assistant: supercharges employee automation & trims burnout.',
    ukDesc: 'Вигаданий асистент: підсилює автоматизацію команди й зменшує вигорання.'
  },
  cryo_cooling: {
    id: 'cryo_cooling',
    isFictional: true,
    prereq: [],
    baseCostCents: 8500000,
    weeklyUpkeepCents: 42000,
    costScale: 1.65,
    enName: 'Cryogenic Cooling Loop',
    ukName: 'Кріогенне охолодження',
    enDesc: 'Fictional cryo loop: nearly eliminates heat wear and thermal faults.',
    ukDesc: 'Вигаданий кріоконтур: майже прибирає тепловий знос і перегріви.'
  },
  photon_network: {
    id: 'photon_network',
    isFictional: true,
    prereq: ['cryo_cooling'],
    baseCostCents: 11000000,
    weeklyUpkeepCents: 55000,
    costScale: 1.7,
    enName: 'Photonic Fiber Mesh',
    ukName: 'Фотонна мережа',
    enDesc: 'Fictional optical mesh: multiplies local bandwidth & eliminates congestion.',
    ukDesc: 'Вигадана оптика: кратно збільшує канал зв’язку й прибирає затори.'
  },
  dimensional_storage: {
    id: 'dimensional_storage',
    isFictional: true,
    prereq: ['quantum_core'],
    baseCostCents: 14000000,
    weeklyUpkeepCents: 62000,
    costScale: 1.72,
    enName: 'Dimensional World Vault',
    ukName: 'Просторова пам’ять світів',
    enDesc: 'Fictional vault: scales disk capacity & speeds up backups dramatically.',
    ukDesc: 'Вигадане сховище: масштабує простір для світів і миттєві бекапи.'
  },
  fusion_reactor: {
    id: 'fusion_reactor',
    isFictional: true,
    prereq: ['cryo_cooling'],
    baseCostCents: 16000000,
    weeklyUpkeepCents: 50000,
    costScale: 1.75,
    enName: 'Micro-Fusion Generator',
    ukName: 'Мікро-термоядерний реактор',
    enDesc: 'Fictional clean power: slashes electricity bills & grid blackout risk.',
    ukDesc: 'Вигаданий реактор: різко знижує рахунки за світло й ризик блекаутів.'
  },
  orbital_datacenter: {
    id: 'orbital_datacenter',
    isFictional: true,
    prereq: ['fusion_reactor', 'photon_network'],
    baseCostCents: 24000000,
    weeklyUpkeepCents: 115000,
    costScale: 1.8,
    enName: 'Orbital Data Center',
    ukName: 'Орбітальний дата-центр',
    enDesc: 'Fictional orbital hosting site with endless expansion slots (+propagation ping).',
    ukDesc: 'Вигаданий орбітальний майданчик для нескінченного розширення (+пінг орбіти).'
  }
};

export const GAME_VERSIONS = ['1.20.1', '1.21.1', '1.21.4', '26.3', '26.4'];

export const SERVER_LOADERS = {
  vanilla:  { id: 'vanilla',  label: 'Vanilla',  acceptsMods: false, acceptsPlugins: false, baseCpuOverhead: 0,    baseRamOverheadGb: 0 },
  fabric:   { id: 'fabric',   label: 'Fabric',   acceptsMods: true,  acceptsPlugins: false, baseCpuOverhead: 0.5,  baseRamOverheadGb: 0.12 },
  forge:    { id: 'forge',    label: 'Forge',    acceptsMods: true,  acceptsPlugins: false, baseCpuOverhead: 1.2,  baseRamOverheadGb: 0.22 },
  neoforge: { id: 'neoforge', label: 'NeoForge', acceptsMods: true,  acceptsPlugins: false, baseCpuOverhead: 0.9,  baseRamOverheadGb: 0.18 }
};

export const SERVER_STYLES = {
  smp:       { id: 'smp',       en: 'Vanilla Survival', uk: 'Класичне виживання', cohortFit: { builders: 1.0, explorers: 0.95, engineers: 0.85, fighters: 0.65, casual: 1.05, social: 1.15, veterans: 0.9, speedrunners: 0.45 } },
  modded:    { id: 'modded',    en: 'Modded Survival',  uk: 'Модове виживання',   cohortFit: { builders: 0.9, explorers: 1.2, engineers: 1.25, fighters: 0.85, casual: 0.8, social: 0.9, veterans: 1.1, speedrunners: 0.5 } },
  tech:      { id: 'tech',      en: 'Technology',       uk: 'Технології',         cohortFit: { builders: 0.8, explorers: 0.65, engineers: 1.45, fighters: 0.5, casual: 0.5, social: 0.7, veterans: 1.2, speedrunners: 0.5 } },
  adventure: { id: 'adventure', en: 'Adventure',        uk: 'Пригоди',            cohortFit: { builders: 0.65, explorers: 1.4, engineers: 0.6, fighters: 1.1, casual: 0.85, social: 0.85, veterans: 0.85, speedrunners: 0.9 } },
  rpg:       { id: 'rpg',       en: 'RPG & Quests',     uk: 'RPG та квести',      cohortFit: { builders: 0.7, explorers: 1.25, engineers: 0.55, fighters: 1.25, casual: 0.85, social: 1.1, veterans: 1.05, speedrunners: 0.6 } },
  hardcore:  { id: 'hardcore',  en: 'Hardcore',         uk: 'Хардкор',            cohortFit: { builders: 0.5, explorers: 0.95, engineers: 0.7, fighters: 1.2, casual: 0.3, social: 0.65, veterans: 1.4, speedrunners: 1.2 } },
  creative:  { id: 'creative',  en: 'Creative',         uk: 'Креатив',            cohortFit: { builders: 1.4, explorers: 0.45, engineers: 0.7, fighters: 0.15, casual: 1.0, social: 0.95, veterans: 0.6, speedrunners: 0.15 } },
  minigames: { id: 'minigames', en: 'Mini-Games',       uk: 'Міні-ігри',          cohortFit: { builders: 0.45, explorers: 0.55, engineers: 0.45, fighters: 1.35, casual: 1.25, social: 1.25, veterans: 0.75, speedrunners: 1.05 } }
};

export const COHORT_IDS = ['builders', 'explorers', 'engineers', 'fighters', 'casual', 'social', 'veterans', 'speedrunners'];

export const COHORT_PROFILES = {
  builders:     { id: 'builders',     tpsWeight: 0.8,  pingWeight: 0.4,  viewDistPref: 10, explorationRate: 0.25, farmRate: 0.4 },
  explorers:    { id: 'explorers',    tpsWeight: 0.85, pingWeight: 0.6,  viewDistPref: 12, explorationRate: 1.4,  farmRate: 0.3 },
  engineers:    { id: 'engineers',    tpsWeight: 1.3,  pingWeight: 0.5,  viewDistPref: 8,  explorationRate: 0.35, farmRate: 1.5 },
  fighters:     { id: 'fighters',     tpsWeight: 1.25, pingWeight: 1.4,  viewDistPref: 8,  explorationRate: 0.55, farmRate: 0.3 },
  casual:       { id: 'casual',       tpsWeight: 0.7,  pingWeight: 0.6,  viewDistPref: 8,  explorationRate: 0.5,  farmRate: 0.25 },
  social:       { id: 'social',       tpsWeight: 0.75, pingWeight: 0.65, viewDistPref: 8,  explorationRate: 0.4,  farmRate: 0.3 },
  veterans:     { id: 'veterans',     tpsWeight: 1.2,  pingWeight: 0.9,  viewDistPref: 10, explorationRate: 0.7,  farmRate: 0.95 },
  speedrunners: { id: 'speedrunners', tpsWeight: 1.15, pingWeight: 1.1,  viewDistPref: 10, explorationRate: 1.2,  farmRate: 0.5 }
};

/**
 * Unified Promotion Panel options (v0.2.0 Section 11):
 * Combines free outreach, paid ads, YouTube, TikTok/Shorts, collaborations & major campaigns.
 */
export const PROMOTION_OPTIONS = {
  community_promo: {
    id: 'community_promo',
    kind: 'campaign',
    costCents: 0,
    durationWeeks: 1,
    apCost: 1,
    burnoutCost: 8,
    reachBase: 26,
    retentionWeight: 0.45,
    viralChance: 0.02,
    canDelegate: false,
    enName: 'Free Community Promo',
    ukName: 'Безкоштовне просування',
    enDesc: 'Post updates on forums & Discord servers personally.',
    ukDesc: 'Особисті пости на форумах і в Discord-спільнотах.'
  },
  paid_ads: {
    id: 'paid_ads',
    kind: 'campaign',
    costCents: 11000,
    durationWeeks: 2,
    apCost: 1,
    burnoutCost: 0,
    reachBase: 76,
    retentionWeight: 0.35,
    viralChance: 0.01,
    canDelegate: false,
    enName: 'Paid Advertising',
    ukName: 'Платна реклама',
    enDesc: '2-week server-list & social banner boost.',
    ukDesc: '2 тижні просування в моніторингах та соцмережах.'
  },
  tiktok_short: {
    id: 'tiktok_short',
    kind: 'media',
    format: 'tiktok',
    costCents: 0,
    durationWeeks: 1,
    apCost: 2,
    delegatedApCost: 0,
    burnoutCost: 9,
    reachBase: 68,
    retentionWeight: 0.32,
    viralChance: 0.09,
    canDelegate: true,
    enName: 'TikTok / Shorts Clip',
    ukName: 'Відео TikTok / Shorts',
    enDesc: 'Fast viral upside! Handled automatically by Media Team (0 AP) when hired.',
    ukDesc: 'Високий шанс вірусності! Медіакоманда виконує автоматично (0 AP).'
  },
  youtube_video: {
    id: 'youtube_video',
    kind: 'media',
    format: 'youtube',
    costCents: 5000,
    durationWeeks: 1,
    apCost: 2,
    delegatedApCost: 0,
    burnoutCost: 14,
    reachBase: 92,
    retentionWeight: 0.80,
    viralChance: 0.06,
    canDelegate: true,
    enName: 'YouTube Video',
    ukName: 'YouTube-відео',
    enDesc: 'Deeper showcase attracting loyal players. Handled by Media Team (0 AP) when hired.',
    ukDesc: 'Глибокий огляд для лояльних гравців. Медіакоманда виконує автоматично (0 AP).'
  },
  creator_collab: {
    id: 'creator_collab',
    kind: 'campaign',
    costCents: 32000,
    durationWeeks: 1,
    apCost: 1,
    burnoutCost: 0,
    reachBase: 165,
    retentionWeight: 0.58,
    viralChance: 0.07,
    canDelegate: false,
    enName: 'Creator Collaboration',
    ukName: 'Колаборація з креатором',
    enDesc: 'Invite a popular streamer/YouTuber for a featured episode.',
    ukDesc: 'Запросити відомого креатора на спільний випуск.'
  },
  major_campaign: {
    id: 'major_campaign',
    kind: 'campaign',
    costCents: 72000,
    durationWeeks: 3,
    apCost: 1,
    burnoutCost: 0,
    reachBase: 340,
    retentionWeight: 0.50,
    viralChance: 0.05,
    canDelegate: false,
    enName: 'Major Promo Campaign',
    ukName: 'Велика промо-кампанія',
    enDesc: '3-week multi-channel push across directories & creators.',
    ukDesc: '3-тижнева масштабна кампанія по всіх каналах.'
  }
};

/**
 * Simplified 3-Role Employee System (v0.2.0 Section 12).
 * Each role can be hired and upgraded from Lv 1 to Lv 5.
 */
export const STAFF_ROLES = {
  technician: {
    id: 'technician',
    dept: 'infra',
    weeklySalaryCents: 14000, // $140/wk Lv1
    hireCostCents: 15000,
    maxLevel: 5,
    enName: 'Technician',
    ukName: 'Технік',
    enDesc: 'Auto-repairs hardware wear, reduces lag/outages, and keeps servers stable.',
    ukDesc: 'Автоматично обслуговує залізо, знижує лаги й аварії та тримає стабільність.'
  },
  media_team: {
    id: 'media_team',
    dept: 'community',
    weeklySalaryCents: 16000, // $160/wk Lv1
    hireCostCents: 16000,
    maxLevel: 5,
    enName: 'Media Team',
    ukName: 'Медіакоманда',
    enDesc: 'Takes over TikTok & YouTube (0 AP, 0 burnout) and publishes weekly videos automatically.',
    ukDesc: 'Бере на себе TikTok і YouTube (0 AP, 0 вигорання) та автоматично випускає відео щотижня.'
  },
  moderator: {
    id: 'moderator',
    dept: 'community',
    weeklySalaryCents: 11000, // $110/wk Lv1
    hireCostCents: 12000,
    maxLevel: 5,
    enName: 'Moderator',
    ukName: 'Модератор',
    enDesc: 'Protects player satisfaction, reduces churn, and boosts community events.',
    ukDesc: 'Підтримує задоволеність, знижує відтік гравців і підсилює івенти.'
  }
};

export const CUSTOM_EVENT_PRESETS = [
  { id: 'building',    en: 'Building Competition',   uk: 'Конкурс будівництва',     descEn: 'Themed castle & town build-off with player voting and trophies.', descUk: 'Тематичний конкурс замків і міст із голосуванням і трофеями.' },
  { id: 'pvp',         en: 'PvP Tournament',         uk: 'PvP-турнір',              descEn: 'Friendly arena bracket duel tournament with cosmetic medals.', descUk: 'Дружній турнір на арені з косметичними медалями.' },
  { id: 'exploration', en: 'Treasure Hunt',          uk: 'Пошук скарбів',           descEn: 'Clue-driven world expedition to uncover hidden chests and prizes.', descUk: 'Експедиція з підказками для пошуку прихованих скарбів.' },
  { id: 'boss',        en: 'Community Boss Fight',   uk: 'Спільний бій із босом',   descEn: 'Cooperative raid challenge uniting the whole server.', descUk: 'Кооперативний рейд, що об’єднує весь сервер.' },
  { id: 'survival',    en: 'Survival Challenge',     uk: 'Виклик на виживання',     descEn: 'Weekend survival trial with group goals and spotlight rewards.', descUk: 'Вікендний челендж на виживання зі спільними цілями.' },
  { id: 'opening',     en: 'Opening Celebration',    uk: 'Святкове відкриття',      descEn: 'Fireworks festival, welcome games, and community photo night.', descUk: 'Фестиваль із феєрверками, іграми та спільним фото.' }
];

export const EVENT_CATEGORIES = ['building', 'exploration', 'pvp', 'social', 'tech', 'story', 'speedrun', 'custom'];

export const SEASONS = [
  { id: 'spring', weeksStart: 0,  weeksEnd: 12, demandFactor: 1.00, spendFactor: 1.00 },
  { id: 'summer', weeksStart: 13, weeksEnd: 25, demandFactor: 1.14, spendFactor: 1.05 },
  { id: 'autumn', weeksStart: 26, weeksEnd: 38, demandFactor: 0.95, spendFactor: 0.98 },
  { id: 'winter', weeksStart: 39, weeksEnd: 51, demandFactor: 1.10, spendFactor: 1.14 }
];

export const BURNOUT_THRESHOLDS = {
  mildWarning: 50,
  highPenalty: 80,
  blocked: 100
};

export const OPTIMIZATION_CAPS = {
  maxCpuReduction: 0.35,
  maxRamReduction: 0.35,
  maxNetworkReduction: 0.35,
  maxStorageReduction: 0.35,
  maxGenReduction: 0.35,
  maxRedstoneReduction: 0.35,
  maxCombinedCpuReduction: 0.45,
  maxSingleModReduction: 0.08,
  stackDecayFactor: 0.84
};

export const HISTORY_LIMITS = {
  detailedReports: 52,
  aggregatedTrendPoints: 260,
  eventHistory: 60,
  mediaHistory: 60,
  recentFeedback: 20,
  randomEventHistory: 60
};

export const INFRASTRUCTURE_STAGES = [
  { id: 'home_single',    level: 0, en: 'Small Home Server',         uk: 'Домашній міні-сервер' },
  { id: 'home_multi',     level: 1, en: 'Multiple Home Computers',   uk: 'Кілька домашніх ПК' },
  { id: 'server_room',    level: 2, en: 'Dedicated Server Room',     uk: 'Серверна кімната' },
  { id: 'pro_racks',      level: 3, en: 'Professional Server Racks', uk: 'Професійні стійки' },
  { id: 'datacenter',     level: 4, en: 'Data Center',               uk: 'Дата-центр' },
  { id: 'advanced_dc',    level: 5, en: 'Advanced Data Center',      uk: 'Передовий дата-центр' },
  { id: 'quantum_infra',  level: 6, en: 'Quantum Infrastructure',    uk: 'Квантова інфраструктура' }
];

export function getInfrastructureStage(state) {
  const superLvls = Object.values(state.research?.supertechLevels || {}).reduce((a, b) => a + b, 0);
  const hosts = state.hosts || [];
  const hostCount = hosts.length;
  const avgTier = hosts.length > 0
    ? hosts.reduce((acc, h) => acc + REQUIRED_PART_IDS.reduce((s, p) => s + (h.parts?.[p] || 0), 0) / REQUIRED_PART_IDS.length, 0) / hosts.length
    : 0;

  if (state.research?.supertechUnlocked && (superLvls > 0 || hostCount > 10)) return INFRASTRUCTURE_STAGES[6];
  if (hostCount >= 10) return INFRASTRUCTURE_STAGES[5];
  if (hostCount >= 8) return INFRASTRUCTURE_STAGES[4];
  if (hostCount >= 5) return INFRASTRUCTURE_STAGES[3];
  if (hostCount >= 3 || (hostCount === 2 && avgTier >= 2.5)) return INFRASTRUCTURE_STAGES[2];
  if (hostCount >= 2 || avgTier >= 2.2) return INFRASTRUCTURE_STAGES[1];
  return INFRASTRUCTURE_STAGES[0];
}
