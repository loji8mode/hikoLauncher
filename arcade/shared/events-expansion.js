/**
 * Hiko Server Tycoon v0.3.1 — 45 Brand-New Distinct Minecraft Server-Hosting Events
 * (Expanding total pool from 105 -> 150 unique bilingual EN/UK scenarios).
 *
 * Includes natural role-gated choices (`requiredRole: 'technician' | 'media_team' | 'moderator'`)
 * alongside standard Founder options so hiring staff unlocks meaningful new decisions immediately!
 */

function c(id, en, uk, hintEn, hintUk, opts = {}) {
  return {
    id,
    en,
    uk,
    hintEn,
    hintUk,
    costCents: opts.costCents || 0,
    burnout: opts.burnout || 0,
    risk: opts.risk || 'low',
    needStability: opts.needStability || 0,
    needRole: opts.needRole || opts.requiredRole || null,
    requiredRole: opts.requiredRole || null,
    onSuccess: opts.onSuccess || {},
    onFail: opts.onFail || opts.onSuccess || {}
  };
}

function ev(id, theme, minWeek, enT, ukT, enD, ukD, choices, extra = {}) {
  return {
    id,
    theme,
    minWeek,
    cooldownWeeks: extra.cooldownWeeks ?? 16,
    weight: extra.weight ?? 11,
    prereq: extra.prereq || null,
    en: { title: enT, desc: enD },
    uk: { title: ukT, desc: ukD },
    choices
  };
}

export const EXTRA_RANDOM_EVENTS = [
  // --- PERFORMANCE / LAG / HARDWARE (TECH ROLE OPTIONS) ---
  ev('lag_villager_hall', 'hardware', 3,
    'Mega Villager Trading Hall Slows Spawn', 'Мега-ринок жителів гальмує спавн',
    'A guild packed 400 villagers into tight booths near spawn, driving entity AI tick time upward.',
    'Гільдія зібрала 400 жителів у тісному ринку біля спавну, через що різко зросло навантаження на тіки AI.',
    [
      c('tech_ai_tune', 'Technician: Optimize Entity AI & Pathfinding', 'Технік: оптимізувати AI сутностей', 'Zero lag, keeps trading hall intact (0 burnout)', 'Без лагів і без знесення ринку (0 вигорання)', {
        requiredRole: 'technician',
        onSuccess: { stability: 9, sat: 6, pop: 3, noteEn: 'Your Technician optimized villager pathfinding — 20 TPS restored without breaking a single shop!', noteUk: 'Ваш Технік оптимізував AI жителів — 20 TPS повернулись без жодного зламаного магазину!' }
      }),
      c('relocate_hall', 'Fund New Market District Away From Spawn ($110)', 'Перенести ринок подалі від спавну ($110)', 'Spreads chunks cleanly; players keep trades', 'Розвантажує чанки спавну, гравці зберігають торги', {
        costCents: 11000,
        onSuccess: { stability: 6, sat: 4, noteEn: 'Moving the trading hall eased spawn ticks immediately.', noteUk: 'Перенесення ринку одразу зняло навантаження зі спавну.' }
      }),
      c('cap_villagers', 'Limit Villagers Per Chunk', 'Обмежити кількість жителів на чанк', 'Free stability fix; traders mildly grumble', 'Безкоштовне рішення, але торговці трохи незадоволені', {
        onSuccess: { stability: 5, sat: -4, noteEn: 'Chunk limits stabilized TPS, though merchants missed their mega-hall.', noteUk: 'Ліміти вирівняли TPS, хоча торговцям довелося скоротити ринок.' }
      })
    ]),

  ev('lag_elytra_rush', 'outages', 4,
    'End Dimension Elytra Rush', 'Масовий виліт гравців на елітрах в Енді',
    'Two dozen players unlocked Elytra tonight and are loading fresh End chunks at maximum speed.',
    'Десятки гравців щойно здобули елітри й масово генерують нові чанки в Енді на повній швидкості.',
    [
      c('tech_pregen', 'Technician: Queue Live Chunk Pre-Generation', 'Технік: запустити фонову прегенерацію', 'Smooth flights with zero freezes', 'Плавні польоти без жодного фризу', {
        requiredRole: 'technician',
        onSuccess: { stability: 8, sat: 6, members: 8, noteEn: 'Your Technician pre-generated the outer End islands smoothly!', noteUk: 'Ваш Технік завчасно згенерував зовнішні острови Енду — жодного лагу!' }
      }),
      c('limit_flight', 'Temporarily Cap Elytra Speed', 'Тимчасово обмежити швидкість польоту', 'Protects CPU; explorers grumble slightly', 'Захищає CPU, дослідники трохи незадоволені', {
        onSuccess: { stability: 5, sat: -3, noteEn: 'Mild speed limits kept the End playable all evening.', noteUk: 'Легке обмеження швидкості зберегло стабільний TPS увечері.' }
      }),
      c('let_fly', 'Let Them Explore Freely', 'Дозволити літати без обмежень', 'Risky if stability < 75%', 'Ризик фризів при стабільності < 75%', {
        risk: 'high', needStability: 75,
        onSuccess: { sat: 7, pop: 5, noteEn: 'Your server handled the End rush like a champ!', noteUk: 'Ваш сервер бездоганно витримав наплив дослідників Енду!' },
        onFail: { stability: -11, sat: -4, noteEn: 'Chunk generation spikes froze the End for several minutes.', noteUk: 'Генерація чанків спричинила відчутні фризи в Енді.' }
      })
    ]),

  ev('tech_jvm_flags', 'hardware', 3,
    'Garbage Collection Freeze Spikes', 'Фризи через збирач сміття Java (GC)',
    'Players report a 1-second stutter every three minutes during peak evening play.',
    'Гравці скаржаться на секундний фриз кожні три хвилини під час вечірнього піку онлайну.',
    [
      c('tech_gc_tune', 'Technician: Tune JVM & Aikar Flags', 'Технік: налаштувати параметри JVM і GC', 'Eliminates periodic pauses for free', 'Прибирає періодичні фризи безкоштовно', {
        requiredRole: 'technician',
        onSuccess: { stability: 10, sat: 5, noteEn: 'Your Technician tuned JVM memory flags — stutters vanished completely!', noteUk: 'Ваш Технік оптимізував прапорці JVM — періодичні фризи зникли повністю!' }
      }),
      c('hire_consult', 'Pay External Java Specialist ($160)', 'Залучити зовнішнього Java-інженера ($160)', 'Reliable fix without personal burnout', 'Надійне рішення без вашого вигорання', {
        costCents: 16000,
        onSuccess: { stability: 8, sat: 4, noteEn: 'Memory pauses smoothed out after a clean restart.', noteUk: 'Після перезапуску з новими параметрами фризи зникли.' }
      }),
      c('tweak_self', 'Research & Tune Flags Tonight', 'Налаштувати JVM власноруч вночі', 'Free, +8 burnout', 'Безкоштовно, +8 вигорання', {
        burnout: 8,
        onSuccess: { stability: 6, sat: 2, noteEn: 'Late-night JVM tuning cut the stutters in half.', noteUk: 'Нічне налаштування помітно зменшило затримки.' }
      })
    ]),

  ev('tech_hopper_clock', 'outages', 5,
    'Hidden Redstone Lag Machine Found', 'Виявлено приховану лаг-машину з воронок',
    'Someone wired 600 hoppers into an infinite sorting loop underground, tanking chunk ticks.',
    'Хтось під землею підключив 600 воронок у нескінченний цикл сортування — чанк почав сильно лагати.',
    [
      c('tech_profile', 'Technician: Profile Chunks & Patch Safely', 'Технік: знайти профайлером і акуратно вимкнути', 'Instant pinpoint fix, zero world damage', 'Точне виправлення без шкоди для баз', {
        requiredRole: 'technician',
        onSuccess: { stability: 9, sat: 4, noteEn: 'Your Technician isolated the exact chunk in minutes and restored 20 TPS.', noteUk: 'Ваш Технік за хвилини знайшов проблемний чанк і повернув 20 TPS.' }
      }),
      c('mod_investigate', 'Moderator: Track Builder & Educate', 'Модератор: знайти автора й пояснити правила', 'Prevents repeat lag builds peacefully', 'Запобігає повторенню без конфлікту', {
        requiredRole: 'moderator',
        onSuccess: { stability: 6, sat: 6, pop: 3, noteEn: 'Your Moderator helped the player rebuild a lag-friendly sorter!', noteUk: 'Ваш Модератор допоміг гравцю перебудувати схему без шкоди для TPS!' }
      }),
      c('wipe_chunk', 'Clear Active Redstone Manually', 'Вручну вимкнути редстоун у чанку', 'Free, +7 burnout', 'Безкоштовно, +7 вигорання', {
        burnout: 7,
        onSuccess: { stability: 5, sat: -2, noteEn: 'You tracked down the loop manually and halted the lag.', noteUk: 'Ви вручну знайшли цикл і зупинили падіння TPS.' }
      })
    ]),

  ev('tech_thermal_paste', 'hardware', 7,
    'CPU Temperatures Climbing Under Load', 'Температура процесора зростає під навантаженням',
    'Monitoring logs show host CPU temperatures creeping 12°C higher than last month.',
    'Моніторинг показує, що процесор хоста гріється на 12°C сильніше, ніж минулого місяця.',
    [
      c('tech_repaste', 'Technician: Re-paste CPU & Clean Radiators', 'Технік: замінити термопасту й продути радіатори', 'Restores full host condition for free', 'Повертає стан заліза без додаткових витрат', {
        requiredRole: 'technician',
        onSuccess: { condition: 12, stability: 6, noteEn: 'Your Technician refreshed thermal paste and dropped temperatures immediately.', noteUk: 'Ваш Технік оновив термопасту й миттєво знизив температуру.' }
      }),
      c('service_kit', 'Order Thermal Maintenance Kit ($90)', 'Замовити набір для обслуговування ($90)', 'Restores cooling headroom safely', 'Повертає запас охолодження', {
        costCents: 9000,
        onSuccess: { condition: 9, stability: 4, noteEn: 'Fresh paste and airflow cleaning stabilized temperatures.', noteUk: 'Свіжа термопаста й чистка стабілізували нагрів.' }
      }),
      c('ignore_temp', 'Keep Running Until Next Upgrade', 'Залишити до наступного апгрейду', 'Free, wears hardware faster', 'Безкоштовно, але прискорює знос', {
        onSuccess: { condition: -8, stability: -3, noteEn: 'Running hot shaved a chunk off hardware condition.', noteUk: 'Перегрів додатково зносив комплектуючі.' }
      })
    ]),

  ev('tech_nvme_cache', 'hardware', 12,
    'World Auto-Save Stutters Every 15 Minutes', 'Затримки автозбереження світу кожні 15 хвилин',
    'As your world folder grows past several gigabytes, periodic region saves briefly spike MSPT.',
    'Через зростання розміру світу періодичне збереження регіонів почало спричиняти короткі стрибки MSPT.',
    [
      c('tech_async_io', 'Technician: Configure Async Region Flushing', 'Технік: налаштувати асинхронний запис регіонів', 'Smooth saves with zero cost', 'Плавні збереження без витрат', {
        requiredRole: 'technician',
        onSuccess: { stability: 8, sat: 4, noteEn: 'Your Technician smoothed disk I/O queues — auto-saves are now invisible!', noteUk: 'Ваш Технік налаштував асинхронний запис — автозбереження стали непомітними!' }
      }),
      c('buy_cache', 'Add Write-Cache Module ($150)', 'Додати кеш-модуль для запису ($150)', 'Cuts save spikes reliably', 'Надійно прибирає стрибки запису', {
        costCents: 15000,
        onSuccess: { stability: 7, condition: 4, noteEn: 'Dedicated write caching eliminated world-save hiccups.', noteUk: 'Кешування запису усунуло затримки збереження світу.' }
      }),
      c('longer_interval', 'Increase Save Interval to 45 Minutes', 'Збільшити інтервал збережень до 45 хвилин', 'Free, slightly higher rollback risk on crash', 'Безкоштовно, але вищий ризик при збої', {
        onSuccess: { stability: 2, sat: -1, noteEn: 'Fewer pauses, though players noticed longer backup gaps.', noteUk: 'Фризів поменшало, але інтервал резервних копій збільшився.' }
      })
    ]),

  ev('tech_proxy_sync', 'outages', 10,
    'Multi-World Portal Desync Bug', 'Розсинхронізація інвентарю на порталах між світами',
    'A handful of players briefly lost items while hopping between lobby and survival worlds.',
    'Кілька гравців тимчасово втратили речі під час переходу порталом між лобі та світом виживання.',
    [
      c('tech_fix_sync', 'Technician: Patch Database Lock & Restore Items', 'Технік: виправити синхронізацію й повернути речі', 'Zero data loss, huge player relief', 'Жодних втрат інвентарю, гравці вдячні', {
        requiredRole: 'technician',
        onSuccess: { stability: 8, sat: 8, pop: 4, noteEn: 'Your Technician patched the sync race condition and restored every lost item!', noteUk: 'Ваш Технік закрив баг синхронізації та повернув кожен втрачений предмет!' }
      }),
      c('compensate_items', 'Restore From Backups & Gift Crate ($120)', 'Відновити з бекапу та видати компенсацію ($120)', 'Keeps trust high', 'Зберігає довіру спільноти', {
        costCents: 12000,
        onSuccess: { sat: 5, stability: 4, noteEn: 'Players appreciated the quick item restoration.', noteUk: 'Гравці оцінили швидке відновлення інвентарів.' }
      }),
      c('restart_proxy', 'Restart Proxy & Warn Players', 'Перезапустити проксі й попередити в чаті', 'Free, mild frustration', 'Безкоштовно, легке невдоволення', {
        onSuccess: { sat: -5, noteEn: 'Restarting cleared the glitch, though affected players stayed grumpy.', noteUk: 'Перезапуск прибрав збій, але постраждалі гравці засмутились.' }
      })
    ], { prereq: { minMembers: 20 } }),

  ev('isp_botnet_wave', 'internet', 9,
    'Coordinated Login Bot Attack', 'Масована атака ботів на вхід',
    'Hundreds of fake Minecraft accounts are hammering your login port every second.',
    'Сотні фейкових акаунтів щосекунди намагаються підключитися до вашого сервера.',
    [
      c('tech_rate_limit', 'Technician: Deploy Smart Connection Rate-Limiter', 'Технік: розгорнути розумний лімітер підключень', 'Blocks bots without blocking real players', 'Блокує ботів, не заважаючи гравцям', {
        requiredRole: 'technician',
        onSuccess: { stability: 10, pop: 5, noteEn: 'Your Technician filtered out every bot packet — players never even noticed!', noteUk: 'Ваш Технік відфільтрував ботів так чисто, що гравці нічого не відчули!' }
      }),
      c('buy_shield', 'Rent Emergency Anti-Bot Shield ($210)', 'Орендувати екстрений антибот-захист ($210)', 'Reliable instant filtering', 'Надійна миттєва фільтрація', {
        costCents: 21000,
        onSuccess: { stability: 8, sat: 3, noteEn: 'External anti-bot filtering stopped the wave cold.', noteUk: 'Зовнішній захист миттєво зупинив атаку ботів.' }
      }),
      c('whitelist_temp', 'Enable Temporary Whitelist Mode', 'Тимчасово увімкнути білий список (Whitelist)', 'Protects regulars, pauses newcomer joins', 'Захищає постійних, але зупиняє приплив новачків', {
        onSuccess: { stability: 5, pop: -4, noteEn: 'Regulars stayed safe, though newcomers had to wait.', noteUk: 'Постійні гравці грали спокійно, але новачки не змогли зайти.' }
      })
    ]),

  // --- MODERATION / COMMUNITY MANAGEMENT (MODERATOR ROLE OPTIONS) ---
  ev('mod_discord_raid', 'disputes', 3,
    'Spam Bot Raid Hits Server Discord', 'Рейд спам-ботів у Discord-сервері',
    'Spam accounts flooded your Discord channels with fake Nitro links right before evening play.',
    'Спам-акаунти засипали канали вашого Discord фейковими посиланнями просто перед вечірнім онлайном.',
    [
      c('mod_lockdown', 'Moderator: Instant Clean-Up & AutoMod Rules', 'Модератор: миттєва зачистка й налаштування AutoMod', 'Zero player impact, boosts community trust', 'Без шкоди для гравців, зростає довіра', {
        requiredRole: 'moderator',
        onSuccess: { sat: 8, pop: 5, noteEn: 'Your Moderator wiped the raid in 30 seconds and tightened Discord verification!', noteUk: 'Ваш Модератор зачистив рейд за 30 секунд і посилив захист Discord!' }
      }),
      c('clean_self', 'Delete Spam & Ban Accounts Yourself', 'Зачистити спам і забанити ботів власноруч', 'Free, +9 burnout', 'Безкоштовно, +9 вигорання', {
        burnout: 9,
        onSuccess: { sat: 3, noteEn: 'You cleaned the channels personally after a stressful hour.', noteUk: 'Ви власноруч очистили канали після напруженої години.' }
      }),
      c('mute_discord', 'Lock All Channels Until Tomorrow', 'Закрити всі канали до завтра', 'Free, dampens community buzz', 'Безкоштовно, але знижує активність спільноти', {
        onSuccess: { sat: -5, pop: -3, noteEn: 'Locking chat stopped spam but frustrated players trying to trade.', noteUk: 'Блокування зупинило спам, але гравці не змогли домовитись про гру.' }
      })
    ]),

  ev('mod_spawn_traps', 'disputes', 4,
    'Prankster Sets Invisible Traps Around Spawn', 'Жартівник розставив пастки навколо спавну',
    'Newcomers keep falling into hidden pufferfish pits just outside spawn protection.',
    'Новачки постійно падають у приховані ями з пастками одразу за межею захисту спавну.',
    [
      c('mod_resolve', 'Moderator: Clear Traps & Issue Fair Warnings', 'Модератор: прибрати пастки й навести лад', 'Saves newcomers and boosts retention', 'Захищає новачків і покращує утримання', {
        requiredRole: 'moderator',
        onSuccess: { sat: 7, members: 10, pop: 4, noteEn: 'Your Moderator cleared the perimeter and welcomed newcomers safely!', noteUk: 'Ваш Модератор розчистив околиці спавну й допоміг новачкам!' }
      }),
      c('expand_protect', 'Expand Spawn Protection Radius ($80)', 'Розширити зону захисту спавну ($80)', 'Stops traps permanently', 'Назавжди захищає підходи до спавну', {
        costCents: 8000,
        onSuccess: { sat: 5, members: 6, noteEn: 'Expanded spawn protection stopped trap griefing.', noteUk: 'Розширений захист спавну зупинив пастки.' }
      }),
      c('laugh_off', 'Treat It as Hardcore Survival Flavor', 'Залишити як елемент дикого виживання', 'Veterans chuckle, casuals leave', 'Ветеранам весело, новачки йдуть', {
        onSuccess: { sat: -4, members: -5, noteEn: 'Several newcomers quit after losing starter gear.', noteUk: 'Кілька новачків пішли, втративши стартові речі.' }
      })
    ]),

  ev('mod_builder_contest_drama', 'disputes', 7,
    'Voting Tie Sparks Build Contest Argument', 'Суперечка через нічию в конкурсі будівельників',
    'Two rival towns tied for first place in a fan-run build contest and chat is getting heated.',
    'Два міста набрали однакову кількість голосів у конкурсі будівельників, і в чаті спалахнула суперечка.',
    [
      c('mod_co_winners', 'Moderator: Mediate & Crown Co-Champions', 'Модератор: примирити команди й нагородити обох', 'Turns tension into celebration', 'Перетворює суперечку на спільне свято', {
        requiredRole: 'moderator',
        onSuccess: { sat: 9, pop: 6, noteEn: 'Your Moderator hosted a joint showcase — both towns cheered together!', noteUk: 'Ваш Модератор влаштував спільну церемонію — обидва міста залишились щасливі!' }
      }),
      c('prize_split', 'Fund Two Grand Trophy Sets ($110)', 'Профінансувати два комплекти призів ($110)', 'Keeps everyone happy', 'Усі учасники задоволені', {
        costCents: 11000,
        onSuccess: { sat: 7, pop: 4, noteEn: 'Awarding dual trophies defused the argument instantly.', noteUk: 'Подвійні трофеї миттєво зняли напругу.' }
      }),
      c('coin_flip', 'Settle It With a Public Coin Flip', 'Вирішити жеребкуванням у чаті', 'Fast, risky for losing side', 'Швидко, але хтось образиться', {
        onSuccess: { sat: -3, noteEn: 'The losing town grumbled for days.', noteUk: 'Команда, якій не пощастило, ще кілька днів бурчала.' }
      })
    ]),

  ev('mod_newbie_mentor', 'requests', 5,
    'New Players Feel Lost on First Join', 'Новачки губляться після першого входу',
    'Several first-time visitors logged off after 5 minutes because they did not know where to start.',
    'Кілька новачків вийшли за 5 хвилин, бо не зрозуміли, куди йти та як почати гру.',
    [
      c('mod_mentors', 'Moderator: Launch Volunteer Guide Program', 'Модератор: запустити програму наставників', 'Strong newcomer retention at $0 cost', 'Потужне утримання новачків без витрат', {
        requiredRole: 'moderator',
        onSuccess: { members: 16, sat: 8, pop: 6, noteEn: 'Your Moderator organized friendly guides — newcomer retention jumped!', noteUk: 'Ваш Модератор організував наставників — новачки почали залишатись надовго!' }
      }),
      c('spawn_tutorial', 'Build Visual Starter Path at Spawn ($100)', 'Облаштувати зрозумілий шлях новачка на спавні ($100)', 'Clean onboarding for everyone', 'Зрозумілий старт для кожного', {
        costCents: 10000,
        onSuccess: { members: 12, sat: 6, noteEn: 'Clear spawn signposts helped newcomers settle right in.', noteUk: 'Чіткі вказівники на спавні допомогли новачкам швидко освоїтись.' }
      }),
      c('keep_classic', 'Let Players Discover Things Organically', 'Нехай досліджують світ самостійно', 'No cost; some newcomers bounce', 'Без витрат, частина новачків іде', {
        onSuccess: { members: -3, sat: -1, noteEn: 'Veterans liked the minimal UI, though casual joins stayed lower.', noteUk: 'Ветеранам сподобався мінімалізм, але новачкам було складніше.' }
      })
    ]),

  ev('mod_xray_rumor', 'disputes', 6,
    'Players Suspect an X-Ray Miner', 'Гравці підозрюють читера з X-Ray',
    'Reports are pouring in that one player dug straight to 60 ancient debris in twenty minutes.',
    'У чаті скаржаться, що один гравець викопав 60 уламків незериту за двадцять хвилин по прямій.',
    [
      c('mod_audit', 'Moderator: Review Mining Logs & Enforce Fair Play', 'Модератор: перевірити логи й відновити справедливість', 'Clean ban, community cheers', 'Чисте розслідування — спільнота в захваті', {
        requiredRole: 'moderator',
        onSuccess: { sat: 9, pop: 5, noteEn: 'Your Moderator verified the logs quietly and banned the cheater cleanly!', noteUk: 'Ваш Модератор тихо перевірив логи й справедливо заблокував читера!' }
      }),
      c('anti_xray', 'Deploy Server-Side Anti-XRay Obfuscation ($130)', 'Увімкнути серверний Anti-XRay ($130)', 'Stops future X-Ray attempts permanently', 'Блокує X-Ray на рівні сервера', {
        costCents: 13000,
        onSuccess: { sat: 7, stability: 2, noteEn: 'Ore obfuscation put mining fairness beyond doubt.', noteUk: 'Приховування руд на сервері зняло всі підозри в чітерстві.' }
      }),
      c('spectate_self', 'Spectate the Suspect Yourself', 'Особисто простежити в режимі спостерігача', 'Free, +7 burnout', 'Безкоштовно, +7 вигорання', {
        burnout: 7,
        onSuccess: { sat: 5, noteEn: 'You caught the X-Ray tunnel red-handed and cleared the ore.', noteUk: 'Ви особисто зафіксували порушення й відновили чесну гру.' }
      })
    ]),

  ev('mod_late_night_grief', 'disputes', 9,
    'Overnight Lava Cast Near Town Square', 'Нічний лавакаст біля міської площі',
    'A rogue alt account poured lava and water over a beloved bridge at 4 AM.',
    'О 4-й ранку чийсь твінк залив лавою та водою головний міст у центрі міста.',
    [
      c('mod_rollback', 'Moderator: Instant Block-Log Rollback Before Morning', 'Модератор: миттєвий відкат блоків ще до ранку', 'Town wakes up untouched!', 'Місто прокидається абсолютно неушкодженим!', {
        requiredRole: 'moderator',
        onSuccess: { sat: 10, pop: 5, noteEn: 'Your Moderator rolled back the lava cast before anyone even logged on!', noteUk: 'Ваш Модератор відкотив лавакаст ще до того, як гравці прокинулись!' }
      }),
      c('restore_backup', 'Restore World Backup ($100)', 'Відновити місто з бекапу ($100)', 'Clean recovery with minimal lost time', 'Чисте відновлення з мінімальними втратами', {
        costCents: 10000,
        onSuccess: { sat: 5, noteEn: 'The bridge was restored intact from last night’s snapshot.', noteUk: 'Міст повністю відновлено з нічної резервної копії.' }
      }),
      c('clear_by_hand', 'Drain the Lava Cast Manually', 'Розібрати лавакаст власноруч', 'Free, +10 burnout', 'Безкоштовно, +10 вигорання', {
        burnout: 10,
        onSuccess: { sat: 3, noteEn: 'Hours of sponge-clearing saved the bridge, leaving you exhausted.', noteUk: 'Кілька годин ручної роботи врятували міст, але ви сильно втомились.' }
      })
    ]),

  ev('mod_trade_scam', 'disputes', 8,
    'Elytra Auction Scam Reported', 'Скарга на шахрайство під час обміну елітр',
    'A player swapped a renamed leather tunic during a high-stakes Elytra trade.',
    'Гравець підмінив елітри на перейменовану шкіряну куртку під час великого обміну.',
    [
      c('mod_escrow', 'Moderator: Return Items & Set Up Safe Trade Booths', 'Модератор: повернути речі й зробити безпечні кабінки', 'Ends scams and boosts trust', 'Припиняє шахрайство й підвищує довіру', {
        requiredRole: 'moderator',
        onSuccess: { sat: 8, pop: 4, noteEn: 'Your Moderator recovered the Elytra and opened scam-proof trade booths!', noteUk: 'Ваш Модератор повернув елітри й відкрив безпечні кабінки обміну!' }
      }),
      c('add_trade_gui', 'Add Safe Two-Player Trade Menu ($90)', 'Додати безпечне меню обміну ($90)', 'Prevents item-swap tricks permanently', 'Назавжди унеможливлює підміну предметів', {
        costCents: 9000,
        onSuccess: { sat: 6, noteEn: 'Players loved the safe confirmation trade window.', noteUk: 'Гравцям сподобалось безпечне вікно підтвердження обміну.' }
      }),
      c('buyer_beware', 'Declare Trades Player-at-Own-Risk', 'Оголосити обміни під відповідальність гравців', 'Free, hurts casual trust', 'Безкоштовно, але знижує довіру новачків', {
        onSuccess: { sat: -5, noteEn: 'Casual traders grew wary of player shops.', noteUk: 'Новачки стали обережніше ставитись до торгівлі на сервері.' }
      })
    ]),

  // --- CREATORS / MEDIA / VIRAL (MEDIA TEAM ROLE OPTIONS) ---
  ev('med_trailer_season', 'youtubers', 4,
    'Community Asks for an Official Server Trailer', 'Спільнота просить офіційний трейлер сервера',
    'Players built stunning castles and want a cinematic trailer to share with friends.',
    'Гравці звели неймовірні замки й просять кінематографічний трейлер, щоб ділитися з друзями.',
    [
      c('media_trailer', 'Media Team: Produce Cinematic Shader Trailer', 'Медіакоманда: змонтувати кінематографічний трейлер', 'Huge reach, 0 burnout, low cost ($60)', 'Потужне охоплення, 0 вигорання ($60)', {
        requiredRole: 'media_team', costCents: 6000,
        onSuccess: { members: 30, pop: 13, sat: 6, noteEn: 'Your Media Team’s cinematic trailer racked up thousands of shares!', noteUk: 'Трейлер вашої Медіакоманди зібрав тисячі репостів і хвилю новачків!' }
      }),
      c('hire_editor', 'Commission Freelance Video Editor ($220)', 'Замовити трейлер у фрілансера ($220)', 'Great polish without staff', 'Якісний ролик без власної команди', {
        costCents: 22000,
        onSuccess: { members: 22, pop: 10, noteEn: 'The crisp server trailer drew plenty of curious builders.', noteUk: 'Яскравий трейлер привабив чимало нових будівельників.' }
      }),
      c('record_self', 'Record a Quick Walkthrough Yourself', 'Зняти короткий огляд власноруч', 'Free, +10 burnout', 'Безкоштовно, +10 вигорання', {
        burnout: 10,
        onSuccess: { members: 11, pop: 5, noteEn: 'Your personal tour charmed players, even without fancy editing.', noteUk: 'Ваш щирий огляд сподобався гравцям навіть без складного монтажу.' }
      })
    ]),

  ev('med_tiktok_duet', 'tiktok', 3,
    'Big Minecraft TikToker Challenges Servers', 'Популярний тіктокер запустив челендж серверів',
    'A viral creator asked followers to show off the coolest survival spawn in 15 seconds.',
    'Вірусний креатор запропонував показати найкрасивіший спавн виживання за 15 секунд.',
    [
      c('media_duet', 'Media Team: Drop Synchronized Drone-Shot Short', 'Медіакоманда: випустити динамічний проліт спавну', 'Fast viral hit with 0 burnout!', 'Високий шанс вірусності без вигорання!', {
        requiredRole: 'media_team',
        onSuccess: { members: 28, pop: 12, cashCents: 14000, noteEn: 'Your Media Team nailed the trend while it was red-hot!', noteUk: 'Ваша Медіакоманда влучила просто в пік тренду — відео злетіло!' }
      }),
      c('film_duet_self', 'Record & Edit a Clip Tonight', 'Зняти й змонтувати ролик власноруч', 'Free, +8 burnout', 'Безкоштовно, +8 вигорання', {
        burnout: 8,
        onSuccess: { members: 14, pop: 6, noteEn: 'Your quick clip earned a friendly shout-out in comments.', noteUk: 'Ваш ролик отримав приємну реакцію в коментарях.' }
      }),
      c('skip_duet', 'Skip the Trend', 'Пропустити челендж', 'Save energy for core ops', 'Зберегти сили на розвиток сервера', {
        onSuccess: { noteEn: 'You skipped the short-form rush and kept operations calm.', noteUk: 'Ви пропустили тренд і спокійно попрацювали над сервером.' }
      })
    ]),

  ev('med_lore_recap', 'youtubers', 8,
    'Server Lore Reaches a Dramatic Climax', 'Сюжетна історія сервера досягла кульмінації',
    'Player factions just wrapped up a month-long diplomatic saga — perfect material for a recap video.',
    'Фракції гравців завершили місячну сагу союзів і битв — ідеальний сюжет для відео-підсумку.',
    [
      c('media_doc', 'Media Team: Release "History of the SMP" Mini-Doc', 'Медіакоманда: випустити міні-документалку про історію світу', 'Attracts loyal story-driven players!', 'Залучає лояльних сюжетних гравців!', {
        requiredRole: 'media_team',
        onSuccess: { members: 26, pop: 11, sat: 8, noteEn: 'The SMP mini-documentary hooked viewers who wanted to join Chapter 2!', noteUk: 'Міні-документалка захопила глядачів — десятки захотіли долучитись до 2-го сезону!' }
      }),
      c('post_blog', 'Write an Illustrated Lore Thread ($70)', 'Опублікувати ілюстровану хроніку ($70)', 'Warm nostalgia for regulars', 'Тепла ностальгія для постійних гравців', {
        costCents: 7000,
        onSuccess: { sat: 6, pop: 4, members: 8, noteEn: 'Players loved seeing their builds immortalized in the lore thread.', noteUk: 'Гравці з радістю читали хроніку зі своїми будівлями.' }
      }),
      c('archive_only', 'Pin Summary in Discord', 'Закріпити короткий підсумок у Discord', 'Free, zero effort', 'Безкоштовно й без зусиль', {
        onSuccess: { sat: 2, noteEn: 'A tidy recap was saved in the community archive.', noteUk: 'Короткий підсумок збережено в архіві спільноти.' }
      })
    ]),

  ev('med_bad_clip', 'tiktok', 6,
    'Out-of-Context Lag Clip Circulates Online', 'У мережі розлетівся вирваний із контексту кліп із лагом',
    'A viewer clipped a 4-second restart freeze and captioned it "unplayable server".',
    'Хтось вирізав 4 секунди перезапуску сервера і підписав ролик «неможливо грати».',
    [
      c('media_response', 'Media Team: Turn It Into a Funny 20 TPS Proof Short', 'Медіакоманда: відповісти дотепним роликом із 20 TPS', 'Flips bad PR into viral praise!', 'Перетворює хейт на вірусну симпатію!', {
        requiredRole: 'media_team',
        onSuccess: { members: 20, pop: 11, sat: 5, noteEn: 'Your Media Team’s witty reply won over commenters and drew new players!', noteUk: 'Дотепна відповідь Медіакоманди підкорила коментарі та привела новачків!' }
      }),
      c('post_metrics', 'Share Public Uptime Stats & Apology', 'Опублікувати статистику аптайму й пояснення', 'Free, steadies reputation', 'Безкоштовно, вирівнює репутацію', {
        onSuccess: { pop: 2, sat: 3, noteEn: 'Transparent uptime numbers calmed the thread quickly.', noteUk: 'Прозора статистика швидко заспокоїла обговорення.' }
      }),
      c('ignore_clip', 'Ignore the Clickbait', 'Проігнорувати клікбейт', 'Free, small popularity dip', 'Безкоштовно, невеликий мінус до популярності', {
        onSuccess: { pop: -4, noteEn: 'A few potential players hesitated after seeing the clip.', noteUk: 'Кілька потенційних гравців завагалися після перегляду ролика.' }
      })
    ]),

  ev('med_creator_smp_invite', 'youtubers', 14,
    'Creator Collective Wants a Partner Server', 'Об’єднання креаторів шукає партнерський сервер',
    'Five growing Minecraft YouTubers want to host their shared survival season on a reliable network.',
    'П’ятеро молодих Minecraft-ютуберів шукають надійний хостинг для спільного сезону виживання.',
    [
      c('media_partner', 'Media Team: Co-Produce Cross-Channel Launch ($180)', 'Медіакоманда: запустити спільний промо-сезон ($180)', 'Massive multi-channel growth!', 'Потужний ріст одразу з 5 каналів!', {
        requiredRole: 'media_team', costCents: 18000, needStability: 70, risk: 'medium',
        onSuccess: { members: 44, pop: 16, cashCents: 38000, noteEn: 'Five simultaneous premieres rocketed your server onto trending feeds!', noteUk: 'П’ять одночасних прем’єр вивели ваш сервер у тренди!' },
        onFail: { members: 18, pop: 4, stability: -8, noteEn: 'Opening night lag slowed the launch, though many viewers still joined.', noteUk: 'Лаги на старті трохи зіпсували прем’єру, але чимало глядачів залишилось.' }
      }),
      c('standard_host', 'Offer Standard Hosting Slot ($100)', 'Надати стандартний слот на сервері ($100)', 'Solid growth, modest risk', 'Гарний ріст із помірним ризиком', {
        costCents: 10000,
        onSuccess: { members: 20, pop: 8, noteEn: 'The creators enjoyed smooth uptime and brought steady fans.', noteUk: 'Креатори оцінили стабільність і привели постійну аудиторію.' }
      }),
      c('decline_collective', 'Decline to Protect Current Capacity', 'Відмовити, щоб не перевантажити хост', 'Zero risk to existing community', 'Без ризику для поточної спільноти', {
        onSuccess: { sat: 2, noteEn: 'Existing players enjoyed uninterrupted evening stability.', noteUk: 'Поточна спільнота грала без найменших перевантажень.' }
      })
    ], { prereq: { minMembers: 25 } }),

  ev('med_meme_template', 'tiktok', 5,
    'Inside Joke Becomes a Community Meme', 'Локальний жарт гравців став популярним мемом',
    'Everyone on the server is quoting a hilarious iron-golem mishap from last weekend.',
    'Увесь сервер жартує про кумедний випадок із залізним големом на минулих вихідних.',
    [
      c('media_meme', 'Media Team: Launch Community Meme Reel', 'Медіакоманда: випустити добірку мемів сервера', 'Organic shares & warm culture (0 AP)', 'Органічні репости й тепла атмосфера (0 AP)', {
        requiredRole: 'media_team',
        onSuccess: { members: 18, pop: 9, sat: 7, noteEn: 'Your Media Team’s meme reel charmed both veterans and outsiders!', noteUk: 'Добірка мемів від Медіакоманди розсмішила і ветеранів, і новачків!' }
      }),
      c('meme_statue', 'Build a Tiny Iron Golem Statue at Spawn ($50)', 'Поставити пам’ятник голему на спавні ($50)', 'Beloved community Easter egg', 'Улюблена пасхалка спільноти', {
        costCents: 5000,
        onSuccess: { sat: 7, pop: 4, noteEn: 'Players posed for group screenshots beside the new statue!', noteUk: 'Гравці влаштували фотосесію біля нового пам’ятника!' }
      }),
      c('smile_on', 'Laugh Along in Chat', 'Посміятись разом у чаті', 'Free, cozy vibe', 'Безкоштовно, тепла атмосфера', {
        onSuccess: { sat: 3, noteEn: 'Shared laughs kept chat friendly all week.', noteUk: 'Дружні жарти підтримали гарний настрій у чаті.' }
      })
    ]),

  // --- MODS / UPDATES / MINECRAFT GAMEPLAY ---
  ev('mod_fabric_update', 'mod_releases', 4,
    'Major Optimization Mod Releases Big Update', 'Вийшло велике оновлення оптимізаційного моду',
    'A flagship server optimizer just shipped a rewrite promising lower tick latency.',
    'Популярний оптимізаційний мод випустив масштабний патч із помітним прискоренням тіків.',
    [
      c('tech_stage_test', 'Technician: Test on Staging & Roll Out Cleanly', 'Технік: перевірити на тесті й оновити без збоїв', 'Guaranteed smooth stability boost', 'Гарантований приріст стабільності', {
        requiredRole: 'technician',
        onSuccess: { stability: 10, sat: 5, noteEn: 'Your Technician validated the patch cleanly — TPS headroom improved!', noteUk: 'Ваш Технік перевірив патч без жодного багу — запас TPS зріс!' }
      }),
      c('apply_live', 'Apply Directly During Off-Peak Hours', 'Оновити напряму вночі', 'Free; small chance of minor glitch', 'Безкоштовно; невеликий ризик збою', {
        risk: 'medium', needStability: 65,
        onSuccess: { stability: 6, sat: 3, noteEn: 'Smooth update! Players noticed snappier chunk loading.', noteUk: 'Оновлення пройшло гладко — чанки вантажаться швидше!' },
        onFail: { stability: -5, sat: -2, noteEn: 'A minor config mismatch forced a quick rollback.', noteUk: 'Невеликий конфлікт конфігу змусив швидко відкотити патч.' }
      }),
      c('wait_patch', 'Wait for Point-Release (.1)', 'Зачекати на фікс-патч (.1)', 'Safe, no immediate change', 'Безпечно, без змін зараз', {
        onSuccess: { noteEn: 'You played it safe and avoided early-adopter bugs.', noteUk: 'Ви обрали обережний підхід і уникнули перших багів.' }
      })
    ]),

  ev('mod_create_train', 'mod_releases', 7,
    'Players Request a Server-Wide Train Network', 'Гравці мріють про залізничну мережу через увесь світ',
    'Engineers want to link every major town with an automated scenic railway.',
    'Інженери хочуть з’єднати всі головні міста автоматизованою мальовничою залізницею.',
    [
      c('fund_stations', 'Sponsor Central Grand Station ($140)', 'Проспонсорувати Центральний вокзал ($140)', 'Major boost for builders & engineers', 'Великий бонус для будівельників та інженерів', {
        costCents: 14000,
        onSuccess: { members: 18, sat: 9, pop: 7, noteEn: 'Grand Central Station became the heart of your server!', noteUk: 'Центральний вокзал став головним місцем зустрічі гравців!' }
      }),
      c('let_players_build', 'Give Free Rail Material Kits ($40)', 'Видати стартові набори рейок ($40)', 'Cozy grassroots cooperation', 'Затишна спільна ініціатива', {
        costCents: 4000,
        onSuccess: { members: 9, sat: 6, noteEn: 'Players teamed up across five towns to lay tracks together.', noteUk: 'Гравці з п’яти міст об’єдналися, щоб прокласти колії разом.' }
      }),
      c('pure_survival_rails', 'Let Players Build It in Pure Survival', 'Дозволити гравцям збудувати все самим', 'Free, authentic survival pride', 'Безкоштовно, справжній дух виживання', {
        onSuccess: { sat: 3, members: 4, noteEn: 'Engineers happily mined their own iron and connected two towns anyway.', noteUk: 'Інженери самі добули ресурси й усе одно з’єднали перші два міста.' }
      })
    ]),

  ev('mc_trial_chambers', 'mc_updates', 5,
    'Players Race to Conquer New Dungeon Structures', 'Гравці влаштували перегони по нових підземеллях',
    'Explorers are forming raiding parties every night to clear fresh dungeon vaults.',
    'Дослідники щовечора збирають загони для проходження нових підземель.',
    [
      c('leaderboard_board', 'Set Up Friendly Dungeon Speed-Clear Board ($90)', 'Поставити дошку рекордів підземель ($90)', 'Sparks replayability and hype', 'Додає азарту й утримання гравців', {
        costCents: 9000,
        onSuccess: { members: 15, sat: 7, pop: 6, noteEn: 'Friendly speed-clear rivalries lit up evening online counts!', noteUk: 'Дружнє змагання за рекорди помітно підняло вечірній онлайн!' }
      }),
      c('refresh_loot', 'Enable Weekly Vault Loot Reset (Free)', 'Увімкнути щотижневе оновлення скарбниць', 'Keeps dungeons fresh for newcomers', 'Новачки завжди мають що досліджувати', {
        onSuccess: { sat: 5, members: 7, noteEn: 'Newcomers cheered being able to loot fresh vaults.', noteUk: 'Новачки зраділи можливості проходити оновлені скарбниці.' }
      })
    ]),

  ev('mc_mob_vote_debate', 'mc_updates', 6,
    'Mojang Live Broadcast Watch Party', 'Спільний перегляд трансляції Minecraft Live',
    'Your community wants to gather in Discord and in-game for the annual Minecraft showcase.',
    'Спільнота хоче зібратися в Discord і на сервері для спільного перегляду Minecraft Live.',
    [
      c('host_watch_party', 'Host Watch Party & Prediction Raffle ($80)', 'Провести спільний перегляд і вікторину ($80)', 'Warm community bonding & buzz', 'Тепле єднання спільноти та ріст популярності', {
        costCents: 8000,
        onSuccess: { members: 14, sat: 9, pop: 7, noteEn: 'Hundreds of chat reactions made the watch party unforgettable!', noteUk: 'Спільний перегляд із вікториною став найвеселішим вечором місяця!' }
      }),
      c('open_voice_room', 'Open Casual Watch Channel (Free)', 'Відкрити вільний канал для перегляду', 'Cozy, zero cost', 'Затишно й без витрат', {
        onSuccess: { sat: 4, pop: 2, noteEn: 'Players enjoyed reacting together in Discord.', noteUk: 'Гравці чудово провели час, обговорюючи анонси разом.' }
      })
    ]),

  ev('mc_world_border_party', 'mc_updates', 11,
    'World Border Expansion Countdown', 'Зворотний відлік до розширення меж світу',
    'Regulars have mapped every corner of the current border and are hyped for fresh terrain.',
    'Постійні гравці вже дослідили весь край мапи й з нетерпінням чекають нових земель.',
    [
      c('expand_grand', 'Expand +5,000 Blocks With Launch Event ($130)', 'Розширити на +5 000 блоків зі святом ($130)', 'Big return of dormant veterans!', 'Повернення давніх ветеранів і хвиля онлайну!', {
        costCents: 13000, needStability: 65, risk: 'medium',
        onSuccess: { members: 24, sat: 9, pop: 9, noteEn: 'The border dropped to fireworks and a joyful rush into unexplored biomes!', noteUk: 'Межа відкрилася під феєрверки — гравці ринули досліджувати нові біоми!' },
        onFail: { members: 12, stability: -7, noteEn: 'Chunk generation lagged briefly at launch, though explorers still celebrated.', noteUk: 'На старті генерація чанків трохи просіла, але дослідники залишились задоволені.' }
      }),
      c('expand_quiet', 'Expand Quietly Overnight (Free)', 'Тихо розширити межі вночі', 'No lag spike, modest hype', 'Без стрибка навантаження, спокійний ефект', {
        onSuccess: { sat: 5, members: 8, noteEn: 'Smooth overnight expansion kept TPS rock-solid.', noteUk: 'Нічне розширення пройшло непомітно й зберегло 20 TPS.' }
      })
    ]),

  // --- FUN COMMUNITY MOMENTS & PLAYER MEGAPROJECTS ---
  ev('mega_nether_hub', 'megaprojects', 6,
    'Community Builds an Ice-Boat Nether Highway', 'Спільнота збудувала льодову трасу в Незері',
    'Dozens of players spent the week laying blue-ice tunnels linking every biome.',
    'Десятки гравців цілий тиждень прокладали тунелі з синього льоду між усіма біомами.',
    [
      c('boat_race', 'Host Inaugural Nether Ice-Boat Grand Prix ($90)', 'Провести Гран-прі на човнах у Незері ($90)', 'Big morale & word-of-mouth boost', 'Підйом настрою та нові гравці за рекомендаціями', {
        costCents: 9000,
        onSuccess: { members: 16, sat: 9, pop: 7, noteEn: 'The Nether Grand Prix was chaotic, hilarious, and packed!', noteUk: 'Перегони в Незері стали хітом тижня — гравці сміялися до сліз!' }
      }),
      c('celebrate_hub', 'Place Plaque Crediting All Builders', 'Встановити пам’ятну дошку з іменами будівельників', 'Free heartfelt appreciation', 'Безкоштовна щира подяка авторам', {
        onSuccess: { sat: 6, pop: 3, noteEn: 'Builders proudly brought friends to see their names in the hub.', noteUk: 'Будівельники з гордістю приводили друзів показати свої імена.' }
      })
    ]),

  ev('mega_server_newspaper', 'megaprojects', 5,
    'Players Start a Weekly Server Newspaper', 'Гравці заснували щотижневу газету сервера',
    'Two creative players started writing in-game book-and-quill newspapers covering server gossip and trades.',
    'Двоє творчих гравців почали випускати ігрову газету в книгах про новини, торги та події світу.',
    [
      c('fund_press', 'Add Spawn Newsstand & Press Perks ($60)', 'Облаштувати кіоск преси на спавні ($60)', 'Deepens server culture & loyalty', 'Посилює атмосферу й лояльність спільноти', {
        costCents: 6000,
        onSuccess: { sat: 9, pop: 6, members: 10, noteEn: 'Every Sunday morning players line up at the spawn newsstand!', noteUk: 'Щосуботи гравці збираються біля кіоску за свіжим випуском!' }
      }),
      c('interview', 'Give the Reporters an Exclusive Admin Interview', 'Дати ексклюзивне інтерв’ю редакції', 'Free, +4 burnout, warm community vibe', 'Безкоштовно, +4 вигорання, тепла атмосфера', {
        burnout: 4,
        onSuccess: { sat: 7, pop: 5, noteEn: 'Players loved reading your roadmap answers in the paper!', noteUk: 'Гравці із захопленням прочитали ваші плани розвитку в газеті!' }
      })
    ]),

  ev('mega_fish_tournament', 'seasonal', 3,
    'Cozy Sunset Fishing Tournament Idea', 'Ідея затишного вечірнього турніру з риболовлі',
    'Casual players propose a laid-back lakeside fishing night with decorative banners.',
    'Спокійні гравці пропонують влаштувати затишний вечір риболовлі біля озера з прикрасами.',
    [
      c('sponsor_dock', 'Decorate Lakeside Pier & Prizes ($70)', 'Прикрасити пірс і додати призи ($70)', 'Boosts casual & social players', 'Тішить казуальних і соціальних гравців', {
        costCents: 7000,
        onSuccess: { sat: 8, members: 11, pop: 5, noteEn: 'Lanterns over the lake created the coziest night of the season.', noteUk: 'Ліхтарики над озером створили найзатишніший вечір сезону.' }
      }),
      c('join_fishing', 'Grab a Rod and Join In Yourself', 'Взяти вудку й порибалити разом із гравцями', 'Free, reduces burnout (-6)!', 'Безкоштовно й знижує вигорання (−6)!', {
        onSuccess: { burnout: -6, sat: 6, noteEn: 'Fishing alongside your community melted your stress away!', noteUk: 'Спокійна риболовля зі спільнотою чудово зняла вашу втому!' }
      })
    ]),

  ev('mega_pet_parade', 'seasonal', 7,
    'Server-Wide Wolf, Cat & Axolotl Parade', 'Святковий парад вовків, котів і аксолотлів',
    'Players want to march their rarest tamed pets down Main Street for screenshots.',
    'Гравці хочуть влаштувати парад своїх найрідкісніших приручених улюбленців головною вулицею.',
    [
      c('media_parade', 'Media Team: Film & Share Parade Highlights', 'Медіакоманда: зняти й опублікувати ролик параду', 'Wholesome viral charm (0 AP)', 'Теплий вірусний ефект (0 AP)', {
        requiredRole: 'media_team',
        onSuccess: { members: 22, pop: 10, sat: 8, noteEn: 'A parade of 60 blue axolotls and cats charmed everyone online!', noteUk: 'Парад із десятків аксолотлів і котів розчулив глядачів у мережі!' }
      }),
      c('host_parade', 'Set Up Parade Arch & Fireworks ($60)', 'Поставити святкову арку й феєрверки ($60)', 'Fun wholesome evening', 'Веселий і теплий вечір', {
        costCents: 6000,
        onSuccess: { sat: 8, pop: 5, members: 8, noteEn: 'Fireworks and barking wolves filled spawn with joy!', noteUk: 'Феєрверки й щасливі улюбленці наповнили спавн радістю!' }
      }),
      c('casual_march', 'Announce an Informal Community Walk', 'Оголосити неформальну прогулянку на спавні', 'Free, cozy hangout', 'Безкоштовно, тепла зустріч гравців', {
        onSuccess: { sat: 4, pop: 2, noteEn: 'Players strolled through spawn taking cute group screenshots with their pets.', noteUk: 'Гравці весело прогулялися спавном і зробили спільні скріншоти з улюбленцями.' }
      })
    ]),

  ev('mega_secret_santa', 'seasonal', 15,
    'Mid-Season Gift Exchange Chests', 'Скрині таємного обміну подарунками',
    'Social players set up numbered gift barrels at spawn for an anonymous item exchange.',
    'Гравці встановили пронумеровані діжки на спавні для анонімного обміну подарунками.',
    [
      c('mod_verify_gifts', 'Moderator: Check Barrels Against Coal Pranks', 'Модератор: перевірити подарунки на чесність', 'Every player gets a real gift!', 'Кожен гравець гарантовано отримає гарний подарунок!', {
        requiredRole: 'moderator',
        onSuccess: { sat: 10, pop: 6, members: 10, noteEn: 'Your Moderator ensured every barrel held thoughtful gifts — smiles all around!', noteUk: 'Ваш Модератор перевірив усі діжки — кожен отримав чудовий подарунок!' }
      }),
      c('add_bonus_gifts', 'Slip Cosmetic Badges Into Every Barrel ($90)', 'Додати косметичні значки в кожну діжку ($90)', 'Delights the entire server', 'Приємний сюрприз для всієї спільноти', {
        costCents: 9000,
        onSuccess: { sat: 8, pop: 5, noteEn: 'Players loved finding bonus commemorative badges inside!', noteUk: 'Гравці зраділи бонусним пам’ятним значкам у подарунках!' }
      }),
      c('honor_system', 'Run It on the Honor System', 'Провести обмін на довірі спільноти', 'Free, friendly community tradition', 'Безкоштовно, дружня традиція', {
        onSuccess: { sat: 4, pop: 2, noteEn: 'Nearly everyone left genuine treasures (and only one jokester left a potato).', noteUk: 'Майже всі залишили чудові подарунки — настрій у чаті був святковим.' }
      })
    ]),

  // --- GROWTH / COMMUNITY / ECONOMY / COSTS / STAFF ---
  ev('grow_weekend_free_cosmetic', 'growth', 2,
    'Local Gaming Forum Features Indie Servers', 'Ігровий форум робить добірку українських та інді-серверів',
    'A curated community thread is inviting small-to-midsize Minecraft servers to pitch their world.',
    'Популярна спільнота збирає добірку затишних Minecraft-серверів для рекомендації гравцям.',
    [
      c('media_pitch', 'Media Team: Craft Illustrated Pitch Post', 'Медіакоманда: підготувати яскраву презентацію', 'Top spot in thread, 0 burnout!', 'Топ-позиція в добірці, 0 вигорання!', {
        requiredRole: 'media_team',
        onSuccess: { members: 22, pop: 9, noteEn: 'Your Media Team’s crisp screenshots stood out immediately in the thread!', noteUk: 'Скріншоти й опис від Медіакоманди одразу виділили ваш сервер серед інших!' }
      }),
      c('write_pitch', 'Write a Heartfelt Pitch Yourself', 'Написати щиру презентацію власноруч', 'Free, +5 burnout', 'Безкоштовно, +5 вигорання', {
        burnout: 5,
        onSuccess: { members: 12, pop: 5, noteEn: 'Your authentic story attracted thoughtful survival players.', noteUk: 'Ваша щира розповідь залучила приємних і вдумливих гравців.' }
      }),
      c('skip_forum', 'Skip This Directory', 'Пропустити добірку', 'Save time for upgrades', 'Зберегти час на апгрейди', {
        onSuccess: { noteEn: 'You kept focus on your current worlds.', noteUk: 'Ви зосередились на розвитку наявних світів.' }
      })
    ]),

  ev('grow_streamer_raid', 'growth', 8,
    'Wholesome Streamer Ends Broadcast With a Raid', 'Доброзичливий стример завершив ефір рейдом на ваш сервер',
    'An evening cozy-gaming streamer sent 300 viewers over to try your server right now!',
    'Вечірній стример затишних ігор спрямував 300 глядачів на ваш сервер просто зараз!',
    [
      c('welcome_smooth', 'Keep Doors Wide Open & Greet Chat', 'Гостинно зустріти глядачів у чаті', 'Big growth if stability >= 72%', 'Потужний ріст при стабільності >= 72%', {
        risk: 'medium', needStability: 72,
        onSuccess: { members: 30, pop: 11, cashCents: 16000, noteEn: 'The raid landed on a silky-smooth server — dozens bookmarked your IP!', noteUk: 'Рейд прийшов на стабільний сервер — десятки гравців додали IP в обране!' },
        onFail: { members: 11, pop: 1, stability: -9, noteEn: 'Evening lag slowed logins, though a few friendly visitors stayed.', noteUk: 'Вечірні лаги сповільнили вхід, але кілька глядачів залишилось.' }
      }),
      c('mod_welcome', 'Moderator: Run Smooth Queue & Welcome Tour', 'Модератор: організувати чергу й привітання', 'Safe conversion with zero lag chaos', 'Спокійний прийом новачків без хаосу', {
        requiredRole: 'moderator',
        onSuccess: { members: 26, pop: 10, sat: 6, noteEn: 'Your Moderator greeted every raider smoothly and prevented chat chaos!', noteUk: 'Ваш Модератор організовано зустрів глядачів і підтримав лад у чаті!' }
      })
    ]),

  ev('cost_backup_cloud_deal', 'costs', 6,
    'Off-Site Backup Storage Promo', 'Акція на зовнішнє хмарне сховище для бекапів',
    'A backup provider offers discounted automated off-site world snapshots for the season.',
    'Сервіс резервного копіювання пропонує вигідний тариф на автоматичні зовнішні бекапи світів.',
    [
      c('buy_backup_plan', 'Enable Off-Site Snapshots ($110)', 'Підключити зовнішні бекапи ($110)', 'Higher stability & peace of mind', 'Вища надійність і спокій за світи', {
        costCents: 11000,
        onSuccess: { stability: 7, sat: 4, noteEn: 'Automated off-site backups reassured your veteran builders.', noteUk: 'Зовнішні бекапи додали впевненості ветеранам-будівельникам.' }
      }),
      c('local_only', 'Keep Local Disk Backups Only', 'Залишити локальні бекапи на диску', 'Save cash', 'Зберегти бюджет', {
        onSuccess: { noteEn: 'You kept backup costs minimal on local storage.', noteUk: 'Ви зберегли бюджет, залишившись на локальних копіях.' }
      })
    ]),

  ev('cost_cable_mgmt', 'hardware', 4,
    'Tangled Cables Behind Your Server Desk', 'Плутанина з кабелями за серверним столом',
    'Power strips and Ethernet cables have turned into a dusty nest behind your hosts.',
    'Подовжувачі та мережеві кабелі перетворилися на справжній клубок за вашими серверами.',
    [
      c('organize_cables', 'Buy Cable Tray & Surge Strip ($75)', 'Купити органайзер і мережевий фільтр ($75)', 'Boosts host reliability & condition', 'Покращує стан і надійність обладнання', {
        costCents: 7500,
        onSuccess: { condition: 8, stability: 4, noteEn: 'Clean airflow and labeled cables lowered accidental unplug risks!', noteUk: 'Чиста розводка кабелів покращила обдув і надійність!' }
      }),
      c('tidy_self', 'Untangle Everything Yourself', 'Навести лад із кабелями власноруч', 'Free, +5 burnout', 'Безкоштовно, +5 вигорання', {
        burnout: 5,
        onSuccess: { condition: 5, noteEn: 'An hour of velcro straps made the desk look crisp again.', noteUk: 'Година роботи зі стяжками повернула порядок за столом.' }
      })
    ]),

  ev('don_art_auction', 'donations', 9,
    'Community Cosmetic Cape Design Contest', 'Конкурс фанатських дизайнів косметичних плащів',
    'Talented pixel artists submitted adorable pastel cape designs for supporter rewards.',
    'Талановиті піксель-арт художники надіслали милі дизайни косметичних плащів для підтримки сервера.',
    [
      c('launch_capes', 'Release Community Cosmetic Pack (+$320)', 'Випустити косметичний набір спільноти (+$320)', 'Purely cosmetic, delights supporters!', 'Лише косметика — підписники у захваті!', {
        onSuccess: { cashCents: 32000, sat: 8, pop: 6, noteEn: 'Supporters loved wearing player-designed cosmetic capes!', noteUk: 'Підписники із задоволенням придбали фанатські косметичні плащі!' }
      }),
      c('gift_free_capes', 'Give the Winning Cape Free to Everyone', 'Подарувати плащ-переможець усім гравцям', 'Huge goodwill & popularity boost', 'Потужний заряд лояльності й популярності', {
        onSuccess: { sat: 11, pop: 8, members: 10, noteEn: 'Everyone logged in to claim the free commemorative cape!', noteUk: 'Усі гравці зайшли забрати безкоштовний святковий плащ!' }
      })
    ]),

  ev('don_milestone_coffee', 'donations', 3,
    'Players Chip In for Your Electricity Bill', 'Гравці зібрали донат на оплату світла',
    'Regulars noticed your late-night maintenance and opened a voluntary "keep the lights on" tip jar.',
    'Постійні гравці помітили вашу турботу про сервер і зібрали добровільний донат на хостинг.',
    [
      c('accept_warmly', 'Thank Everyone & Invest in Stability (+$210)', 'Подякувати й вкласти в сервер (+$210)', 'Direct cash boost + gratitude', 'Приємне поповнення бюджету', {
        onSuccess: { cashCents: 21000, sat: 5, burnout: -4, noteEn: 'Community gratitude lifted your spirits and topped up the budget!', noteUk: 'Підтримка спільноти підняла настрій і поповнила бюджет!' }
      }),
      c('host_thankyou', 'Spend Half on Fireworks & Community Night (+$110)', 'Половину витратити на вечір подяки (+$110)', 'Smaller cash gain, bigger growth', 'Менше готівки, але більший ріст спільноти', {
        onSuccess: { cashCents: 11000, sat: 9, pop: 6, members: 8, noteEn: 'A joyful thank-you festival brought the whole server together.', noteUk: 'Святковий вечір подяки згуртував увесь сервер.' }
      })
    ]),

  ev('team_night_shift', 'employees', 6,
    'Team Offers Weekend On-Call Rotation', 'Команда пропонує вихідне чергування',
    'Your staff volunteers to split weekend monitoring so you do not have to watch logs nonstop.',
    'Ваші працівники пропонують розділити чергування на вихідних, щоб ви могли перепочити.',
    [
      c('pay_stipend', 'Approve & Pay Weekend Stipend ($140)', 'Схвалити й виплатити надбавку ($140)', 'Major burnout relief (-18) & +stability', 'Велике зняття втоми (−18) і +стабільність', {
        costCents: 14000,
        onSuccess: { burnout: -18, stability: 7, sat: 5, noteEn: 'A full weekend off left you refreshed while servers purred at 20 TPS!', noteUk: 'Повноцінні вихідні зняли втому, поки команда тримала 20 TPS!' }
      }),
      c('stay_oncall', 'Keep Handling Weekends Yourself', 'Залишити чергування на собі', 'Saves cash, slight fatigue', 'Економить гроші, трохи додає втоми', {
        burnout: 4,
        onSuccess: { stability: 2, noteEn: 'You saved the stipend by covering weekend alerts yourself.', noteUk: 'Ви зекономили кошти, але трохи втомились на вихідних.' }
      })
    ], { prereq: { needsStaff: true } }),

  ev('team_burnout_coffee', 'employees', 2,
    'Late-Night Admin Fatigue Creeps In', 'Накопичилась нічна втома адміністратора',
    'After days of tweaking configs and replying to messages, your focus is starting to slip.',
    'Після кількох днів налаштувань і повідомлень у чаті ви відчуваєте помітну втому.',
    [
      c('take_evening_off', 'Take a Proper Rest Evening', 'Влаштувати повноцінний вечір відпочинку', 'Free, recovers -14 burnout', 'Безкоштовно, знімає −14 вигорання', {
        onSuccess: { burnout: -14, noteEn: 'Stepping away for an evening restored your energy and clarity!', noteUk: 'Спокійний вечір відпочинку повернув сили й ясність думок!' }
      }),
      c('push_configs', 'Push Through & Polish Server Configs', 'Пересилити втому й докрутити конфіги', '+9 burnout, +stability & satisfaction', '+9 вигорання, +стабільність і настрій', {
        burnout: 9,
        onSuccess: { stability: 6, sat: 4, noteEn: 'Your late-night polish paid off, though you need rest soon.', noteUk: 'Нічні правки дали результат, але відпочинок уже на часі.' }
      })
    ]),

  ev('rival_drought', 'rival_closures', 11,
    'Major Regional Network Goes Down for 3 Days', 'Великий сусідній сервер лежить уже 3 дні',
    'A huge rival network suffered a database outage and homeless players are searching for a stable SMP.',
    'У великого конкурента третій день не працює база даних — гравці шукають стабільний SMP.',
    [
      c('media_welcome_ad', 'Media Team: Run Fast "Always-Online" Spotlight', 'Медіакоманда: швидко запустити ролик про ваш аптайм', 'Captures huge wave at 0 AP!', 'Захоплює хвилю гравців за 0 AP!', {
        requiredRole: 'media_team', needStability: 70, risk: 'medium',
        onSuccess: { members: 34, pop: 12, noteEn: 'Dozens of displaced players found a permanent home on your smooth network!', noteUk: 'Десятки гравців знайшли новий дім на вашому стабільному сервері!' },
        onFail: { members: 14, stability: -6, noteEn: 'Extra traffic tested your hardware, though many newcomers still stayed.', noteUk: 'Наплив перевірив залізо на міцність, але чимало новачків залишилось.' }
      }),
      c('open_welcome', 'Post Friendly Open-Door Invite ($70)', 'Опублікувати дружнє запрошення ($70)', 'Steady, polite newcomer wave', 'Спокійна хвиля нових гравців', {
        costCents: 7000,
        onSuccess: { members: 18, pop: 7, noteEn: 'Polite outreach brought grateful players escaping downtime.', noteUk: 'Ввічливе запрошення привело вдячних гравців.' }
      }),
      c('stay_quiet', 'Stay Low-Key', 'Нічого не публікувати', 'Zero risk, gentle trickle', 'Без ризику, легкий приплив', {
        onSuccess: { members: 6, noteEn: 'Word of mouth still brought a handful of refugees.', noteUk: 'Сарафанне радіо все одно привело кількох гравців.' }
      })
    ]),

  ev('rival_pvp_drama', 'new_rivals', 9,
    'Rival Server Poaches Your Best Builder', 'Конкурент намагається переманити топ-будівельника',
    'A flashy new server offered free VIP perks to your community’s most famous architect.',
    'Новий яскравий сервер запропонував безкоштовний VIP найвідомішому архітектору вашої спільноти.',
    [
      c('commission_monument', 'Invite Them to Lead a Spawn Landmark ($100)', 'Запропонувати очолити головну споруду спавну ($100)', 'Keeps your star happy & proud', 'Зберігає зірку й надихає інших', {
        costCents: 10000,
        onSuccess: { sat: 9, pop: 7, members: 10, noteEn: 'They stayed enthusiastically and unveiled a breathtaking new spawn plaza!', noteUk: 'Архітектор із радістю залишився й звів приголомшливу площу спавну!' }
      }),
      c('wish_well', 'Remind Everyone They Are Always Welcome', 'Підтримати вільний вибір і теплу атмосферу', 'Free, respects community freedom', 'Безкоштовно, зберігає повагу', {
        onSuccess: { sat: 4, noteEn: 'Respecting their freedom earned quiet admiration across chat.', noteUk: 'Повага до вибору гравця викликала щиру повагу в чаті.' }
      })
    ]),

  ev('req_seasonal_map', 'requests', 8,
    'Players Ask for a Live Isometric Web Map', 'Гравці просять інтерактивну 3D-мапу світу',
    'Explorers and town mayors want to view their cities from the browser in real time.',
    'Дослідники й мери міст хочуть бачити свої будівлі на інтерактивній веб-мапі в реальному часі.',
    [
      c('setup_map', 'Configure Live Web Map Render ($120)', 'Налаштувати інтерактивну веб-мапу ($120)', 'Big hit for builders & explorers', 'Хіт серед будівельників і дослідників', {
        costCents: 12000,
        onSuccess: { sat: 9, pop: 7, members: 12, noteEn: 'Players spent hours exploring their cities on the live web map!', noteUk: 'Гравці годинами роздивлялися свої міста на живій веб-мапі!' }
      }),
      c('weekly_renders', 'Post Free Weekly Overhead Screenshots', 'Публікувати щотижневі знімки карти безкоштовно', 'Lighter on hardware, nice touch', 'Не навантажує сервер, приємний бонус', {
        onSuccess: { sat: 4, pop: 3, noteEn: 'Weekly map snapshots became a fun Sunday ritual.', noteUk: 'Щотижневі знімки карти стали приємною традицією.' }
      })
    ]),

  ev('req_roleplay_tavern', 'requests', 4,
    'Social Players Want a Spawn Cozy Tavern', 'Гравці просять затишну таверну на спавні',
    'Community regulars want a neutral meeting spot with jukeboxes and bulletin boards.',
    'Гравці хочуть спільне місце зустрічей на спавні з музичними програвачами та дошкою оголошень.',
    [
      c('build_tavern', 'Fund Spawn Tavern & Jukebox Lounge ($85)', 'Збудувати таверну й музичний куточок ($85)', 'Boosts retention & daily hangouts', 'Підвищує утримання й активність у чаті', {
        costCents: 8500,
        onSuccess: { sat: 8, pop: 5, members: 9, noteEn: 'The Spawn Tavern quickly became the liveliest hangout on the server!', noteUk: 'Таверна на спавні миттєво стала найжвавішим місцем сервера!' }
      }),
      c('grant_plot', 'Grant a Free Plot for Players to Build It', 'Виділити ділянку гравцям для спільного будівництва', 'Free grassroots fun', 'Безкоштовна спільна творчість', {
        onSuccess: { sat: 6, pop: 3, noteEn: 'Twelve players collaborated to build a charming rustic tavern!', noteUk: 'Дванадцять гравців разом звели затишну дерев’яну таверну!' }
      })
    ]),

  ev('req_pvp_duel_ring', 'requests', 6,
    'Fighters Ask for a Friendly 1v1 Duel Ring', 'Любителі PvP просять чесну арену для дуелей 1 на 1',
    'Competitive players want an opt-in duel pit with keep-inventory so nobody loses gear.',
    'Любителі боїв просять окрему арену зі збереженням інвентарю, щоб битися без втрати речей.',
    [
      c('build_duel_ring', 'Build Safe Keep-Inventory Duel Arena ($110)', 'Збудувати безпечну арену дуелей ($110)', 'Attracts PvP fans without bothering peaceful players', 'Залучає фанатів PvP без шкоди мирним гравцям', {
        costCents: 11000,
        onSuccess: { members: 15, sat: 7, pop: 6, noteEn: 'Friendly 1v1 brackets drew cheering crowds every evening!', noteUk: 'Дружні дуелі 1 на 1 щовечора збирали вболівальників!' }
      }),
      c('keep_pve', 'Keep World Strictly Cooperative PvE', 'Залишити світ суто мирним PvE', 'Keeps builders relaxed', 'Зберігає спокій для будівельників', {
        onSuccess: { sat: 2, noteEn: 'Peaceful builders appreciated keeping the server relaxed.', noteUk: 'Мирні гравці оцінили спокійний формат виживання.' }
      })
    ]),

  ev('spon_gaming_chair', 'sponsors', 10,
    'Ergonomic Chair Brand Offers Promo Code Deal', 'Бренд ергономічних крісел пропонує партнерство',
    'A well-known hardware/chair brand wants to sponsor a weekend build showcase.',
    'Відомий бренд геймерських крісел хоче проспонсорувати вікенд-виставку будівництва.',
    [
      c('media_sponsor', 'Media Team: Produce Clean Integrated Showcase (+$480)', 'Медіакоманда: зробити органічну інтеграцію (+$480)', 'Top payout & zero player annoyance!', 'Максимальна виплата без роздратування гравців!', {
        requiredRole: 'media_team',
        onSuccess: { cashCents: 48000, pop: 6, sat: 4, noteEn: 'Your Media Team integrated the sponsor seamlessly — great payday and happy viewers!', noteUk: 'Медіакоманда провела інтеграцію максимально делікатно — чудовий дохід і задоволені гравці!' }
      }),
      c('basic_banner', 'Run Simple Weekend Sponsor Banner (+$280)', 'Розмістити короткий спонсорський банер (+$280)', 'Clean extra cash', 'Надійний додатковий дохід', {
        onSuccess: { cashCents: 28000, pop: 1, noteEn: 'The weekend sponsor covered hosting bills cleanly.', noteUk: 'Спонсорський вікенд повністю покрив витрати на хостинг.' }
      }),
      c('decline_chair', 'Keep Everything Sponsor-Free', 'Відмовитись від спонсорства', 'Pure community vibe', 'Чисто фанатська атмосфера', {
        onSuccess: { sat: 3, noteEn: 'Players appreciated an uncluttered community weekend.', noteUk: 'Гравці оцінили відсутність сторонньої реклами.' }
      })
    ]),

  ev('spon_hosting_review', 'sponsors', 13,
    'Tech Blog Wants to Feature Your Infrastructure', 'Технічний блог хоче написати про вашу інфраструктуру',
    'An engineering blog noticed your uptime record and wants a behind-the-scenes case study.',
    'ІТ-блог помітив ваш стабільний аптайм і пропонує написати статтю про вашу серверну архітектуру.',
    [
      c('tech_case_study', 'Technician: Share Real Optimization Benchmarks', 'Технік: поділитися досвідом оптимізації', 'Big credibility + tech players (0 burnout)!', 'Авторитет і технічні гравці (0 вигорання)!', {
        requiredRole: 'technician',
        onSuccess: { members: 22, pop: 10, sat: 5, noteEn: 'The engineering write-up went viral on tech forums and brought veteran engineers!', noteUk: 'Технічна стаття розлетілась по ІТ-спільнотах і привела досвідчених гравців!' }
      }),
      c('write_post_self', 'Write the Architecture Post Yourself', 'Написати статтю про архітектуру власноруч', 'Free, +7 burnout', 'Безкоштовно, +7 вигорання', {
        burnout: 7,
        onSuccess: { members: 14, pop: 7, noteEn: 'Readers loved seeing how you scaled your Minecraft hosting!', noteUk: 'Читачі високо оцінили вашу історію розвитку хостингу!' }
      }),
      c('decline_blog', 'Keep Your Setup Private', 'Не розкривати деталі інфраструктури', 'No effort, no exposure', 'Без зусиль і без розголосу', {
        onSuccess: { noteEn: 'You kept your server architecture private.', noteUk: 'Ви залишили деталі налаштування внутрішньою інформацією.' }
      })
    ]),

  ev('isp_ddos_ransom', 'outages', 15,
    'Troll Threatens Traffic Flood Unless Paid', 'Троль погрожує DDoS-атакою за викуп',
    'An anonymous account messaged Discord threatening to flood your IP unless you send money.',
    'Анонім у Discord погрожує влаштувати DDoS-атаку, якщо ви не заплатите.',
    [
      c('tech_blackhole', 'Technician: Harden Firewall & BGP Scrubbing', 'Технік: увімкнути жорсткий фаєрвол і фільтрацію', 'Crushes the threat for free!', 'Нейтралізує загрозу без витрат!', {
        requiredRole: 'technician',
        onSuccess: { stability: 10, pop: 6, noteEn: 'Your Technician hardened the perimeter — the troll’s flood bounced harmlessly!', noteUk: 'Ваш Технік посилив захист — атака троля навіть не зачепила сервер!' }
      }),
      c('pro_mitigation', 'Activate Pro DDoS Shield ($240)', 'Увімкнути професійний DDoS-захист ($240)', 'Zero downtime, never pay trolls', 'Без простоїв і жодних поступок тролям', {
        costCents: 24000,
        onSuccess: { stability: 8, sat: 4, noteEn: 'Never negotiate with trolls — pro filtering kept 100% uptime.', noteUk: 'Жодних переговорів із тролями — захист втримав 100% аптайму.' }
      }),
      c('ride_it_out', 'Ignore Threat & Monitor Logs', 'Проігнорувати погрозу й стежити за логами', 'Free; medium risk of brief lag', 'Безкоштовно; середній ризик коротких лагів', {
        risk: 'medium', needStability: 75,
        onSuccess: { stability: 2, noteEn: 'It was an empty bluff — nothing happened all week!', noteUk: 'Погроза виявилась порожнім блефом — тиждень пройшов спокійно!' },
        onFail: { stability: -12, sat: -5, noteEn: 'A brief 40-minute flood caused ping spikes before ISP filters kicked in.', noteUk: 'Короткий 40-хвилинний флуд підняв пінг, поки не спрацював фільтр провайдера.' }
      })
    ]),

  ev('hw_psu_coil_whine', 'hardware', 8,
    'Suspicious Power Supply Buzzing', 'Підозрілий писк блока живлення',
    'One of your server PSUs started emitting a faint buzz whenever player count peaks.',
    'Блок живлення одного з хостів почав підозріло гудіти під час пікового онлайну.',
    [
      c('tech_swap_psu', 'Technician: Inspect Rails & Swap Spare Unit ($90)', 'Технік: перевірити лінії й замінити модуль ($90)', 'Prevents sudden crash, restores condition', 'Запобігає аварії й відновлює стан хоста', {
        requiredRole: 'technician', costCents: 9000,
        onSuccess: { condition: 12, stability: 7, noteEn: 'Your Technician swapped the failing capacitor before it could trip the rack!', noteUk: 'Ваш Технік вчасно замінив несправний вузол до того, як хост вимкнувся!' }
      }),
      c('replace_psu_pro', 'Order Certified Replacement PSU ($170)', 'Замовити сертифіковану заміну ($170)', 'Safe proactive replacement', 'Надійна завчасна заміна', {
        costCents: 17000,
        onSuccess: { condition: 10, stability: 5, noteEn: 'Whisper-quiet new power module kept uptime spotless.', noteUk: 'Тихий новий модуль живлення забезпечив бездоганний аптайм.' }
      }),
      c('wait_psu', 'Keep Running and Monitor', 'Поспостерігати ще тиждень', 'Free; risky if hardware is worn', 'Безкоштовно; ризик збою при зносі', {
        risk: 'medium', needStability: 74,
        onSuccess: { condition: -4, noteEn: 'Just harmless coil whine — it held steady all week.', noteUk: 'Це був лише нешкідливий писк дроселів — усе витримало.' },
        onFail: { condition: -15, stability: -10, noteEn: 'A sudden voltage dip rebooted the host mid-evening!', noteUk: 'Раптове просідання напруги перезавантажило хост серед вечора!' }
      })
    ]),

  ev('mega_obsidian_castle', 'megaprojects', 12,
    'Guild Unveils a Floating Sky Citadel', 'Гільдія відкрила летючу небесну цитадель',
    'Thirty builders spent a month constructing a breathtaking floating archipelago above spawn.',
    'Тридцять будівельників місяць зводили приголомшливий летючий архіпелаг у небі над спавном.',
    [
      c('media_flythrough', 'Media Team: Film Sunset Elytra Flythrough', 'Медіакоманда: зняти проліт цитаделлю на заході сонця', 'Huge viral showcase (0 AP)', 'Потужний вірусний ролик (0 AP)', {
        requiredRole: 'media_team',
        onSuccess: { members: 32, pop: 13, sat: 9, noteEn: 'The sunset sky-citadel flythrough became your most-watched video ever!', noteUk: 'Проліт небесною цитаделлю став найпопулярнішим відео вашого проєкту!' }
      }),
      c('opening_fireworks', 'Sponsor Sky-Citadel Grand Opening ($110)', 'Проспонсорувати відкриття цитаделі ($110)', 'Celebration boosts morale & joins', 'Свято піднімає настрій і приводить гравців', {
        costCents: 11000,
        onSuccess: { members: 16, pop: 8, sat: 8, noteEn: 'Fireworks lit up the sky citadel as players toured every bridge.', noteUk: 'Феєрверки освітили небесну цитадель під час святкової екскурсії.' }
      }),
      c('pin_showcase', 'Spotlight Citadel Screenshots in Chat', 'Закріпити скріншоти цитаделі в оголошеннях', 'Free recognition for the guild', 'Безкоштовна подяка гільдії будівельників', {
        onSuccess: { sat: 5, pop: 3, members: 5, noteEn: 'The guild beamed with pride seeing their sky citadel featured in announcements.', noteUk: 'Гільдія пишалася, побачивши свою цитадель у головних оголошеннях.' }
      })
    ]),

  ev('grow_coop_school_club', 'growth', 7,
    'High School Coding Club Wants a Modded Weekend', 'Шкільний клуб програмування просить модовий вікенд',
    'A teacher asks if 20 students can run a weekend redstone & automation workshop on your server.',
    'Викладач запитує, чи можуть 20 учнів провести вікенд-воркшоп із редстоуну й автоматизації на вашому сервері.',
    [
      c('welcome_club', 'Welcome the Club & Prepare Sandbox Zone ($80)', 'Прийняти клуб і виділити зону для експериментів ($80)', 'Great goodwill & loyal new engineers!', 'Чудова репутація й віддані гравці-інженери!', {
        costCents: 8000,
        onSuccess: { members: 20, pop: 9, sat: 7, noteEn: 'The students loved the workshop and half of them became regulars!', noteUk: 'Учні в захваті від воркшопу — половина з них стала постійними гравцями!' }
      }),
      c('mod_host_club', 'Moderator: Supervise Student Workshop', 'Модератор: супроводжувати воркшоп клубу', 'Zero cost, smooth supervision!', 'Без витрат і з чудовою організацією!', {
        requiredRole: 'moderator',
        onSuccess: { members: 22, pop: 10, sat: 8, noteEn: 'Your Moderator guided the whole workshop smoothly — teachers thanked you publicly!', noteUk: 'Ваш Модератор блискуче провів воркшоп — викладачі публічно подякували серверу!' }
      }),
      c('decline_club', 'Politely Decline This Week', 'Чемно відмовити цього тижня', 'No extra load', 'Без додаткового навантаження', {
        onSuccess: { noteEn: 'You kept server load predictable for existing regulars.', noteUk: 'Ви зберегли звичне навантаження для постійних гравців.' }
      })
    ]),

  ev('out_mod_version_mismatch', 'outages', 6,
    'Clients Can’t Join After Modpack Minor Bump', 'Гравці не можуть зайти після мінорного оновлення збірки',
    'An upstream mod bumped a protocol version overnight, showing mismatch errors on login.',
    'Один із модів уночі змінив протокол, і в частини гравців з’явилась помилка версії при вході.',
    [
      c('tech_hotfix', 'Technician: Pin Compatible Version & Push Pack Guide', 'Технік: зафіксувати сумісну версію й оновити інструкцію', 'Fast 0-burnout recovery', 'Швидке виправлення без вигорання', {
        requiredRole: 'technician',
        onSuccess: { stability: 8, sat: 6, noteEn: 'Your Technician pinned the clean build in minutes — logins flowed smoothly!', noteUk: 'Ваш Технік за хвилини зафіксував стабільну версію — вхід запрацював без збоїв!' }
      }),
      c('pin_self', 'Fix Version Pin & Post Notice Yourself', 'Виправити версію й написати інструкцію власноруч', 'Free, +6 burnout', 'Безкоштовно, +6 вигорання', {
        burnout: 6,
        onSuccess: { stability: 5, sat: 2, noteEn: 'You resolved the version mismatch before evening peak.', noteUk: 'Ви встигли виправити несумісність до вечірнього піку.' }
      })
    ], { prereq: { needsModded: true } }),

  ev('don_server_birthday_cake', 'donations', 18,
    'Long-Time Regulars Organize Anniversary Fundraiser', 'Ветерани влаштували святковий збір до річниці',
    'Your earliest players pooled donations and pixel-art cards to celebrate your hosting journey.',
    'Найперші гравці зібрали донати та піксельні листівки, щоб привітати проєкт із розвитком.',
    [
      c('reinvest_anniv', 'Celebrate Together & Bank Hosting Fund (+$380)', 'Відсвяткувати разом і поповнити фонд хостингу (+$380)', 'Big cash & morale boost', 'Чудове поповнення бюджету й настрою', {
        onSuccess: { cashCents: 38000, sat: 10, pop: 8, burnout: -6, noteEn: 'A heartfelt anniversary night reminded everyone why this server is special!', noteUk: 'Тепла річниця нагадала кожному, чому цей сервер став улюбленим!' }
      }),
      c('throw_mega_gala', 'Throw Free Cosmetic Gala for All Players (+$160)', 'Влаштувати великий фестиваль із косметикою (+$160)', 'Smaller cash, huge community wave', 'Менше готівки, але потужний ріст спільноти', {
        onSuccess: { cashCents: 16000, sat: 12, pop: 11, members: 18, noteEn: 'Everyone invited their friends to the anniversary celebration!', noteUk: 'Гравці покликали друзів на свято — онлайн побив рекорди!' }
      })
    ]),

  ev('cost_ups_battery_test', 'hardware', 14,
    'Scheduled Backup Power (UPS) Battery Self-Test', 'Планова перевірка батарей резервного живлення (UPS)',
    'Your battery backup diagnostic recommends cycling and recalibrating power cells.',
    'Діагностика резервного живлення радить провести профілактику та калібрування батарей.',
    [
      c('tech_calibrate', 'Technician: Perform Zero-Downtime Calibration', 'Технік: провести калібрування без простою', 'Free condition & stability boost!', 'Безкоштовне покращення стану й стабільності!', {
        requiredRole: 'technician',
        onSuccess: { condition: 10, stability: 7, noteEn: 'Your Technician calibrated every UPS module without dropping a single player!', noteUk: 'Ваш Технік відкалібрував ДБЖ без жодного розриву з’єднання!' }
      }),
      c('buy_cells', 'Replace Aging Battery Pack ($130)', 'Замінити зношений блок батарей ($130)', 'Restores full outage protection', 'Повертає повний захист від відключень', {
        costCents: 13000,
        onSuccess: { condition: 9, stability: 5, noteEn: 'Fresh UPS batteries keep your racks ready for any storm.', noteUk: 'Нові батареї ДБЖ надійно захистять сервери в негоду.' }
      }),
      c('defer_test', 'Snooze Reminder for Now', 'Відкласти перевірку на потім', 'Free; minor wear', 'Безкоштовно; легкий знос', {
        onSuccess: { condition: -3, noteEn: 'You postponed the battery check until next month.', noteUk: 'Ви перенесли перевірку батарей на пізніше.' }
      })
    ]),

  ev('mod_skin_contest', 'seasonal', 4,
    'Community Costume & Skin Runway Night', 'Вечірній конкурс скінів і костюмів на спавні',
    'Social players built a red-carpet stage at spawn and want an official judge panel.',
    'Гравці збудували подіум із червоною доріжкою на спавні й просять провести офіційний конкурс скінів.',
    [
      c('mod_judge', 'Moderator: Run Smooth Runway & Community Voting', 'Модератор: провести шоу й голосування спільноти', 'Zero cost, big satisfaction boost!', 'Без витрат, потужний ріст настрою!', {
        requiredRole: 'moderator',
        onSuccess: { sat: 9, pop: 7, members: 12, noteEn: 'Your Moderator ran the runway smoothly — players posted dozens of screenshots!', noteUk: 'Ваш Модератор чудово провів конкурс — гравці засипали чат скріншотами!' }
      }),
      c('media_recap_skins', 'Media Team: Film Runway Montage Short', 'Медіакоманда: змонтувати яскравий ролик із конкурсу', 'Attracts creative newcomers (0 AP)', 'Залучає творчих новачків (0 AP)', {
        requiredRole: 'media_team',
        onSuccess: { members: 20, pop: 9, sat: 6, noteEn: 'The skin-runway highlight reel drew creative builders to your server!', noteUk: 'Яскравий ролик із подіуму привів на сервер нових творчих гравців!' }
      }),
      c('judge_self', 'Host & Judge the Runway Yourself', 'Особисто провести й оцінити конкурс', 'Free, +6 burnout, fun vibes', 'Безкоштовно, +6 вигорання, весела атмосфера', {
        burnout: 6,
        onSuccess: { sat: 7, pop: 4, noteEn: 'Players cheered your witty runway commentary!', noteUk: 'Гравці аплодували вашим дотепним коментарям на подіумі!' }
      })
    ]),

  ev('out_world_seed_leak', 'disputes', 10,
    'Someone Cracked & Posted Your World Seed', 'Хтось підібрав і злив сід вашого світу',
    'A player used seed-cracking tools to find every nearby slime chunk and buried treasure.',
    'Один із гравців підібрав сід карти й почав масово знаходити всі скарби й структури.',
    [
      c('mod_fair_rules', 'Moderator: Ban Seed-Cracking & Refresh Unexplored Structures', 'Модератор: заборонити сід-крекінг і навести порядок', 'Restores exploration excitement', 'Повертає інтерес до чесного дослідження', {
        requiredRole: 'moderator',
        onSuccess: { sat: 8, pop: 4, noteEn: 'Your Moderator enforced fair-exploration rules cleanly!', noteUk: 'Ваш Модератор швидко відновив чесні правила дослідження!' }
      }),
      c('custom_loot', 'Add Custom Hand-Placed Treasure Chests ($95)', 'Розмістити унікальні приховані скарби ($95)', 'Beats seed-crackers completely!', 'Зводить сід-крекінг нанівець!', {
        costCents: 9500,
        onSuccess: { sat: 9, pop: 6, members: 8, noteEn: 'Explorers cheered discovering hand-crafted mystery chests!', noteUk: 'Дослідники в захваті від пошуку справжніх унікальних скарбів!' }
      }),
      c('publish_seed', 'Make the Seed Public for Everyone', 'Відкрити сід для всіх гравців', 'Levels the playing field for free', 'Вирівнює умови для кожного безкоштовно', {
        onSuccess: { sat: 2, noteEn: 'Making the seed public ended the unfair advantage immediately.', noteUk: 'Публікація сіду миттєво прибрала нечесну перевагу.' }
      })
    ]),

  ev('grow_weekend_smp_marathon', 'youtubers', 12,
    '24-Hour Cozy Building Streamathon', '24-годинний марафон будівництва на стримі',
    'Two friendly Twitch streamers want to build an entire harbor city on your server over 24 hours.',
    'Двоє дружніх стримерів хочуть за 24 години збудувати ціле портове місто на вашому сервері.',
    [
      c('media_promo_stream', 'Media Team: Co-Promote Streamathon Clips Live', 'Медіакоманда: публікувати нарізки марафону в реальному часі', 'Massive exposure & 0 burnout!', 'Потужне охоплення без вигорання!', {
        requiredRole: 'media_team', needStability: 70, risk: 'medium',
        onSuccess: { members: 36, pop: 14, cashCents: 24000, noteEn: 'Live streamathon clips pulled viewers in around the clock!', noteUk: 'Нарізки марафону приводили глядачів на сервер цілу добу!' },
        onFail: { members: 16, pop: 4, stability: -7, noteEn: 'Peak hours got bumpy, though the finished harbor still wowed everyone.', noteUk: 'У пік трохи підлагувало, але готовий порт усе одно вразив усіх.' }
      }),
      c('tech_watch_stream', 'Technician: Keep Dedicated Monitoring During Stream', 'Технік: забезпечити виділений моніторинг на 24 год', 'Guaranteed buttery 20 TPS showcase!', 'Гарантовано плавні 20 TPS увесь марафон!', {
        requiredRole: 'technician',
        onSuccess: { members: 28, pop: 11, stability: 8, noteEn: 'Your Technician kept TPS locked at 20.0 through all 24 hours!', noteUk: 'Ваш Технік тримав ідеальні 20.0 TPS усі 24 години ефіру!' }
      }),
      c('cheer_them_on', 'Welcome Them & Let the Stream Roll', 'Привітати стримерів і дати їм повну свободу', 'Free, solid organic growth', 'Безкоштовно, приємний органічний ріст', {
        risk: 'medium', needStability: 68,
        onSuccess: { members: 18, pop: 8, noteEn: 'The harbor city turned out gorgeous and attracted cozy builders.', noteUk: 'Портове місто вийшло казковим і залучило нових будівельників.' },
        onFail: { members: 8, stability: -6, noteEn: 'Crowds gathered around the streamers, causing mild tick dips.', noteUk: 'Натовп глядачів біля стримерів трохи просадив тіки.' }
      })
    ]),

  ev('isp_peering_upgrade', 'internet', 16,
    'New European & Ukrainian IXP Peering Route Opens', 'Відкрився прямий канал пірингу з Європою та Україною',
    'Your hosting ISP added a direct low-latency gaming exchange route for Minecraft traffic.',
    'Ваш провайдер відкрив прямий низьколатентний ігровий маршрут для трафіку Minecraft.',
    [
      c('tech_bgp', 'Technician: Switch Routing Tables Immediately', 'Технік: перемкнути маршрутизацію без простою', 'Free permanent-feel ping drop & stability!', 'Безкоштовне зниження пінгу та +стабільність!', {
        requiredRole: 'technician',
        onSuccess: { stability: 9, sat: 7, pop: 5, noteEn: 'Your Technician activated the new route — players cheered 15 ms lower ping!', noteUk: 'Ваш Технік увімкнув новий маршрут — гравці зраділи зниженню пінгу на 15 мс!' }
      }),
      c('pay_peering', 'Activate Priority Peering Tier ($120)', 'Підключити пріоритетний піринг ($120)', 'Smoother PvP & combat feel', 'Плавніший PvP і миттєвий відгук', {
        costCents: 12000,
        onSuccess: { stability: 7, sat: 6, members: 10, noteEn: 'Crisp low ping attracted competitive players from across the region.', noteUk: 'Низький пінг привернув гравців з усього регіону.' }
      }),
      c('keep_standard_route', 'Stay on Standard ISP Routing', 'Залишитися на стандартному маршруті', 'Free, zero disruption', 'Безкоштовно, без змін у мережі', {
        onSuccess: { noteEn: 'Connections remained steady on your existing ISP route.', noteUk: 'З’єднання залишилося стабільним на поточному маршруті.' }
      })
    ])
];
