/**
 * Hiko Server Tycoon v0.2.0 — 105 Genuinely Distinct Random Decision Event Scenarios.
 *
 * Themes covered (18):
 * 1. youtubers  2. tiktok  3. mc_updates  4. outages  5. hardware  6. growth
 * 7. rival_close  8. rival_new  9. disputes  10. mod_releases  11. seasonal
 * 12. team  13. isp  14. costs  15. sponsors  16. requests  17. megaprojects  18. donations
 *
 * Every scenario has 2–3 distinct tradeoffs resolved deterministically from
 * current state (stability, hardware, team, difficulty) + seeded PRNG.
 * Random decision events NEVER consume the 30-day per-server custom community event cooldown.
 */

import { EXTRA_RANDOM_EVENTS } from './events-expansion.js';

function c(id, en, uk, hintEn, hintUk, opts = {}) {
  return {
    id,
    en,
    uk,
    hintEn,
    hintUk,
    costCents: opts.costCents || 0,
    burnout: opts.burnout || 0,
    risk: opts.risk || 'low', // 'low' | 'medium' | 'high'
    needStability: opts.needStability || 0, // threshold for best outcome
    needRole: opts.needRole || opts.requiredRole || null, // 'technician' | 'media_team' | 'moderator'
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
    cooldownWeeks: extra.cooldownWeeks ?? 14,
    weight: extra.weight ?? 10,
    prereq: extra.prereq || null,
    en: { title: enT, desc: enD },
    uk: { title: ukT, desc: ukD },
    choices
  };
}

export const RANDOM_EVENTS = [
  // =========================================================================
  // 1. POPULAR YOUTUBERS (6)
  // =========================================================================
  ev('yt_series_offer', 'youtubers', 2,
    'YouTuber Wants to Film a Survival Series', 'Ютубер хоче зняти серіал на сервері',
    'A 120K-subscriber Minecraft creator asks to film a 3-episode survival series on your world this week.',
    'Креатор зі 120 тис. підписників пропонує зняти 3 серії виживання на вашому сервері цього тижня.',
    [
      c('accept_now', 'Accept Immediately', 'Прийняти одразу', 'Big traffic spike; risky if stability < 72%', 'Великий наплив; ризик при стабільності < 72%', {
        risk: 'high', needStability: 72,
        onSuccess: { members: 26, pop: 11, cashCents: 18000, noteEn: 'The YouTube series blew up smoothly and drew 26 eager players!', noteUk: 'Серіал пройшов чудово й привів 26 нових гравців!' },
        onFail: { members: 10, pop: -6, stability: -10, noteEn: 'Viewers flooded in, but lag marred the episode.', noteUk: 'Глядачі ринули на сервер, але лаги зіпсували враження.' }
      }),
      c('prep_infra', 'Prep Hardware First ($220)', 'Підготувати сервер ($220)', 'Safer capacity & higher chance of hit episode', 'Вища стабільність і шанс на хітовий випуск', {
        costCents: 22000, risk: 'low', needStability: 48,
        onSuccess: { members: 32, pop: 14, stability: 4, noteEn: 'Zero-lag showcase! Viewers praised how smooth the server felt.', noteUk: 'Жодного лагу! Глядачі високо оцінили стабільність сервера.' },
        onFail: { members: 16, pop: 5, noteEn: 'Solid episode with modest new joins.', noteUk: 'Непоганий випуск із помірним припливом гравців.' }
      }),
      c('decline', 'Politely Decline', 'Чемно відмовити', 'No risk, focus on core regulars', 'Без ризику, фокус на постійних гравцях', {
        onSuccess: { sat: 3, burnout: -2, noteEn: 'Regulars appreciated keeping the server calm and lag-free.', noteUk: 'Постійні гравці оцінили спокійну гру без перевантаження.' }
      })
    ]),

  ev('yt_100_players', 'youtubers', 6,
    '"100 Players Simulate a Civilization" Pitch', 'Ідея відео «100 гравців будують цивілізацію»',
    'A famous documentary-style YouTuber wants to host a one-night 100-player civilization experiment.',
    'Відомий документаліст пропонує провести одноразовий експеримент зі 100 гравцями.',
    [
      c('host_live', 'Host the Mega Event ($350)', 'Провести мега-івент ($350)', 'Massive exposure if stability >= 78%', 'Величезне охоплення при стабільності >= 78%', {
        costCents: 35000, risk: 'high', needStability: 78,
        onSuccess: { members: 48, pop: 16, cashCents: 45000, noteEn: 'The civilization documentary hit trending and surged community growth!', noteUk: 'Відео потрапило в тренди й принесло хвилю нових гравців!' },
        onFail: { members: 12, pop: -8, stability: -14, noteEn: 'The server buckled under 100 players mid-recording.', noteUk: 'Сервер не витримав 100 гравців під час запису.' }
      }),
      c('smaller_cast', 'Propose a 40-Player Edition ($120)', 'Запропонувати формат на 40 гравців ($120)', 'Balanced showcase with low crash risk', 'Збалансований формат із низьким ризиком', {
        costCents: 12000, risk: 'low', needStability: 55,
        onSuccess: { members: 22, pop: 9, noteEn: 'A tight 40-player story ran cleanly and brought loyal newcomers.', noteUk: 'Камерний формат на 40 гравців пройшов стабільно й залучив новачків.' }
      }),
      c('pass', 'Pass on the Pitch', 'Відмовитись', 'Save money & avoid peak stress', 'Зберегти кошти та стабільність', {
        onSuccess: { noteEn: 'You skipped the civilization event to keep weekly operations steady.', noteUk: 'Ви пропустили подію, зберігши стабільність серверів.' }
      })
    ], { prereq: { minMembers: 20 } }),

  ev('yt_unannounced_visit', 'youtubers', 3,
    'Surprise Creator Livestream', 'Несподіваний стрим відомого креатора',
    'A mid-sized streamer just joined your public server live with 900 viewers watching chat!',
    'Стример із 900 глядачами щойно зайшов на ваш сервер у прямому ефірі!',
    [
      c('welcome_tour', 'Lead a Live Server Tour', 'Провести екскурсію сервером у прямому ефірі', '+8 burnout, great personal impression', '+8 вигорання, чудове особисте враження', {
        burnout: 8, risk: 'low', needStability: 60,
        onSuccess: { members: 20, pop: 10, sat: 5, noteEn: 'Chat loved your live tour of player builds!', noteUk: 'Чат у захваті від вашої екскурсії по будівлях!' },
        onFail: { members: 8, pop: 2, noteEn: 'Lag hiccups interrupted the tour, though some viewers stayed.', noteUk: 'Кілька лагів завадили туру, але частина глядачів залишилась.' }
      }),
      c('boost_temp', 'Rent Emergency Burst Bandwidth ($150)', 'Орендувати додатковий канал ($150)', 'Prevents ping spikes during stream', 'Запобігає стрибкам пінгу під час стриму', {
        costCents: 15000, risk: 'low',
        onSuccess: { members: 18, pop: 8, stability: 6, noteEn: 'Crisp ping all stream long impressed viewers.', noteUk: 'Стабільний низький пінг приємно вразив глядачів.' }
      }),
      c('let_organic', 'Let Community Handle It', 'Довірити спільноті', 'Free; relies on current satisfaction', 'Безкоштовно; залежить від настрою гравців', {
        risk: 'medium', needStability: 68,
        onSuccess: { members: 12, pop: 6, noteEn: 'Friendly regulars welcomed the streamer naturally.', noteUk: 'Дружні гравці тепло зустріли стримера.' },
        onFail: { pop: -4, sat: -4, noteEn: 'Stream snipers briefly disrupted the broadcast.', noteUk: 'Стримснайпери трохи зіпсували ефір.' }
      })
    ]),

  ev('yt_drama_review', 'youtubers', 8,
    'Critical Server Review Video', 'Критичний огляд вашого сервера на YouTube',
    'A blunt reviewer posted a video pointing out spawn clutter and occasional evening TPS dips.',
    'Оглядач випустив критичне відео про перевантажений спавн і вечірні просідання TPS.',
    [
      c('fix_public', 'Publish Transparent Fix Plan ($180)', 'Опублікувати план виправлень ($180)', 'Turns critique into trust', 'Перетворює критику на довіру', {
        costCents: 18000, burnout: 6,
        onSuccess: { pop: 7, sat: 8, stability: 6, noteEn: 'Players praised your fast, honest response to the review.', noteUk: 'Спільнота високо оцінила вашу швидку й чесну реакцію.' }
      }),
      c('invite_collab', 'Invite Reviewer Back After Tuning', 'Запросити оглядача повторно після тюнінгу', 'Free, +10 burnout; risky if lag persists', 'Безкоштовно, +10 вигорання; ризик при лагах', {
        burnout: 10, risk: 'medium', needStability: 75,
        onSuccess: { members: 16, pop: 11, noteEn: 'The follow-up review called your server a comeback story!', noteUk: 'Повторний огляд відзначив вражаюче покращення сервера!' },
        onFail: { pop: -7, sat: -5, noteEn: 'The follow-up still caught lag spikes.', noteUk: 'Під час повторного візиту лаги все ще залишилися.' }
      }),
      c('ignore_vid', 'Ignore the Video', 'Проігнорувати відео', 'No cost, mild reputation dip', 'Без витрат, невелике падіння репутації', {
        onSuccess: { pop: -5, sat: -2, noteEn: 'Buzz faded after a week, leaving a minor reputation dent.', noteUk: 'Хвиля критики минула, залишивши легкий слід на репутації.' }
      })
    ]),

  ev('yt_redstone_showcase', 'youtubers', 5,
    'Technical YouTuber Features a Player Farm', 'Технічний ютубер показав ферму вашого гравця',
    'A famous redstone channel showcased an enormous contraption built on your server.',
    'Відомий редстоун-канал показав гігантську ферму, збудовану на вашому сервері.',
    [
      c('embrace_eng', 'Feature Engineers & Tune Ticks ($140)', 'Підтримати інженерів і налаштувати тіки ($140)', 'Attracts dedicated tech fans', 'Залучає відданих інженерів', {
        costCents: 14000,
        onSuccess: { members: 18, pop: 8, sat: 4, noteEn: 'Redstone fans flocked in to inspect the contraption.', noteUk: 'Фанати редстоуну завітали подивитися на механізм.' }
      }),
      c('cap_farms', 'Set Polite Farm Size Guidelines', 'Ввести розумні ліміти на ферми', 'Protects TPS, slightly cools engineer hype', 'Захищає TPS, трохи стримує інженерів', {
        onSuccess: { stability: 8, sat: -2, members: 6, noteEn: 'Server stayed buttery smooth at 20 TPS.', noteUk: 'Сервер зберіг стабільні 20 TPS.' }
      })
    ]),

  ev('yt_charity_stream', 'youtubers', 10,
    'Charity Marathon Collaboration', 'Благодійний марафон із креаторами',
    'Three wholesome creators want to co-host a weekend charity build-a-thon on your network.',
    'Троє креаторів пропонують провести благодійний вікенд будівництва на вашій мережі.',
    [
      c('sponsor_match', 'Match Donations ($400)', 'Подвоїти збір ($400)', 'Major reputation & goodwill boost', 'Сильне зростання репутації та лояльності', {
        costCents: 40000,
        onSuccess: { members: 24, pop: 14, sat: 10, noteEn: 'The charity build-a-thon became a cherished community milestone!', noteUk: 'Благодійний марафон став легендарною подією спільноти!' }
      }),
      c('host_free', 'Provide Free Server Hosting Only', 'Надати безкоштовний хостинг', '+5 burnout, solid goodwill', '+5 вигорання, гарна репутація', {
        burnout: 5,
        onSuccess: { members: 14, pop: 8, sat: 5, noteEn: 'Viewers appreciated your community support.', noteUk: 'Глядачі подякували за підтримку доброї справи.' }
      })
    ]),

  // =========================================================================
  // 2. VIRAL TIKTOK / SHORTS (6)
  // =========================================================================
  ev('tt_funny_clip', 'tiktok', 1,
    'Player Clip Goes Viral on TikTok', 'Смішний кліп гравця завірусився у TikTok',
    'A 12-second clip of a creeper ruining a wedding on your server just hit 400K views!',
    '12-секундний ролик, де кріпер зірвав весілля на сервері, набрав 400 тис. переглядів!',
    [
      c('pin_ip', 'Reply With Server Invite & Welcome Kit', 'Додати запрошення та вітальний бонус', 'Max newcomer wave; tests capacity', 'Максимум новачків; перевірка потужності', {
        risk: 'medium', needStability: 65,
        onSuccess: { members: 24, pop: 10, noteEn: 'TikTok viewers poured in laughing and stayed to play!', noteUk: 'Глядачі з TikTok завітали на сервер і залишилися грати!' },
        onFail: { members: 10, pop: 2, stability: -8, noteEn: 'Lots of curious visitors arrived, causing brief queue lag.', noteUk: 'Хвиля відвідувачів спричинила короткі лаги.' }
      }),
      c('part_two', 'Film a Quick Part-2 Follow-up', 'Зняти швидке продовження', '+6 burnout, keeps trend alive', '+6 вигорання, продовжує тренд', {
        burnout: 6,
        onSuccess: { members: 19, pop: 9, cashCents: 12000, noteEn: 'Part 2 kept the momentum rolling all week!', noteUk: 'Друга частина втримала інтерес увесь тиждень!' }
      }),
      c('chill', 'Enjoy the Organic Mention', 'Залишити органічний ріст', 'Zero effort, gentle growth', 'Без зусиль, спокійне зростання', {
        onSuccess: { members: 9, pop: 5, noteEn: 'A steady trickle of friendly newcomers joined.', noteUk: 'Приєдналася невелика хвиля дружніх новачків.' }
      })
    ]),

  ev('tt_parkour_trend', 'tiktok', 3,
    'Short-Form Parkour Trend', 'Тренд коротких паркур-відео',
    'Minecraft Shorts with rapid parkour commentary are dominating feeds this week.',
    'Короткі Minecraft-відео з динамічним паркуром зараз на піку алгоритмів.',
    [
      c('build_course', 'Build a Signature Spawn Parkour ($90)', 'Збудувати фірмовий паркур ($90)', 'Great for TikTok clips & casuals', 'Чудово для кліпів і казуалів', {
        costCents: 9000, burnout: 4,
        onSuccess: { members: 15, pop: 7, sat: 4, noteEn: 'Players recorded dozens of parkour clips at spawn!', noteUk: 'Гравці записали десятки кліпів на новому паркурі!' }
      }),
      c('skip_trend', 'Skip the Trend', 'Пропустити тренд', 'Save AP & cash', 'Зберегти ресурси', {
        onSuccess: { noteEn: 'You kept focus on core survival improvements.', noteUk: 'Ви зосередилися на головних покращеннях сервера.' }
      })
    ]),

  ev('tt_fake_rumor', 'tiktok', 6,
    'Clickbait Short Spreads Rumor', 'Клікбейтний ролик поширив чутку',
    'A viral Short falsely claimed your server is resetting its world tomorrow.',
    'Вірусний ролик помилково заявив, що ваш сервер завтра вайпає світ.',
    [
      c('debunk_fast', 'Post Clear Debunk + Mini-Gift ($80)', 'Опублікувати спростування + міні-подарунок ($80)', 'Stops panic and reassures regulars', 'Зупиняє паніку й заспокоює гравців', {
        costCents: 8000,
        onSuccess: { sat: 6, pop: 4, noteEn: 'Players laughed off the rumor and stayed logged in.', noteUk: 'Гравці заспокоїлися й залишилися онлайн.' }
      }),
      c('plain_notice', 'Post a Simple Discord Notice', 'Опублікувати коротке оголошення', 'Free; some casuals still confused', 'Безкоштовно; частина гравців ще сумнівається', {
        onSuccess: { sat: -3, members: -3, noteEn: 'Most regulars saw the notice, though a few paused playing.', noteUk: 'Більшість побачила пост, але кілька гравців тимчасово пішли.' }
      })
    ]),

  ev('tt_timelapse', 'tiktok', 4,
    'Mega-Base Timelapse Blows Up', 'Таймлапс мега-бази набрав перегляди',
    'A builder on your server shared a mesmerizing castle timelapse on Shorts.',
    'Будівельник з вашого сервера виклав вражаючий таймлапс замку у Shorts.',
    [
      c('spotlight_builder', 'Reward Builder & Boost Post ($120)', 'Нагородити автора і підсилити пост ($120)', 'Big surge of builders', 'Велика хвиля будівельників', {
        costCents: 12000,
        onSuccess: { members: 20, pop: 9, sat: 6, noteEn: 'Creative builders joined hoping to showcase their own towns!', noteUk: 'Творчі будівельники приєдналися, щоб показати власні проєкти!' }
      }),
      c('repost_free', 'Repost on Community Channels', 'Поділитися у каналах спільноти', 'Free moderate boost', 'Безкоштовне помірне зростання', {
        onSuccess: { members: 10, pop: 5, sat: 3, noteEn: 'Warm community pride lifted retention.', noteUk: 'Гордість за спільноту підняла утримання.' }
      })
    ]),

  ev('tt_music_sync', 'tiktok', 7,
    'Note-Block Concert Clip', 'Вірусний концерт на нотних блоках',
    'Players synchronized 200 note blocks for a live song and clipped it for TikTok.',
    'Гравці синхронізували 200 нотних блоків для концерту й зняли кліп для TikTok.',
    [
      c('encore_night', 'Host an Official Encore Night ($100)', 'Провести офіційний вечір на біс ($100)', 'Social & casual retention boost', 'Підсилює соціальних і казуальних гравців', {
        costCents: 10000,
        onSuccess: { members: 16, sat: 8, pop: 7, noteEn: 'The encore concert filled the town square!', noteUk: 'Повторний концерт зібрав аншлаг на площі!' }
      }),
      c('feature_clip', 'Share the Clip Only', 'Просто поширити кліп', 'Free small bump', 'Безкоштовний легкий бонус', {
        onSuccess: { members: 7, pop: 4, noteEn: 'Viewers enjoyed the wholesome server vibe.', noteUk: 'Глядачам сподобалася тепла атмосфера сервера.' }
      })
    ]),

  ev('tt_algorithm_dip', 'tiktok', 9,
    'Short-Form Algorithm Shift', 'Зміна алгоритмів коротких відео',
    'Short-form platforms tweaked discovery this week; quick clips are getting fewer impressions.',
    'Платформи коротких відео змінили алгоритми — охоплення швидких роликів тимчасово впало.',
    [
      c('pivot_long', 'Publish a Deeper Showcase Video ($150)', 'Зняти глибший оглядовий ролик ($150)', 'Stronger retention than quick clips', 'Краще утримання, ніж у коротких роликів', {
        costCents: 15000,
        onSuccess: { members: 14, pop: 6, sat: 4, noteEn: 'Long-form viewers converted into loyal community members.', noteUk: 'Глядачі довгого відео стали лояльними учасниками.' }
      }),
      c('ride_it_out', 'Wait Out the Algorithm Dip', 'Перечекати спад алгоритмів', 'Save cash; slight popularity pause', 'Зберегти кошти; невелика пауза в зростанні', {
        onSuccess: { pop: -2, noteEn: 'You avoided wasting ad money during a noisy algorithm week.', noteUk: 'Ви не витратили зайвого під час просідання охоплень.' }
      })
    ]),

  // =========================================================================
  // 3. MINECRAFT UPDATES & SNAPSHOTS (6)
  // =========================================================================
  ev('mc_major_drop', 'mc_updates', 4,
    'New Minecraft Game Drop Released!', 'Вийшло нове велике оновлення Minecraft!',
    'Mojang dropped fresh biomes and mobs! Players are buzzing to explore new terrain.',
    'Вийшло оновлення з новими біомами та мобами! Гравці хочуть досліджувати нові землі.',
    [
      c('fast_update', 'Update & Expand World Border ($200)', 'Оновити та розширити межі світу ($200)', 'Huge hype, temporary load spike', 'Великий хайп, тимчасове навантаження', {
        costCents: 20000, risk: 'medium', needStability: 65,
        onSuccess: { members: 26, pop: 11, sat: 8, noteEn: 'Day-one update thrilled explorers and doubled weekend energy!', noteUk: 'Швидке оновлення захопило дослідників і підняло активність!' },
        onFail: { members: 12, stability: -9, noteEn: 'Early bugs caused choppy chunk generation on day one.', noteUk: 'Ранні баги спричинили просідання під час генерації чанків.' }
      }),
      c('wait_stable', 'Wait One Week for Stable Builds', 'Зачекати стабільної збірки', 'Zero crash risk, slight hype delay', 'Без ризику збоїв, трохи менший хайп', {
        onSuccess: { stability: 5, members: 8, sat: 2, noteEn: 'Players appreciated a smooth, bug-free upgrade approach.', noteUk: 'Гравці оцінили обережний підхід без втрати світу.' }
      })
    ]),

  ev('mc_snapshot_hype', 'mc_updates', 2,
    'Exciting Weekly Snapshot Announced', 'Анонсовано захопливий снапшот',
    'A surprise snapshot teased a brand-new redstone block and copper golem mechanics.',
    'Новий снапшот показав незвичайні механіки — гравці активно обговорюють його.',
    [
      c('preview_night', 'Host a Snapshot Discussion & Test ($60)', 'Провести вечір обговорення снапшоту ($60)', 'Engages veterans & engineers', 'Залучає ветеранів і інженерів', {
        costCents: 6000,
        onSuccess: { sat: 6, pop: 5, members: 7, noteEn: 'Lively community brainstorming boosted excitement.', noteUk: 'Жваве обговорення підняло настрій спільноти.' }
      }),
      c('stay_main', 'Stay Focused on Main World', 'Зосередитись на головному світі', 'Zero cost', 'Без витрат', {
        onSuccess: { stability: 2, noteEn: 'Main survival server ran without distraction.', noteUk: 'Основний світ працював без відволікань.' }
      })
    ]),

  ev('mc_launcher_spike', 'mc_updates', 5,
    'Holiday Minecraft Sale Wave', 'Хвиля нових гравців після розпродажу Minecraft',
    'Thousands of brand-new players just bought Minecraft and are looking for welcoming servers.',
    'Тисячі новачків щойно придбали Minecraft і шукають дружній сервер.',
    [
      c('newbie_guide', 'Create Friendly Starter Guide ($100)', 'Зробити дружній гайд для новачків ($100)', 'High newcomer retention', 'Високе утримання новачків', {
        costCents: 10000,
        onSuccess: { members: 22, sat: 6, pop: 6, noteEn: 'Newcomers felt right at home and invited their friends!', noteUk: 'Новачки легко освоїлися й запросили друзів!' }
      }),
      c('open_doors', 'Keep Standard Onboarding', 'Залишити стандартний вхід', 'Free modest inflow', 'Безкоштовний помірний приплив', {
        onSuccess: { members: 11, noteEn: 'Several new players found your server organically.', noteUk: 'Кілька новачків знайшли ваш сервер самостійно.' }
      })
    ]),

  ev('mc_combat_patch', 'mc_updates', 8,
    'PvP Combat Balance Patch', 'Патч балансу PvP-бою',
    'A balance patch sparked debate between competitive fighters and peaceful builders.',
    'Новий патч бойовки викликав дискусію між PvP-гравцями та мирними будівельниками.',
    [
      c('arena_zone', 'Add Optional PvP Arena Zone ($130)', 'Додати опціональну PvP-арену ($130)', 'Keeps both groups happy', 'Задовольняє обидві групи', {
        costCents: 13000,
        onSuccess: { sat: 7, members: 10, pop: 4, noteEn: 'Fighters got a crisp arena while builders stayed peaceful.', noteUk: 'Бійці отримали арену, а будівельники — спокій.' }
      }),
      c('vote_rules', 'Let Players Vote on Rules', 'Провести голосування за правила', 'Free, mild mixed feedback', 'Безкоштовно, змішана реакція', {
        onSuccess: { sat: 3, noteEn: 'Democratic voting kept debates constructive.', noteUk: 'Голосування зберегло конструктивну атмосферу.' }
      })
    ]),

  ev('mc_modloader_update', 'mc_updates', 6,
    'Mod Loader Performance Patch', 'Оновлення продуктивності завантажувача модів',
    'Your mod loader released a cleaner runtime update promising smoother server ticks.',
    'Завантажувач модів випустив оптимізоване оновлення для стабільніших тіків.',
    [
      c('apply_patch', 'Test & Apply Patch ($80)', 'Протестувати й оновити ($80)', 'Boosts stability', 'Підвищує стабільність', {
        costCents: 8000,
        onSuccess: { stability: 9, sat: 4, noteEn: 'Tick consistency improved noticeably across worlds.', noteUk: 'Стабільність тіків помітно покращилась.' }
      }),
      c('defer_patch', 'Defer Until Next Maintenance', 'Відкласти до наступного ТО', 'No cost or change', 'Без витрат і змін', {
        onSuccess: { noteEn: 'Current setup kept running unchanged.', noteUk: 'Поточна конфігурація залишилася без змін.' }
      })
    ], { prereq: { needsModded: true } }),

  ev('mc_nostalgia_wave', 'mc_updates', 12,
    'Retro Minecraft Nostalgia Wave', 'Хвиля ностальгії за класичним Minecraft',
    'Social feeds are full of classic survival nostalgia — cozy SMPs are trending again!',
    'У соцмережах тренд на класичне затишне виживання без зайвого шуму!',
    [
      c('classic_weekend', 'Host a Classic Cozy Weekend ($90)', 'Влаштувати затишний класичний вікенд ($90)', 'Strong retention & returning veterans', 'Повертає ветеранів і піднімає настрій', {
        costCents: 9000,
        onSuccess: { members: 17, sat: 8, pop: 7, noteEn: 'Old friends logged back in and sparked a warm community week.', noteUk: 'Давні гравці повернулися й створили чудову атмосферу.' }
      }),
      c('stay_course', 'Keep Normal Schedule', 'Залишити звичайний графік', 'Free light tailwind', 'Безкоштовний легкий приплив', {
        onSuccess: { members: 7, pop: 3, noteEn: 'Nostalgic players drifted in naturally.', noteUk: 'Ностальгуючі гравці зайшли самі.' }
      })
    ]),

  // =========================================================================
  // 4. SERVER OUTAGES & INCIDENTS (6)
  // =========================================================================
  ev('out_ddos_probe', 'outages', 4,
    'Login Flood & Bot Probe', 'Хвиля ботів на вході',
    'Suspicious connection floods are hammering your login port during evening peak!',
    'Підозрілий потік ботів перевантажує порт входу у вечірній пік!',
    [
      c('mitigate_paid', 'Enable DDoS Scrubbing ($240)', 'Увімкнути DDoS-фільтрацію ($240)', 'Blocks flood cleanly with zero risk', 'Надійно блокує атаку без ризику', {
        costCents: 24000,
        onSuccess: { stability: 6, sat: 3, noteEn: 'Traffic scrubbing absorbed the flood with barely a blip.', noteUk: 'Фільтрація відбила атаку майже непомітно для гравців.' }
      }),
      c('tech_block', 'Deploy Custom Firewall Rules', 'Розгорнути правила фаєрволу', 'Technician stops bots for free with 0 burnout', 'Технік блокує ботів безкоштовно і без вигорання', {
        requiredRole: 'technician',
        onSuccess: { stability: 6, sat: 2, noteEn: 'Your Technician locked down the firewall and dropped every bot packet.', noteUk: 'Ваш Технік миттєво налаштував фаєрвол і відсік усіх ботів.' }
      }),
      c('throttle_login', 'Throttle Login Queue Manually', 'Обмежити чергу входу вручну', 'Free, +8 burnout, minor login slowdown', 'Безкоштовно, +8 вигорання, легка черга на вході', {
        burnout: 8, risk: 'medium', needStability: 70,
        onSuccess: { stability: 2, noteEn: 'Manual login throttling kept the server online through peak hours.', noteUk: 'Ручне обмеження черги втримало сервер онлайн у пікові години.' },
        onFail: { stability: -10, sat: -6, members: -4, noteEn: 'Players endured login timeouts before the bot flood faded.', noteUk: 'Частина гравців зазнала тайм-аутів, доки хвиля ботів не спала.' }
      })
    ]),

  ev('out_corrupt_chunk', 'outages', 3,
    'Corrupted Chunk Near Spawn', 'Пошкоджений чанк біля спавну',
    'A power flicker left a chunk near the main market throwing console errors.',
    'Раптовий збій пошкодив чанк біля головного ринку на спавні.',
    [
      c('restore_clean', 'Careful Surgical Repair ($140)', 'Акуратне відновлення чанка ($140)', 'Zero lost player builds', 'Без втрати будівель гравців', {
        costCents: 14000,
        onSuccess: { stability: 5, sat: 5, noteEn: 'Every shop and chest was recovered intact!', noteUk: 'Усі магазини й скрині відновлено без втрат!' }
      }),
      c('tech_chunk_fix', 'Have Technician Patch Region File', 'Доручити Техніку відновити регіон', 'Technician repairs chunk cleanly for free', 'Технік відновлює чанк без витрат і втрат', {
        requiredRole: 'technician',
        onSuccess: { stability: 6, sat: 5, noteEn: 'Your Technician stitched the NBT chunk back together without losing a single chest!', noteUk: 'Технік акуратно відновив NBT-чанк без втрати жодної скрині!' }
      }),
      c('rollback_fast', 'Quick Rollback (Lose 2 Hours)', 'Швидкий відкат (втрата 2 годин)', 'Free, minor player grumbling', 'Безкоштовно, легке невдоволення гравців', {
        onSuccess: { stability: 3, sat: -5, noteEn: 'Server came back quickly, though a few miners lost recent loot.', noteUk: 'Сервер швидко запрацював, але дехто втратив останні знахідки.' }
      })
    ]),

  ev('out_memory_leak', 'outages', 5,
    'Slow Memory Leak Creeping Up', 'Повільний витік оперативної пам’яті',
    'RAM usage is creeping toward 95% every evening, threatening sudden OOM restarts.',
    'Використання RAM щовечора підповзає до 95%, загрожуючи раптовим перезапуском.',
    [
      c('tune_gc', 'Schedule Restarts & Tune GC ($90)', 'Налаштувати рестарти й GC ($90)', 'Stabilizes RAM cleanly', 'Стабілізує пам’ять', {
        costCents: 9000,
        onSuccess: { stability: 10, sat: 3, noteEn: 'Clean GC flags eliminated evening freeze spikes.', noteUk: 'Оптимізація GC прибрала вечірні підвисання.' }
      }),
      c('tech_profile_heap', 'Have Technician Profile Heap Dump', 'Доручити Техніку профілювати пам’ять', 'Technician isolates the leak with 0 burnout', 'Технік знаходить і латає витік без вигорання', {
        requiredRole: 'technician',
        onSuccess: { stability: 11, sat: 4, noteEn: 'Your Technician profiled the heap and eliminated the leaky mod entity cleanly!', noteUk: 'Технік проаналізував дамп пам’яті та усунув витік без перезавантажень!' }
      }),
      c('patch_self', 'Debug Manually Late at Night', 'Шукати витік вручну вночі', '+9 burnout, free fix', '+9 вигорання, безкоштовно', {
        burnout: 9,
        onSuccess: { stability: 8, noteEn: 'You tracked down the leaky entity tracker by 3 AM.', noteUk: 'Ви знайшли джерело витоку глибоко вночі.' }
      })
    ]),

  ev('out_backup_check', 'outages', 7,
    'Backup Drive Space Warning', 'Попередження: диск бекапів майже повний',
    'Automated world snapshots filled 92% of your archive partition.',
    'Автоматичні резервні копії заповнили 92% сховища.',
    [
      c('compress_arch', 'Enable Smart Compression ($110)', 'Увімкнути розумне стиснення ($110)', 'Frees space without deleting history', 'Звільняє місце без втрати копій', {
        costCents: 11000,
        onSuccess: { stability: 6, noteEn: 'Compressed backups reclaimed 60% disk headroom.', noteUk: 'Стиснення звільнило 60% простору на диску.' }
      }),
      c('prune_old', 'Trim Old Snapshots Manually', 'Очистити старі копії вручну', 'Free, +4 burnout', 'Безкоштовно, +4 вигорання', {
        burnout: 4,
        onSuccess: { stability: 4, noteEn: 'Trimmed outdated snapshots cleanly.', noteUk: 'Старі резервні копії успішно очищено.' }
      })
    ]),

  ev('out_dns_glitch', 'outages', 6,
    'Domain DNS Propagation Glitch', 'Збій DNS-записів домену',
    'Your domain registrar hiccupped — some players cannot resolve your server address.',
    'У реєстратора стався збій — частина гравців не може підключитися за доменом.',
    [
      c('premium_dns', 'Switch to Redundant DNS ($120)', 'Перейти на резервний DNS ($120)', 'Instant recovery + long-term reliability', 'Миттєве відновлення і надійність', {
        costCents: 12000,
        onSuccess: { stability: 7, sat: 4, noteEn: 'Redundant DNS restored connections worldwide in minutes.', noteUk: 'Резервний DNS відновив доступ за лічені хвилини.' }
      }),
      c('share_ip', 'Post Direct Numeric IP Temporarily', 'Тимчасово опублікувати прямий IP', 'Free, slight drop in casual logins', 'Безкоштовно, частина гравців затрималась', {
        onSuccess: { sat: -3, members: -2, noteEn: 'Regulars connected by IP until DNS cleared.', noteUk: 'Постійні гравці зайшли за IP, поки DNS відновлювався.' }
      })
    ]),

  ev('out_plugin_crash', 'outages', 9,
    'Scheduled Restart Loop', 'Циклічний рестарт після оновлення',
    'A morning restart script got stuck for 20 minutes before anyone noticed.',
    'Ранковий скрипт перезапуску зациклився на 20 хвилин.',
    [
      c('watchdog_script', 'Deploy Auto-Watchdog Monitor ($100)', 'Налаштувати авто-моніторинг ($100)', 'Prevents future stuck restarts', 'Запобігає подібним збоям надалі', {
        costCents: 10000,
        onSuccess: { stability: 8, noteEn: 'Watchdog monitoring caught and cleared restart hangs.', noteUk: 'Автомоніторинг надійно контролює перезапуски.' }
      }),
      c('apologize_free', 'Fix Manually & Apologize', 'Виправити вручну і вибачитись', 'Free, +5 burnout', 'Безкоштовно, +5 вигорання', {
        burnout: 5,
        onSuccess: { sat: -2, stability: 2, noteEn: 'Quick apology kept spirits steady.', noteUk: 'Швидке вибачення зберегло спокій гравців.' }
      })
    ]),

  // =========================================================================
  // 5. HARDWARE FAILURES & THERMAL EVENTS (6)
  // =========================================================================
  ev('hw_heatwave', 'hardware', 3,
    'Summer Heatwave Hits Server Room', 'Спека накрила серверну кімнату',
    'Ambient temperatures jumped 12°C — CPU fans are roaring at 100% RPM.',
    'Температура в приміщенні підскочила на 12°C — вентилятори працюють на максимумі.',
    [
      c('extra_ac', 'Run Portable Cooling Unit ($160)', 'Увімкнути додаткове охолодження ($160)', 'Keeps hardware cool & prevents wear', 'Тримає низькі температури без зносу', {
        costCents: 16000,
        onSuccess: { stability: 7, condition: 5, noteEn: 'Cool airflow kept CPUs at full boost through the heatwave.', noteUk: 'Охолодження втримало процесори без тротлінгу.' }
      }),
      c('underclock', 'Temporarily Throttle Clock Speeds', 'Тимчасово знизити частоту CPU', 'Free, protects parts, slight TPS dip', 'Безкоштовно, береже залізо, легкий спад TPS', {
        onSuccess: { condition: 3, stability: -5, sat: -3, noteEn: 'Hardware stayed safe at the cost of slightly slower ticks.', noteUk: 'Залізо не постраждало, але тіки були трохи повільніші.' }
      }),
      c('push_through', 'Push Through Unchanged', 'Залишити все як є', 'Free; risks thermal wear', 'Безкоштовно; ризик перегріву й зносу', {
        risk: 'high', needStability: 78,
        onSuccess: { condition: -6, noteEn: 'Your cooling barely kept temperatures under shutdown limits.', noteUk: 'Охолодження ледь втримало температуру в нормі.' },
        onFail: { condition: -16, stability: -12, sat: -6, noteEn: 'Thermal throttling caused heavy evening stutter and part wear.', noteUk: 'Перегрів спричинив сильний тротлінг і знос деталей.' }
      })
    ]),

  ev('hw_fan_bearing', 'hardware', 4,
    'Grinding Case Fan Bearing', 'Зашумів підшипник вентилятора',
    'One of your main intake fans started rattling loudly and losing RPM.',
    'Один з основних вентиляторів корпусу почав гучно тріщати.',
    [
      c('replace_fan', 'Swap in Quality Quiet Fan ($95)', 'Замінити на тихий вентилятор ($95)', 'Restores full airflow & condition', 'Відновлює обдув і стан хоста', {
        costCents: 9500,
        onSuccess: { condition: 8, stability: 4, noteEn: 'Whisper-quiet airflow restored in 10 minutes.', noteUk: 'Тихий і потужний обдув відновлено за 10 хвилин.' }
      }),
      c('oil_fan', 'Clean & Lubricate Temporarily', 'Почистити та змастити тимчасово', 'Free, +4 burnout, partial fix', 'Безкоштовно, +4 вигорання, тимчасове рішення', {
        burnout: 4,
        onSuccess: { condition: -3, noteEn: 'Noise quieted down for now, though wear continues.', noteUk: 'Шум стих, але ресурс вентилятора обмежений.' }
      })
    ]),

  ev('hw_ssd_smart', 'hardware', 7,
    'Storage Drive Health Warning', 'Попередження SMART диска',
    'Diagnostic telemetry reports rising reallocated sectors on a primary drive.',
    'Діагностика зафіксувала зростання перепризначених секторів на основному диску.',
    [
      c('clone_new', 'Swap & Clone Drive Proactively ($240)', 'Завчасно замінити і клонувати диск ($240)', 'Zero data loss, boosts reliability', 'Без втрат даних, вища надійність', {
        costCents: 24000,
        onSuccess: { condition: 12, stability: 8, noteEn: 'Seamless hot-clone averted a nasty storage failure.', noteUk: 'Завчасне клонування врятувало світи від втрати.' }
      }),
      c('extra_backup', 'Double Off-Site Backups & Wait ($70)', 'Подвоїти бекапи й зачекати ($70)', 'Cheaper, moderate risk', 'Дешевше, середній ризик', {
        costCents: 7000, risk: 'medium', needStability: 65,
        onSuccess: { condition: -4, noteEn: 'The drive survived the week safely.', noteUk: 'Диск спокійно допрацював тиждень.' },
        onFail: { condition: -15, stability: -10, sat: -5, noteEn: 'Drive slowed to a crawl mid-week, forcing emergency recovery.', noteUk: 'Диск різко сповільнився посеред тижня.' }
      }),
      c('monitor_free', 'Monitor SMART Logs & Defer Swap', 'Стежити за SMART і відкласти заміну', 'Free, higher wear risk', 'Безкоштовно, підвищений ризик зносу', {
        risk: 'high', needStability: 75,
        onSuccess: { condition: -6, noteEn: 'The aging drive held out through the week.', noteUk: 'Зношений диск усе ж протримався до кінця тижня.' },
        onFail: { condition: -18, stability: -12, sat: -6, noteEn: 'Read errors caused stutters until sectors were isolated.', noteUk: 'Помилки читання викликали фризи, доки сектори не ізолювали.' }
      })
    ]),

  ev('hw_power_flicker', 'hardware', 2,
    'Neighborhood Grid Flicker', 'Перепади напруги в електромережі',
    'Storm winds are causing brief voltage dips across your district tonight.',
    'Штормовий вітер спричиняє короткі просідання напруги у вашому районі.',
    [
      c('surge_guard', 'Add Surge Protector & Check UPS ($110)', 'Поставити стабілізатор і перевірити UPS ($110)', 'Protects uptime & hardware', 'Захищає аптайм і залізо', {
        costCents: 11000,
        onSuccess: { stability: 6, condition: 4, noteEn: 'Your servers never even blinked during two brownouts.', noteUk: 'Сервери навіть не моргнули під час перепадів.' }
      }),
      c('graceful_pause', 'Schedule 2-Hour Storm Maintenance', 'Запланувати 2-годинну паузу на час шторму', 'Free, zero hardware damage, minor downtime', 'Безкоштовно, безпечно для заліза', {
        onSuccess: { condition: 2, sat: -2, noteEn: 'Players appreciated the advance warning before the storm.', noteUk: 'Гравці оцінили попередження перед грозою.' }
      })
    ]),

  ev('hw_dust_buildup', 'hardware', 5,
    'Dust Buildup in Server Chassis', 'Накопичення пилу в корпусах',
    'Months of 24/7 uptime packed dust into intake filters, raising temps by 8°C.',
    'Місяці цілодобової роботи забили фільтри пилом — температури зросли на 8°C.',
    [
      c('deep_clean', 'Do a Full Maintenance Cleaning', 'Провести повну чистку вручну', 'Free, +5 burnout, restores +10% condition', 'Безкоштовно, +5 вигорання, +10% стану', {
        burnout: 5,
        onSuccess: { condition: 10, stability: 5, noteEn: 'Temperatures dropped 9°C right after cleaning!', noteUk: 'Температури впали на 9°C одразу після чистки!' }
      }),
      c('pro_service', 'Pay Maintenance Service ($120)', 'Викликати сервісну чистку ($120)', 'Zero burnout, full condition boost', '0 вигорання, повне відновлення', {
        costCents: 12000,
        onSuccess: { condition: 14, stability: 6, noteEn: 'Every machine looks spotless and runs cool.', noteUk: 'Усі машини чисті й працюють прохолодно.' }
      })
    ]),

  ev('hw_used_rack_deal', 'hardware', 8,
    'Local Office Liquidation Deal', 'Розпродаж серверного обладнання поруч',
    'A closing tech office offers spare enterprise cables, rails, and power strips at a steep discount.',
    'Сусідній офіс розпродає якісні кабелі, стійки та блоки розеток зі знижкою.',
    [
      c('buy_lot', 'Buy the Hardware Lot ($200)', 'Придбати набір обладнання ($200)', 'Boosts all host condition & stability', 'Покращує стан і стабільність усіх хостів', {
        costCents: 20000,
        onSuccess: { condition: 15, stability: 8, noteEn: 'Clean cabling and spare parts noticeably upgraded reliability!', noteUk: 'Якісні кабелі й запчастини помітно підняли надійність!' }
      }),
      c('skip_deal', 'Keep Cash Liquid', 'Зберегти готівку', 'No spend', 'Без витрат', {
        onSuccess: { noteEn: 'You kept cash reserved for direct tier upgrades.', noteUk: 'Ви залишили бюджет для основних апгрейдів.' }
      })
    ]),

  // =========================================================================
  // 6. UNEXPECTED PLAYER SURGES (6)
  // =========================================================================
  ev('grow_school_break', 'growth', 3,
    'School Holiday Weekend Surge', 'Шкільні канікули — наплив гравців',
    'Regional school holidays just started and afternoon concurrent players jumped 50%!',
    'Почалися шкільні канікули — денний онлайн підскочив на 50%!',
    [
      c('welcome_fest', 'Run Holiday Welcome Drops ($120)', 'Запустити святкові вітальні бонуси ($120)', 'Converts visitors into regulars', 'Перетворює гостей на постійних гравців', {
        costCents: 12000, risk: 'low', needStability: 60,
        onSuccess: { members: 24, pop: 8, sat: 6, noteEn: 'Holiday crowds loved the lively server and stuck around!', noteUk: 'Школярі чудово провели канікули й залишилися в спільноті!' },
        onFail: { members: 12, sat: -4, noteEn: 'Crowded peak hours caused slight lag, but many still joined.', noteUk: 'У пік були легкі лаги, але чимало новачків залишились.' }
      }),
      c('tune_queue', 'Add Gentle Login Queue (Free)', 'Увімкнути м’яку чергу входу', 'Protects TPS from overload', 'Захищає TPS від перевантаження', {
        onSuccess: { members: 11, stability: 5, noteEn: 'Smooth 20 TPS even during peak afternoon traffic.', noteUk: 'Стабільні 20 TPS навіть у пікові години.' }
      })
    ]),

  ev('grow_reddit_post', 'growth', 2,
    'Top Post on r/mcservers', 'Ваш сервер у топі форуму серверів',
    'One of your players wrote a heartfelt review on a major Minecraft community board!',
    'Один із гравців написав щирий огляд вашого сервера на популярному форумі!',
    [
      c('engage_thread', 'Reply Personally to Every Question', 'Особисто відповісти на коментарі', '+5 burnout, strong organic joins', '+5 вигорання, потужний органічний приплив', {
        burnout: 5,
        onSuccess: { members: 20, pop: 9, sat: 5, noteEn: 'Friendly developer replies convinced 20 readers to join!', noteUk: 'Дружні відповіді адміна переконали 20 читачів приєднатися!' }
      }),
      c('thank_author', 'Gift Author a Cosmetic Title Only', 'Подарувати автору косметичний титул', 'Free, gentle goodwill', 'Безкоштовно, приємний жест', {
        onSuccess: { members: 11, pop: 5, sat: 3, noteEn: 'A warm thank-you sparked nice word-of-mouth.', noteUk: 'Тепла подяка підсилила сарафанне радіо.' }
      })
    ]),

  ev('grow_friend_guild', 'growth', 4,
    '25-Player Guild Looking for a New Home', 'Гільдія з 25 гравців шукає новий дім',
    'An organized survival guild wants to migrate together onto your server this week.',
    'Організована гільдія шукає стабільний сервер для переїзду всією командою.',
    [
      c('reserve_region', 'Prepare a Dedicated Frontier Region ($130)', 'Підготувати окремий регіон ($130)', 'Instant +25 active members!', 'Миттєво +25 активних гравців!', {
        costCents: 13000, risk: 'medium', needStability: 66,
        onSuccess: { members: 25, pop: 7, cashCents: 20000, noteEn: 'The guild settled in peacefully and boosted supporter income!', noteUk: 'Гільдія чудово облаштувалась і підняла підтримку сервера!' },
        onFail: { members: 14, stability: -9, sat: -5, noteEn: 'Their massive farms briefly strained your CPU.', noteUk: 'Їхні великі ферми тимчасово перевантажили CPU.' }
      }),
      c('vet_rules', 'Set Clear Fair-Play Rules First', 'Погодити чесні правила гри', 'Smaller join wave, zero drama', 'Менший приплив, без конфліктів', {
        onSuccess: { members: 14, sat: 4, noteEn: 'The most respectful guild members joined smoothly.', noteUk: 'Найбільш адекватна частина гільдії приєдналася без проблем.' }
      })
    ]),

  ev('grow_university_club', 'growth', 5,
    'University Gaming Club Night', 'Вечір університетського геймінг-клубу',
    'A local student club wants to host its Friday Minecraft social night on your server.',
    'Студентський геймінг-клуб хоче провести п’ятничний вечір на вашому сервері.',
    [
      c('host_club', 'Welcome the Club & Host Mini-Games ($90)', 'Прийняти клуб і влаштувати міні-ігри ($90)', 'High social energy + new regulars', 'Багато спілкування та нових постійних гравців', {
        costCents: 9000,
        onSuccess: { members: 18, sat: 7, pop: 6, noteEn: 'Students had a blast and bookmarked your server!', noteUk: 'Студенти чудово провели вечір і зберегли сервер у закладках!' }
      }),
      c('open_casual', 'Let Them Join Openly (Free)', 'Відкрити вільний вхід', 'Modest growth, zero spend', 'Помірне зростання без витрат', {
        onSuccess: { members: 9, pop: 3, noteEn: 'A few club members stuck around all weekend.', noteUk: 'Кілька учасників клубу залишились на вихідні.' }
      })
    ]),

  ev('grow_rainy_weekend', 'growth', 2,
    'Rainy Weekend Indoor Peak', 'Дощові вихідні — рекордний онлайн',
    'Stormy weather across Europe & North America pushed player logins to a seasonal high.',
    'Негода на вихідних підняла онлайн гравців до сезонного максимуму.',
    [
      c('bonus_cosmetic', 'Drop Weekend Cosmetic Hat ($60)', 'Видати вікендний косметичний капелюх ($60)', 'Boosts donations & satisfaction', 'Піднімає донати й настрій', {
        costCents: 6000,
        onSuccess: { cashCents: 19000, sat: 6, pop: 4, noteEn: 'Cozy rainy-day vibes drove strong voluntary supporter gifts!', noteUk: 'Затишний вікенд приніс щедрі добровільні донати!' }
      }),
      c('monitor_tps', 'Keep Watch on Performance', 'Спостерігати за стабільністю', 'Free stability safeguard', 'Безкоштовний контроль стабільності', {
        onSuccess: { stability: 4, members: 6, noteEn: 'Smooth uptime all weekend long.', noteUk: 'Безперебійна робота всі вихідні.' }
      })
    ]),

  ev('grow_featured_list', 'growth', 7,
    'Editor’s Pick on Server Directory', 'Вибір редакції у каталозі серверів',
    'A major server directory featured your project on its front page for 48 hours!',
    'Популярний моніторинг розмістив ваш сервер на головній сторінці на 48 годин!',
    [
      c('polish_spawn', 'Polish Welcome Banner & Perks ($110)', 'Оновити вітальний екран спавну ($110)', 'Maximizes conversion rate', 'Максимізує конверсію гостей', {
        costCents: 11000,
        onSuccess: { members: 26, pop: 11, noteEn: 'Front-page spotlight converted 26 brand-new regulars!', noteUk: 'Головна сторінка каталогу привела 26 нових постійних гравців!' }
      }),
      c('leave_as_is', 'Let the Listing Run Naturally', 'Залишити без змін', 'Free solid boost', 'Безкоштовний приємний приріст', {
        onSuccess: { members: 14, pop: 6, noteEn: 'Nice surge of organic discovery.', noteUk: 'Приємний органічний приріст.' }
      })
    ]),

  // =========================================================================
  // 7. COMPETITOR CLOSURES & MERGERS (5)
  // =========================================================================
  ev('rclose_smp_shutdown', 'rival_close', 6,
    'Competing SMP Announces Shutdown', 'Конкурентний SMP оголосив про закриття',
    'A well-known rival survival server is closing next week; dozens of homeless players are searching for a new server.',
    'Відомий конкуруючий сервер закривається; десятки гравців шукають новий дім.',
    [
      c('welcome_refugees', 'Run Friendly Welcome Migration ($180)', 'Влаштувати дружню програму переходу ($180)', 'Large loyal player wave', 'Велика хвиля лояльних гравців', {
        costCents: 18000,
        onSuccess: { members: 30, pop: 10, rivalDelta: -10, noteEn: 'Displaced players praised your welcoming vibe and moved in together!', noteUk: 'Гравці закритого сервера обрали вас новим домом!' }
      }),
      c('quiet_invite', 'Post a Respectful Invite Only', 'Опублікувати стримане запрошення', 'Free, modest joins', 'Безкоштовно, помірний приплив', {
        onSuccess: { members: 14, pop: 5, rivalDelta: -6, noteEn: 'Several former rival regulars joined peacefully.', noteUk: 'Кілька колишніх гравців конкурента спокійно приєдналися.' }
      })
    ]),

  ev('rclose_p2w_backlash', 'rival_close', 5,
    'Rival Network Faces Pay-to-Win Backlash', 'Скандал через Pay-to-Win у конкурента',
    'A competing network angered its fanbase with aggressive pay-to-win crates.',
    'Мережа-конкурент розлютила гравців агресивними pay-to-win кейсами.',
    [
      c('fair_pledge', 'Highlight Your Fair Cosmetic-Only Pledge ($90)', 'Підкреслити чесну гру без Pay-to-Win ($90)', 'Huge reputation & player switch', 'Сильна репутація й перехід гравців', {
        costCents: 9000,
        onSuccess: { members: 22, pop: 12, sat: 6, rivalDelta: -8, noteEn: 'Players cheered your transparent, fair-play economy!', noteUk: 'Гравці підтримали вашу чесну економіку без pay-to-win!' }
      }),
      c('stay_quiet', 'Stay Out of Competitor Drama', 'Не втручатися в чужі скандали', 'Free, small organic gain', 'Безкоштовно, невелике зростання', {
        onSuccess: { members: 8, pop: 3, rivalDelta: -5, noteEn: 'Fed-up players found your server on their own.', noteUk: 'Розчаровані гравці самі знайшли ваш сервер.' }
      })
    ]),

  ev('rclose_host_bankrupt', 'rival_close', 10,
    'Rival Hosting Admin Retires', 'Адмін конкурентного проєкту йде у відставку',
    'A respected veteran admin is shutting down their community and recommends trustworthy servers.',
    'Поважний адмін завершує свій проєкт і шукає надійний сервер, щоб порадити гравцям.',
    [
      c('archive_tribute', 'Build a Memorial Wall for Their World ($150)', 'Зробити меморіальну галерею їхнього світу ($150)', 'Wins endorsement & veteran players', 'Отримуєте рекомендацію та ветеранів', {
        costCents: 15000,
        onSuccess: { members: 26, pop: 12, sat: 7, rivalDelta: -12, noteEn: 'Their community was deeply touched and migrated with enthusiasm!', noteUk: 'Спільнота була зворушена й дружно перейшла до вас!' }
      }),
      c('offer_slot', 'Offer Basic Open Registration', 'Запропонувати звичайний вхід', 'Free, smaller migration', 'Безкоштовно, менший перехід', {
        onSuccess: { members: 10, pop: 4, rivalDelta: -6, noteEn: 'A handful of their veterans stopped by.', noteUk: 'Частина їхніх ветеранів завітала до вас.' }
      })
    ]),

  ev('rclose_modpack_split', 'rival_close', 8,
    'Rival Modded Server Drops Popular Pack', 'Конкурент закрив популярний модовий світ',
    'A competitor sunsetted its modded survival realm due to server lag.',
    'Конкурент закрив свій модовий світ через постійні лаги.',
    [
      c('showcase_smooth', 'Promote Your Stable Modded Setup ($140)', 'Прорекламувати ваш стабільний хостинг ($140)', 'Attracts modded fans', 'Приваблює фанатів модів', {
        costCents: 14000, risk: 'low', needStability: 68,
        onSuccess: { members: 21, pop: 8, rivalDelta: -6, noteEn: 'Modded fans were delighted to find smooth TPS here!', noteUk: 'Фанати модів зраділи стабільному TPS на вашому сервері!' }
      }),
      c('pass_promo', 'Focus on Existing Players', 'Сфокусуватися на своїх гравцях', 'Zero spend', 'Без витрат', {
        onSuccess: { sat: 2, members: 6, noteEn: 'A few explorers wandered over organically.', noteUk: 'Кілька дослідників перейшли самостійно.' }
      })
    ]),

  ev('rclose_domain_auction', 'rival_close', 12,
    'Defunct Community Forum Redirect', 'Домен старого фан-форуму звільнився',
    'An old Minecraft survival fan wiki is closing and offering to link a recommended server.',
    'Стара вікі фанатів виживання закривається й пропонує розмістити посилання на сервер.',
    [
      c('sponsor_banner', 'Sponsor Farewell Banner ($260)', 'Підтримати прощальний банер ($260)', 'Steady long-tail discovery', 'Стабільний приплив новачків', {
        costCents: 26000,
        onSuccess: { members: 24, pop: 10, noteEn: 'Longtime survival readers poured in from the wiki!', noteUk: 'Читачі вікі активно завітали на ваш сервер!' }
      }),
      c('decline_banner', 'Skip Sponsorship', 'Пропустити', 'Keep funds', 'Зберегти бюджет', {
        onSuccess: { noteEn: 'You kept cash focused on hardware.', noteUk: 'Ви зберегли бюджет для апгрейдів.' }
      })
    ]),

  // =========================================================================
  // 8. NEW COMPETITORS & RIVAL MOVES (6)
  // =========================================================================
  ev('rnew_flashy_launch', 'rival_new', 4,
    'Flashy New Competitor Launches Nearby', 'Запустився яскравий новий конкурент',
    'A well-funded new network launched with big giveaways, tempting some of your players.',
    'Нова мережа запустилась із гучними розіграшами й переманює частину гравців.',
    [
      c('community_apprec', 'Host Player Appreciation Week ($160)', 'Тиждень вдячності спільноті ($160)', 'Protects retention & counters rival', 'Захищає гравців від відтоку', {
        costCents: 16000,
        onSuccess: { sat: 9, pop: 6, members: 6, noteEn: 'Your regulars chose genuine community over flashy hype!', noteUk: 'Ваші гравці обрали теплу спільноту замість гучної реклами!' }
      }),
      c('match_ads', 'Counter-Advertise Aggressively ($280)', 'Відповісти агресивною рекламою ($280)', 'Expensive, fights for market share', 'Дорого, але утримує частку ринку', {
        costCents: 28000,
        onSuccess: { members: 16, pop: 8, rivalDelta: -4, noteEn: 'You held the spotlight and won over curious shoppers.', noteUk: 'Ви втримали увагу й залучили нових гравців.' }
      }),
      c('stay_calm', 'Trust Your Quality & Save Cash', 'Покластися на якість і зберегти кошти', 'Free; slight churn if satisfaction < 75', 'Безкоштовно; легкий відтік при настрої < 75', {
        risk: 'medium', needStability: 75,
        onSuccess: { sat: 2, noteEn: 'Loyal players barely even looked at the newcomer.', noteUk: 'Лояльні гравці залишилися з вами.' },
        onFail: { members: -7, pop: -5, rivalDelta: 6, noteEn: 'A few bored players hopped over to check out the new rival.', noteUk: 'Кілька гравців пішли подивитися на нового конкурента.' }
      })
    ]),

  ev('rnew_copycat', 'rival_new', 7,
    'Copycat Server Clones Your Theme', 'Сервер-копія повторив вашу концепцію',
    'A rival copied your server tagline and spawn theme almost block-for-block.',
    'Конкурент скопіював ваш слоган і стиль спавну майже дослівно.',
    [
      c('innovate_fresh', 'Launch Fresh Original Mini-Feature ($150)', 'Запустити унікальну фішку ($150)', 'Out-innovates copycat cleanly', 'Випереджає копію оригінальністю', {
        costCents: 15000,
        onSuccess: { pop: 9, sat: 7, members: 10, noteEn: 'Everyone recognized who the real innovators are!', noteUk: 'Усі побачили, хто справжній автор ідей!' }
      }),
      c('laugh_off', 'Joke About It Lightheartedly', 'Доброзичливо пожартувати про це', 'Free, keeps class & goodwill', 'Безкоштовно, зберігає гідність', {
        onSuccess: { pop: 4, sat: 3, noteEn: 'Players appreciated your classy sense of humor.', noteUk: 'Спільнота оцінила вашу легку самоіронію.' }
      })
    ]),

  ev('rnew_streamer_deal', 'rival_new', 9,
    'Rival Signs Big Streamer Exclusivity', 'Конкурент підписав великого стримера',
    'EmeraldCraft signed a weekend tournament deal, pulling eyes away from smaller servers.',
    'Конкурент підписав великий турнір, тимчасово перетягнувши увагу аудиторії.',
    [
      c('cozy_alt', 'Market as the Lag-Free Cozy Alternative ($120)', 'Позиціонуватись як затишна альтернатива ($120)', 'Captures players tired of crowded queues', 'Збирає втомлених від черг гравців', {
        costCents: 12000,
        onSuccess: { members: 15, pop: 6, sat: 4, noteEn: 'Players fleeing rival queues discovered your smooth world!', noteUk: 'Гравці, втомлені від черг, перейшли на ваш плавний сервер!' }
      }),
      c('wait_week', 'Save Budget for Next Week', 'Зберегти бюджет на наступний тиждень', 'No spend, mild pop dip', 'Без витрат, легкий спад популярності', {
        onSuccess: { pop: -3, rivalDelta: 5, noteEn: 'Hype quieted down after the weekend.', noteUk: 'Хайп вщух після вихідних.' }
      })
    ]),

  ev('rnew_price_war', 'rival_new', 11,
    'Competitor Slashes Supporter Prices', 'Конкурент обвалив ціни на підтримку',
    'A rival cut cosmetic membership tiers by 50% to chase quick volume.',
    'Конкурент знизив ціни на косметичні підписки на 50%.',
    [
      c('add_value', 'Add Fresh Cosmetic Emotes Instead ($110)', 'Додати нові косметичні емоції ($110)', 'Protects margins & builds loyalty', 'Береже прибуток і лояльність', {
        costCents: 11000,
        onSuccess: { cashCents: 22000, sat: 6, noteEn: 'Supporters loved the new cosmetics without a race to the bottom.', noteUk: 'Підписники оцінили нову косметику без демпінгу.' }
      }),
      c('hold_firm', 'Hold Current Tiers Steady', 'Залишити чесні ціни без змін', 'Free; slight revenue wobble', 'Безкоштовно; легке коливання доходу', {
        onSuccess: { noteEn: 'Core supporters stayed loyal.', noteUk: 'Основні підписники залишились вірними.' }
      })
    ]),

  ev('rnew_poach_dm', 'rival_new', 6,
    'Rival Recruiters Spamming Your Chat', 'Рекрутери конкурента спамлять у чаті',
    'Throwaway accounts are pasting another server’s IP in your public chat.',
    'Фейкові акаунти розсилають IP іншого сервера у вашому чаті.',
    [
      c('mod_filter', 'Upgrade Anti-Spam Chat Filter ($80)', 'Посилити антиспам-фільтр ($80)', 'Blocks recruiters cleanly', 'Надійно блокує спам', {
        costCents: 8000,
        onSuccess: { sat: 5, stability: 2, noteEn: 'Chat stayed clean and pleasant.', noteUk: 'Чат залишився чистим і приємним.' }
      }),
      c('mod_sweep', 'Let Moderator Sweep Spam Accounts', 'Доручити Модератору зачистку спаму', 'Moderator clears spammers for free with 0 burnout', 'Модератор блокує спамерів без витрат і вигорання', {
        requiredRole: 'moderator',
        onSuccess: { sat: 6, pop: 2, noteEn: 'Your Moderator banned every bot account in minutes and kept chat upbeat.', noteUk: 'Модератор за хвилини заблокував усі боти й зберіг теплу атмосферу в чаті.' }
      }),
      c('mod_manual', 'Moderate Chat Personally', 'Модерувати чат власноруч', 'Free, +6 burnout', 'Безкоштовно, +6 вигорання', {
        burnout: 6,
        onSuccess: { sat: 3, noteEn: 'Recruiters were swiftly muted and laughed out.', noteUk: 'Спамерів швидко заблокували.' }
      })
    ]),

  ev('rnew_friendly_alliance', 'rival_new', 10,
    'Friendly Rival Proposes Cross-Server Showcase', 'Дружній конкурент пропонує спільний фестиваль',
    'A respectful neighboring community suggests a joint weekend building showcase with cross-promotion.',
    'Дружня сусідня спільнота пропонує спільну виставку будівель із взаємною рекламою.',
    [
      c('join_alliance', 'Co-Host the Joint Showcase ($130)', 'Провести спільну виставку ($130)', 'Win-win audience exchange', 'Взаємовигідний обмін аудиторією', {
        costCents: 13000,
        onSuccess: { members: 20, pop: 9, sat: 7, noteEn: 'Both communities thrived and made cross-server friends!', noteUk: 'Обидві спільноти виросли й подружилися!' }
      }),
      c('keep_solo', 'Stay Independent', 'Залишитись незалежними', 'Zero risk', 'Без ризику', {
        onSuccess: { noteEn: 'You kept your brand independent.', noteUk: 'Ви зберегли незалежність бренду.' }
      })
    ]),

  // =========================================================================
  // 9. COMMUNITY DISPUTES & DRAMA (6)
  // =========================================================================
  ev('disp_grief_wave', 'disputes', 2,
    'Griefing Spree in Shopping District', 'Хвиля гріфінгу в торговому районі',
    'Several player shops were vandalized overnight; tensions are rising in chat.',
    'Уночі невідомі пошкодили кілька магазинів гравців — у чаті зростає напруга.',
    [
      c('investigate_restore', 'Rollback Shops & Tighten Claims ($100)', 'Відновити магазини й посилити приват ($100)', 'Restores trust immediately', 'Миттєво повертає довіру', {
        costCents: 10000,
        onSuccess: { sat: 8, pop: 4, noteEn: 'Every shop was restored and the griefer was caught!', noteUk: 'Усі магазини відновлено, а гріфера знайдено!' }
      }),
      c('mod_investigate', 'Assign Moderator to Trace Logs & Restore', 'Доручити Модератору розслідувати інцидент', 'Moderator restores shops cleanly with 0 burnout', 'Модератор розбирає логи й відновлює магазини без вигорання', {
        requiredRole: 'moderator',
        onSuccess: { sat: 9, pop: 4, noteEn: 'Your Moderator caught the griefer from block logs and restored every stall!', noteUk: 'Модератор вирахував гріфера за логами блоків і відновив кожну крамницю!' }
      }),
      c('handle_self', 'Investigate Logs Yourself', 'Перевірити логи власноруч', 'Free, +8 burnout', 'Безкоштовно, +8 вигорання', {
        burnout: 8,
        onSuccess: { sat: 5, noteEn: 'Long night reading logs, but justice prevailed.', noteUk: 'Довга ніч із логами, але справедливість перемогла.' }
      })
    ]),

  ev('disp_economy_inflation', 'disputes', 6,
    'In-Game Diamond Market Inflation', 'Інфляція діамантів в ігровій економіці',
    'Mega-farms flooded the in-game player market with cheap items; casual traders feel priced out.',
    'Мега-ферми завалили ігровий ринок ресурсами — казуальним торговцям важко конкурувати.',
    [
      c('sink_cosmetic', 'Add Community Monument Resource Sink ($70)', 'Додати спільний монумент для збору ресурсів ($70)', 'Fun cooperative solution!', 'Веселе кооперативне рішення!', {
        costCents: 7000,
        onSuccess: { sat: 8, pop: 4, noteEn: 'Rich players proudly donated surplus materials to build a grand spawn monument!', noteUk: 'Заможні гравці з радістю вклали надлишки в грандіозний монумент!' }
      }),
      c('tax_trades', 'Introduce Small In-Game Auction Fee', 'Ввести невеликий ігровий податок на аукціон', 'Balances market, minor grumbling', 'Балансує ринок, легке бурчання', {
        onSuccess: { sat: 2, noteEn: 'Prices stabilized cleanly within days.', noteUk: 'Ціни стабілізувалися за кілька днів.' }
      })
    ]),

  ev('disp_faction_rivalry', 'disputes', 5,
    'Heated Faction Border Dispute', 'Гаряча суперечка між фракціями за кордон',
    'Two big player towns are arguing fiercely over an unclaimed mountain valley.',
    'Два великі міста гравців сперечаються за незайняту гірську долину.',
    [
      c('diplomatic_event', 'Turn It Into a Friendly Build-Off!', 'Перетворити суперечку на дружній конкурс!', 'Free, +5 burnout; turns drama into fun', 'Безкоштовно, +5 вигорання; драма стає грою', {
        burnout: 5,
        onSuccess: { sat: 9, pop: 6, members: 6, noteEn: 'Both towns built epic rival watchtowers and became friends!', noteUk: 'Обидва міста звели епічні вежі й помирилися!' }
      }),
      c('draw_border', 'Draw a Neutral Park Boundary', 'Оголосити долину нейтральним парком', 'Fair & quick resolution', 'Швидке й справедливе рішення', {
        onSuccess: { sat: 4, noteEn: 'The neutral mountain park calmed tempers.', noteUk: 'Нейтральний парк заспокоїв пристрасті.' }
      })
    ]),

  ev('disp_chat_toxicity', 'disputes', 3,
    'Late-Night Chat Arguments', 'Нічні сварки в ігровому чаті',
    'Without off-peak moderation, late-night chat grew salty and discouraged cozy players.',
    'Уночі без модерації чат став токсичним і відлякує спокійних гравців.',
    [
      c('volunteer_mods', 'Recruit Trusted Community Helpers ($60)', 'Призначити помічників спільноти ($60)', 'Improves civility immediately', 'Одразу покращує атмосферу', {
        costCents: 6000,
        onSuccess: { sat: 7, pop: 4, noteEn: 'Respectful night-owl helpers kept chat warm 24/7.', noteUk: 'Нічні помічники зберегли приємний чат 24/7.' }
      }),
      c('strict_mute', 'Enable Strict Auto-Mute Rules', 'Увімкнути жорсткий автомут', 'Stops toxicity, minor false positives', 'Зупиняє токсичність, інколи спрацьовує зайве', {
        onSuccess: { sat: 2, noteEn: 'Chat quieted down, though a few jokes got flagged.', noteUk: 'Чат заспокоївся, хоча фільтр інколи чіпляв жарти.' }
      })
    ]),

  ev('disp_reset_debate', 'disputes', 14,
    'Veterans vs Newcomers: World Reset Debate', 'Ветерани проти новачків: чи робити вайп?',
    'Newcomers want a fresh world map; veterans treasure their year-old megabases.',
    'Новачки хочуть свіжу карту, а ветерани бережуть свої давні мегабази.',
    [
      c('resource_world', 'Open a Fresh Resource & Frontier Dimension ($160)', 'Відкрити новий ресурсний світ ($160)', 'Best of both worlds!', 'Задовольняє і ветеранів, і новачків!', {
        costCents: 16000,
        onSuccess: { sat: 10, pop: 6, members: 10, noteEn: 'Veterans kept their monuments while newcomers got untouched frontiers!', noteUk: 'Ветерани зберегли бази, а новачки отримали свіжі землі!' }
      }),
      c('keep_world', 'Promise No Wipe (Preserve History)', 'Пообіцяти збереження світу без вайпів', 'Keeps veterans loyal', 'Зберігає лояльність ветеранів', {
        onSuccess: { sat: 4, noteEn: 'Veterans cheered your commitment to permanent worlds.', noteUk: 'Ветерани оцінили повагу до їхньої праці.' }
      })
    ]),

  ev('disp_rule_exploit', 'disputes', 7,
    'Clever Duplication Glitch Discovered', 'Знайдено хитрий баг дюпу предметів',
    'A player privately reported a subtle item-duping exploit before it went public.',
    'Гравець приватно повідомив про баг дюпу до його поширення.',
    [
      c('bug_bounty', 'Patch Fast & Award Bug-Hunter Trophy ($90)', 'Швидко закрити баг і нагородити гравця ($90)', 'Encourages honest reporting', 'Заохочує чесні репорти', {
        costCents: 9000,
        onSuccess: { sat: 7, stability: 5, pop: 4, noteEn: 'Players praised your bug-bounty culture!', noteUk: 'Гравці високо оцінили культуру винагород за репорти!' }
      }),
      c('quiet_patch', 'Patch Quietly Yourself', 'Тихо виправити власноруч', 'Free, +5 burnout', 'Безкоштовно, +5 вигорання', {
        burnout: 5,
        onSuccess: { stability: 4, noteEn: 'Exploit sealed before anyone abused it.', noteUk: 'Вразливість закрито до масового використання.' }
      })
    ]),

  // =========================================================================
  // 10. POPULAR MOD & CONTENT RELEASES (6)
  // =========================================================================
  ev('mod_big_addon', 'mod_releases', 4,
    'Hot New Content Mod Sweeps Community', 'Новий хітовий контент-мод підкорив гравців',
    'Everyone on YouTube is playing a brand-new airship & sky-island mod.',
    'Усі на YouTube грають із новим модом на дирижаблі та небесні острови.',
    [
      c('spotlight_pack', 'Run a Modded Showcase Week ($140)', 'Провести тиждень модового шоу ($140)', 'Big surge of modded enthusiasts', 'Хвиля фанатів модів', {
        costCents: 14000,
        onSuccess: { members: 20, pop: 8, sat: 6, noteEn: 'Explorers and engineers loved trying fresh mechanics!', noteUk: 'Дослідники та інженери у захваті від новинок!' }
      }),
      c('keep_clean', 'Stay True to Your Curated Pack', 'Зберегти поточну збірку', 'Zero load risk', 'Без додаткового навантаження', {
        onSuccess: { stability: 4, noteEn: 'Clean, predictable server performance stayed rock solid.', noteUk: 'Продуктивність сервера залишилася стабільною.' }
      })
    ]),

  ev('mod_opt_breakthrough', 'mod_releases', 5,
    'Open-Source Tick Optimizer Breakthrough', 'Прорив в оптимізації тіків',
    'Open-source mod authors released a cleaner entity-ticking optimization technique.',
    'Автори open-source оптимізацій випустили новий алгоритм прискорення тіків.',
    [
      c('sponsor_oss', 'Donate to Mod Authors & Apply ($150)', 'Підтримати авторів і впровадити ($150)', 'Great karma + stability boost', 'Чудова репутація + стабільність', {
        costCents: 15000,
        onSuccess: { stability: 10, pop: 6, sat: 5, noteEn: 'Smoother ticks and huge respect from the modded community!', noteUk: 'Плавніші тіки та повага від усієї спільноти!' }
      }),
      c('apply_free', 'Apply Update Quietly (Free)', 'Просто оновити безкоштовно', 'Nice stability bump', 'Приємний приріст стабільності', {
        onSuccess: { stability: 6, noteEn: 'Server MSPT dropped noticeably.', noteUk: 'MSPT сервера помітно знизився.' }
      })
    ]),

  ev('mod_worldgen_bug', 'mod_releases', 7,
    'Quirky Biome Generation Glitch', 'Кумедний баг генерації біомів',
    'A tiny terrain quirk spawned a floating ocean spire that players find hilarious.',
    'Дивний баг генерації створив летючий океанський шпиль — гравці в захваті.',
    [
      c('preserve_landmark', 'Preserve It as a Server Landmark!', 'Зберегти як пам’ятку сервера!', 'Free fun + social buzz', 'Безкоштовний фан і активність', {
        onSuccess: { sat: 7, pop: 6, members: 8, noteEn: 'The Floating Spire became your server’s most photographed spot!', noteUk: 'Летючий Шпиль став найпопулярнішим місцем для скріншотів!' }
      }),
      c('regen_clean', 'Regenerate Cleanly ($60)', 'Перегенерувати чанк чисто ($60)', 'Tidy map, small stability gain', 'Охайна карта, трохи краща стабільність', {
        costCents: 6000,
        onSuccess: { stability: 4, noteEn: 'World edges look seamless again.', noteUk: 'Рельєф знову бездоганний.' }
      })
    ]),

  ev('mod_music_disc', 'mod_releases', 3,
    'Custom Datapack Questline Offered', 'Гравець написав авторський квест-датапак',
    'A talented community member created a 10-chapter Vanilla-friendly treasure questline.',
    'Талановитий гравець створив 10-етапний квест, сумісний навіть із Vanilla.',
    [
      c('launch_quest', 'Feature Questline With Rewards ($100)', 'Запустити квест із трофеями ($100)', 'Boosts explorers & retention', 'Підсилює дослідників і утримання', {
        costCents: 10000,
        onSuccess: { members: 14, sat: 9, pop: 6, noteEn: 'Players teamed up all week solving riddles!', noteUk: 'Гравці цілий тиждень разом розгадували загадки!' }
      }),
      c('add_quietly', 'Add as Optional Side Quest', 'Додати як необов’язковий квест', 'Free pleasant bonus', 'Безкоштовний приємний бонус', {
        onSuccess: { sat: 5, noteEn: 'Explorers enjoyed discovering the hidden quest.', noteUk: 'Дослідники з радістю знайшли прихований квест.' }
      })
    ]),

  ev('mod_boss_challenge', 'mod_releases', 9,
    'Hardcore Boss Arena Mod Trending', 'Популярний челендж з бос-ареною',
    'Combat players are craving a tough weekend boss rush event.',
    'Любителі боїв просять складний бос-раш на вихідні.',
    [
      c('setup_arena', 'Build Custom Boss Gauntlet ($160)', 'Створити бос-арену ($160)', 'Attracts fighters & veterans', 'Приваблює бійців і ветеранів', {
        costCents: 16000,
        onSuccess: { members: 17, sat: 7, pop: 6, noteEn: 'Squads cheered after toppling the final boss!', noteUk: 'Команди тріумфували після перемоги над фінальним босом!' }
      }),
      c('keep_cozy', 'Keep Server Peaceful', 'Зберегти мирний формат', 'Zero cost', 'Без витрат', {
        onSuccess: { sat: 2, noteEn: 'Builders kept enjoying calm survival.', noteUk: 'Будівельники спокійно продовжили свої проєкти.' }
      })
    ]),

  ev('mod_shader_photos', 'mod_releases', 6,
    'Screenshot Contest Goes Local Viral', 'Конкурс скріншотів розлетівся по чатах',
    'Players are posting gorgeous sunset photos of your world across Discord servers.',
    'Гравці діляться чудовими скріншотами заходу сонця на вашому сервері.',
    [
      c('feature_gallery', 'Launch Official Gallery & Prizes ($80)', 'Зробити галерею з призами ($80)', 'Great organic marketing', 'Чудова органічна реклама', {
        costCents: 8000,
        onSuccess: { members: 15, pop: 8, sat: 6, noteEn: 'Stunning screenshots drew builders from across forums!', noteUk: 'Красиві скріншоти привели будівельників з інших спільнот!' }
      }),
      c('pin_pics', 'Pin Favorites in Lobby', 'Закріпити найкращі у лобі', 'Free morale lift', 'Безкоштовний підйом настрою', {
        onSuccess: { sat: 4, pop: 3, noteEn: 'Artists felt genuinely appreciated.', noteUk: 'Автори відчули щиру підтримку.' }
      })
    ]),

  // =========================================================================
  // 11. SEASONAL & HOLIDAY EVENTS (6)
  // =========================================================================
  ev('seas_winter_fest', 'seasonal', 4,
    'Winter Snowfall & Gift Exchange', 'Зимовий фестиваль та обмін подарунками',
    'Winter snow is falling! Players want a Secret Santa gift plaza at spawn.',
    'Випав зимовий сніг! Гравці хочуть Таємного Санту та площу подарунків на спавні.',
    [
      c('grand_winter', 'Decorate Winter Plaza & Gifts ($180)', 'Прикрасити зимову площу ($180)', 'Huge satisfaction & supporter donations', 'Високий настрій і святкові донати', {
        costCents: 18000,
        onSuccess: { members: 20, sat: 12, pop: 8, cashCents: 28000, noteEn: 'The Secret Santa plaza created unforgettable holiday warmth!', noteUk: 'Зимова площа з подарунками створила неймовірну атмосферу!' }
      }),
      c('simple_tree', 'Put Up a Community Tree (Free)', 'Поставити спільну ялинку', '+4 burnout, cozy free tradition', '+4 вигорання, затишна традиція', {
        burnout: 4,
        onSuccess: { sat: 6, pop: 4, noteEn: 'Players happily hung handmade ornaments on the tree.', noteUk: 'Гравці з радістю прикрасили спільну ялинку.' }
      })
    ]),

  ev('seas_halloween', 'seasonal', 6,
    'Spooky Autumn Haunted Maze', 'Осінній містичний лабіринт',
    'Autumn vibes arrived — players are asking for a spooky haunted manor maze!',
    'Настала осінь — гравці мріють про моторошний лабіринт із загадками!',
    [
      c('haunted_manor', 'Build Haunted Manor Event ($150)', 'Збудувати містичний маєток ($150)', 'Draws explorers & social crowd', 'Залучає дослідників і друзів', {
        costCents: 15000,
        onSuccess: { members: 18, sat: 9, pop: 8, noteEn: 'Players streamed their maze runs laughing all weekend!', noteUk: 'Гравці зі сміхом проходили лабіринт усі вихідні!' }
      }),
      c('pumpkin_hats', 'Give Free Pumpkin Cosmetics', 'Видати безкоштовні гарбузові шапки', 'Free light festive cheer', 'Безкоштовний святковий настрій', {
        onSuccess: { sat: 5, pop: 3, noteEn: 'Everyone ran around spawn in festive pumpkins.', noteUk: 'Усі бігали по спавну у святкових гарбузах.' }
      })
    ]),

  ev('seas_spring_bloom', 'seasonal', 2,
    'Spring Blossom Garden Festival', 'Весняний фестиваль цвітіння',
    'Cherry groves are in bloom — builders want a spring garden showcase.',
    'Цвітуть сакури — будівельники пропонують весняний фестиваль садів.',
    [
      c('flower_fest', 'Host Blossom Showcase ($100)', 'Провести виставку садів ($100)', 'Attracts builders & casuals', 'Приваблює будівельників і казуалів', {
        costCents: 10000,
        onSuccess: { members: 15, sat: 8, pop: 6, noteEn: 'Lush cherry-blossom gardens transformed spawn!', noteUk: 'Квітучі сади сакур прикрасили весь спавн!' }
      }),
      c('seed_pack', 'Hand Out Free Flower Saplings', 'Роздати саджанці безкоштовно', 'Free gentle boost', 'Безкоштовний легкий бонус', {
        onSuccess: { sat: 4, noteEn: 'Players planted blossom lanes along every road.', noteUk: 'Гравці висадили алеї вздовж усіх доріг.' }
      })
    ]),

  ev('seas_summer_games', 'seasonal', 8,
    'Summer Boat-Ice & Elytra Games', 'Літні перегони на човнах і елітрах',
    'Summer vacation is in full swing — perfect time for a friendly Olympic mini-game weekend!',
    'Літні канікули в розпалі — ідеальний час для дружніх літніх змагань!',
    [
      c('summer_cup', 'Sponsor the Summer Cup ($200)', 'Провести Літній Кубок ($200)', 'Big turnout & viral clips', 'Велика явка та яскраві кліпи', {
        costCents: 20000,
        onSuccess: { members: 24, sat: 10, pop: 10, noteEn: 'Photo-finish ice-boat races became an instant legend!', noteUk: 'Фотофініш у перегонах на льоду став легендою сервера!' }
      }),
      c('mini_race', 'Run a Quick 1-Track Race', 'Провести швидкий заїзд на 1 трасі', 'Free, +5 burnout', 'Безкоштовно, +5 вигорання', {
        burnout: 5,
        onSuccess: { members: 10, sat: 6, pop: 4, noteEn: 'Simple, chaotic, and super fun!', noteUk: 'Просто, динамічно і дуже весело!' }
      })
    ]),

  ev('seas_anniversary', 'seasonal', 12,
    'Community Milestone Birthday', 'Святкування ювілею спільноти',
    'Your server hit an awesome milestone — regulars want fireworks and a group photo!',
    'Ваш сервер досяг круглої дати — гравці хочуть феєрверки та спільне фото!',
    [
      c('big_bash', 'Throw Anniversary Gala ($170)', 'Влаштувати святковий вечір ($170)', 'Huge loyalty & gifts', 'Висока лояльність і подарунки', {
        costCents: 17000,
        onSuccess: { members: 18, sat: 12, pop: 9, cashCents: 26000, noteEn: 'Fireworks lit the sky and supporters sent anniversary gifts!', noteUk: 'Небо сяяло феєрверками, а гравці привітали сервер донатами!' }
      }),
      c('group_photo', 'Host Fireworks & Group Photo (Free)', 'Феєрверки й спільне фото', '+3 burnout, heartwarming', '+3 вигорання, душевно', {
        burnout: 3,
        onSuccess: { sat: 8, pop: 5, noteEn: 'Everyone gathered around spawn for a memorable screenshot.', noteUk: 'Усі зібралися на спавні для пам’ятного фото.' }
      })
    ]),

  ev('seas_exam_slump', 'seasonal', 7,
    'Exam Season Quiet Week', 'Сесія та іспити — тихий тиждень',
    'Many student players are busy studying for exams this week.',
    'Багато гравців цього тижня зайняті підготовкою до іспитів.',
    [
      c('study_lofi', 'Add Cozy AFK Study Lounge ($50)', 'Зробити затишну лаунж-зону ($50)', 'Keeps regulars connected gently', 'Зберігає зв’язок зі спільнотою', {
        costCents: 5000,
        onSuccess: { sat: 6, burnout: -4, noteEn: 'Students loved dropping by for quick study breaks!', noteUk: 'Студенти із задоволенням заходили на короткі перерви!' }
      }),
      c('take_breather', 'Use Quiet Week to Rest & Tidy Up', 'Використати тихий тиждень для відпочинку', 'Recovers -8 burnout & +4 condition!', 'Відновлює -8 вигорання і +4 стану!', {
        onSuccess: { burnout: -8, condition: 4, noteEn: 'A calm week refreshed both you and your hardware.', noteUk: 'Спокійний тиждень відновив і вас, і обладнання.' }
      })
    ]),

  // =========================================================================
  // 12. EMPLOYEE ISSUES & TEAM MOMENTS (6)
  // =========================================================================
  ev('team_bonus_request', 'team', 5,
    'Star Employee Asks for a Spot Bonus', 'Ключовий працівник просить премію',
    'After pulling extra hours keeping the network smooth, a team member asks for a one-time bonus.',
    'Після напруженого тижня один із працівників просить одноразову премію.',
    [
      c('pay_bonus', 'Grant Generous Bonus ($220)', 'Виплатити щедру премію ($220)', 'Big boost to team output & stability', 'Помітний ріст ефективності команди', {
        costCents: 22000,
        onSuccess: { stability: 8, sat: 7, pop: 4, noteEn: 'Energized staff went above and beyond all week!', noteUk: 'Вмотивована команда перевершила очікування!' }
      }),
      c('day_off', 'Give Paid Time Off Instead', 'Надати вихідний замість премії', 'Free; +5 personal burnout covering shift', 'Безкоштовно; +5 вигорання за підміну', {
        burnout: 5,
        onSuccess: { sat: 3, noteEn: 'Your teammate returned refreshed and grateful.', noteUk: 'Працівник повернувся відпочилим і вдячним.' }
      }),
      c('decline_bonus', 'Decline Politely', 'Чемно відмовити', 'Saves cash, slight morale dip', 'Зберігає кошти, легкий спад мотивації', {
        onSuccess: { stability: -4, sat: -3, noteEn: 'Work continued, though enthusiasm cooled slightly.', noteUk: 'Робота тривала, але ентузіазм трохи зменшився.' }
      })
    ], { prereq: { needsStaff: true } }),

  ev('team_poach_offer', 'team', 8,
    'Competitor Tries to Recruit Your Staff', 'Конкурент переманює вашого працівника',
    'A rival hosting network offered your best team member a signing bonus.',
    'Мережа-конкурент запропонувала вашому спеціалісту бонус за перехід.',
    [
      c('counter_offer', 'Match With Retention Perks ($280)', 'Втримати бонусом і умовами ($280)', 'Keeps your team intact & loyal', 'Зберігає команду й лояльність', {
        costCents: 28000,
        onSuccess: { stability: 6, sat: 5, noteEn: 'They turned down the rival and doubled down on your vision!', noteUk: 'Спеціаліст відмовив конкуренту й залишився з вами!' }
      }),
      c('heart_to_heart', 'Pitch Shared Long-Term Vision', 'Поговорити про спільне майбутнє', 'Free; risky if satisfaction < 72', 'Безкоштовно; ризик при настрої < 72', {
        risk: 'medium', needStability: 72,
        onSuccess: { sat: 4, noteEn: 'Strong team culture won out over quick money.', noteUk: 'Сильна командна культура перемогла гроші.' },
        onFail: { stability: -8, pop: -4, noteEn: 'Distraction slowed team output this week.', noteUk: 'Сумніви знизили ефективність команди цього тижня.' }
      })
    ], { prereq: { needsStaff: true } }),

  ev('team_innovation', 'team', 4,
    'Team Pitches an Automation Shortcut', 'Команда запропонувала розумну автоматизацію',
    'Your staff drafted a smart workflow script to cut routine weekly chores in half.',
    'Команда придумала скрипт, що вдвічі скорочує рутинні щотижневі задачі.',
    [
      c('fund_tool', 'Fund Tooling & Testing ($130)', 'Профінансувати розробку ($130)', 'Permanent burnout relief + stability', 'Зменшує вигорання та додає стабільності', {
        costCents: 13000,
        onSuccess: { burnout: -10, stability: 7, noteEn: 'The new automation script made weekly operations effortless!', noteUk: 'Нова автоматизація помітно полегшила роботу!' }
      }),
      c('keep_manual', 'Stick to Current Process', 'Залишити звичний процес', 'Zero cost', 'Без витрат', {
        onSuccess: { noteEn: 'Routine operations stayed unchanged.', noteUk: 'Звичні процеси залишились без змін.' }
      })
    ], { prereq: { needsStaff: true } }),

  ev('team_burnout_help', 'team', 3,
    'Team Notices You Look Exhausted', 'Команда помітила вашу втому',
    'Your employees offered to cover routine checks so you can step away and recharge.',
    'Працівники пропонують перебрати рутину, щоб ви могли відпочити.',
    [
      c('take_rest', 'Accept & Take a Breather', 'Прийняти допомогу й відпочити', 'Recovers -14 burnout immediately!', 'Миттєво відновлює -14 вигорання!', {
        onSuccess: { burnout: -14, sat: 3, noteEn: 'You came back energized and sharp!', noteUk: 'Ви повернулися сповнені сил і натхнення!' }
      }),
      c('work_together', 'Pair Up on a Big Polish Sprint ($90)', 'Разом провести спринт покращень ($90)', '+4 burnout, big stability & quality jump', '+4 вигорання, стрибок якості', {
        costCents: 9000, burnout: 4,
        onSuccess: { stability: 9, sat: 6, pop: 4, noteEn: 'Teamwork delivered an ultra-polished week!', noteUk: 'Спільний спринт дав блискучий результат!' }
      })
    ], { prereq: { needsStaff: true } }),

  ev('team_freelancer_offer', 'team', 3,
    'Talented Freelancer Offers 1-Week Trial', 'Талановитий фрілансер пропонує тест-тиждень',
    'An experienced Minecraft builder/editor offers a one-week freelance sprint at a friendly rate.',
    'Досвідчений білдер і монтажер пропонує тижневий спринт за вигідною ціною.',
    [
      c('hire_sprint', 'Book the 1-Week Sprint ($160)', 'Замовити тижневий спринт ($160)', 'No ongoing salary; instant polish & hype', 'Без постійної зарплати; швидкий буст', {
        costCents: 16000,
        onSuccess: { members: 16, pop: 7, sat: 6, noteEn: 'Fresh spawn polish and promo clips wowed players!', noteUk: 'Оновлений спавн і кліпи вразили спільноту!' }
      }),
      c('skip_freelance', 'Pass for Now', 'Відкласти', 'Keep cash', 'Зберегти бюджет', {
        onSuccess: { noteEn: 'You kept cash for permanent upgrades.', noteUk: 'Ви зберегли кошти на постійні покращення.' }
      })
    ]),

  ev('team_training_workshop', 'team', 6,
    'Hosting Ops Workshop Available', 'Доступний воркшоп для команди',
    'A practical community-management & server-tuning workshop opens this week.',
    'Цього тижня проходить практичний воркшоп з оптимізації та ком’юніті-менеджменту.',
    [
      c('enroll_team', 'Enroll Your Team ($190)', 'Записати команду ($190)', 'Lifts stability, satisfaction & pop', 'Підвищує стабільність, настрій і популярність', {
        costCents: 19000,
        onSuccess: { stability: 8, sat: 7, pop: 5, noteEn: 'Your team applied fresh best practices immediately!', noteUk: 'Команда одразу застосувала нові практики!' }
      }),
      c('self_study', 'Read Free Notes Yourself', 'Прочитати конспект самостійно', 'Free, +4 burnout, +4 stability', 'Безкоштовно, +4 вигорання, +4 стабільності', {
        burnout: 4,
        onSuccess: { stability: 4, noteEn: 'Useful tips tuned your main server smoothly.', noteUk: 'Корисні поради покращили роботу сервера.' }
      })
    ], { prereq: { needsStaff: true } }),

  // =========================================================================
  // 13. INTERNET / ISP & ROUTING PROBLEMS (6)
  // =========================================================================
  ev('isp_fiber_cut', 'isp', 4,
    'Regional Fiber Cable Cut', 'Пошкодження магістрального кабелю',
    'Road construction clipped a nearby ISP trunk line, causing high ping for distant players.',
    'Дорожні роботи зачепили магістральний кабель — у частини гравців підскочив пінг.',
    [
      c('reroute_proxy', 'Rent Temporary Backup Relay ($170)', 'Орендувати резервний маршрут ($170)', 'Restores crisp ping right away', 'Одразу повертає низький пінг', {
        costCents: 17000,
        onSuccess: { stability: 7, sat: 5, noteEn: 'Backup routing kept latency smooth while crews fixed the fiber.', noteUk: 'Резервний маршрут зберіг комфортний пінг.' }
      }),
      c('wait_isp', 'Wait for ISP Repair Crew', 'Чекати ремонту провайдера', 'Free; temporary ping complaints', 'Безкоштовно; тимчасові скарги на пінг', {
        onSuccess: { stability: -6, sat: -5, noteEn: 'Ping remained bumpy for two evenings before recovering.', noteUk: 'Пінг стрибав два вечори до завершення ремонту.' }
      })
    ]),

  ev('isp_promo_upgrade', 'isp', 5,
    'ISP Offers Business-Grade Routing Trial', 'Провайдер пропонує бізнес-маршрутизацію',
    'Your ISP offers a promotional low-latency peering setup for gamers.',
    'Провайдер пропонує підключити прямий ігровий піринг зі знижкою.',
    [
      c('accept_peering', 'Enable Gamer Peering ($150)', 'Підключити ігровий піринг ($150)', 'Improves ping & attracts PvP fans', 'Знижує пінг і приваблює PvP-гравців', {
        costCents: 15000,
        onSuccess: { stability: 7, members: 12, sat: 6, noteEn: 'Noticeably snappier combat delighted players!', noteUk: 'Чіткий відгук у боях порадував гравців!' }
      }),
      c('keep_plan', 'Stay on Standard Routing', 'Залишити звичайний тариф', 'No spend', 'Без витрат', {
        onSuccess: { noteEn: 'Current connection kept chugging along.', noteUk: 'Поточне підключення працює без змін.' }
      })
    ]),

  ev('isp_packet_loss', 'isp', 6,
    'Evening Packet Loss Mystery', 'Вечірні втрати пакетів',
    'Players report rubberbanding between 19:00 and 22:00 even though TPS is a clean 20.0.',
    'Гравці скаржаться на відкати ввечері, хоча TPS стабільно тримається на 20.0.',
    [
      c('diag_switch', 'Replace Aging Router & Cables ($130)', 'Замінити роутер і кабелі ($130)', 'Solves hidden network bottleneck', 'Усуває приховане мережеве вузьке місце', {
        costCents: 13000,
        onSuccess: { stability: 9, sat: 6, noteEn: 'Packet loss dropped to 0.0% — great diagnosis!', noteUk: 'Втрата пакетів впала до 0.0% — чудова діагностика!' }
      }),
      c('blame_mc', 'Restart Minecraft Only', 'Лише перезапустити Minecraft', 'Free, misses root network cause', 'Безкоштовно, але не усуває причину', {
        onSuccess: { sat: -5, stability: -4, noteEn: 'Because the bottleneck was network hardware, rubberbanding lingered.', noteUk: 'Проблема була в мережі, тому відкати частково залишились.' }
      })
    ]),

  ev('isp_overseas_players', 'isp', 8,
    'Overseas Community Wants to Join', 'Спільнота з іншого континенту хоче грати у вас',
    'A group of 20 overseas players loves your style, but worries about trans-oceanic ping.',
    'Група з 20 гравців з іншого регіону хоче приєднатися, але хвилюється через пінг.',
    [
      c('edge_relay', 'Optimize Compression & Edge Proxy ($180)', 'Налаштувати edge-проксі ($180)', 'Welcomes global players smoothly', 'Комфортно приймає глобальну аудиторію', {
        costCents: 18000,
        onSuccess: { members: 20, pop: 7, sat: 5, noteEn: 'International players joined smoothly across time zones!', noteUk: 'Міжнародні гравці комфортно грають у різні часові пояси!' }
      }),
      c('welcome_honest', 'Welcome Them With Honest Ping Note', 'Чесно попередити про пінг і запросити', 'Free, partial joins', 'Безкоштовно, частковий приплив', {
        onSuccess: { members: 9, sat: 2, noteEn: 'Builders and cozy players didn’t mind the extra latency.', noteUk: 'Будівельникам легка затримка не завадила.' }
      })
    ]),

  ev('isp_maintenance_window', 'isp', 3,
    'ISP Announces 3 AM Maintenance', 'Нічні техроботи провайдера о 3:00',
    'Your ISP scheduled a 90-minute night upgrade this Thursday.',
    'Провайдер запланував 90-хвилинне нічне оновлення цього четверга.',
    [
      c('announce_backup', 'Announce Early & Run Auto-Backups', 'Попередити завчасно і зробити бекап', 'Free, players respect transparency', 'Безкоштовно, гравці цінують прозорість', {
        onSuccess: { sat: 4, stability: 4, noteEn: 'Clean notice + fresh backups turned downtime into a non-issue.', noteUk: 'Завчасне попередження зробило паузу майже непомітною.' }
      }),
      c('mobile_failover', 'Setup Temporary Cellular Failover ($90)', 'Підключити мобільний резерв ($90)', 'Zero downtime during maintenance', 'Нуль простою під час техробіт', {
        costCents: 9000,
        onSuccess: { stability: 7, sat: 5, noteEn: 'Night-owl players stayed connected seamlessly!', noteUk: 'Нічні гравці навіть не помітили робіт!' }
      })
    ]),

  ev('isp_ip_reputation', 'isp', 9,
    'Old IP Block Flagged by Spam Filter', 'Старий IP потрапив у чужий фільтр',
    'A recycled IP from your ISP was previously used by spammers, blocking some players’ routers.',
    'Отриманий IP колись належав спамерам — частина роутерів блокує вхід.',
    [
      c('clean_static_ip', 'Lease Clean Dedicated Static IP ($120)', 'Орендувати чистий статичний IP ($120)', 'Fixes access permanently', 'Назавжди вирішує проблему доступу', {
        costCents: 12000,
        onSuccess: { stability: 6, members: 8, sat: 4, noteEn: 'Clean static IP unblocked every affected player.', noteUk: 'Чистий IP миттєво розблокував усіх гравців.' }
      }),
      c('file_ticket', 'Wait on ISP Delisting Ticket', 'Чекати відповіді підтримки провайдера', 'Free, slow resolution', 'Безкоштовно, повільне вирішення', {
        onSuccess: { members: -3, sat: -3, noteEn: 'Took 5 days to clear the blocklist.', noteUk: 'Зняття блокування зайняло 5 днів.' }
      })
    ]),

  // =========================================================================
  // 14. OPERATING COSTS & POWER TARIFFS (6)
  // =========================================================================
  ev('cost_power_tariff', 'costs', 5,
    'Seasonal Electricity Tariff Spike', 'Сезонне підвищення тарифів на світло',
    'Local power rates rose temporarily due to peak grid demand.',
    'Тимчасово зросли місцеві тарифи на електроенергію.',
    [
      c('power_tuning', 'Enable Eco Power Profiles ($70)', 'Увімкнути енергоефективний режим ($70)', 'Offsets the bill spike cleanly', 'Компенсує зростання рахунків', {
        costCents: 7000,
        onSuccess: { cashCents: 11000, stability: 2, noteEn: 'Smart idle power tuning saved more than it cost!', noteUk: 'Розумний енергопрофіль окупився того ж тижня!' }
      }),
      c('absorb_bill', 'Absorb One-Time Surcharge ($140)', 'Оплатити разову доплату ($140)', 'Full performance maintained', 'Максимальна продуктивність без змін', {
        costCents: 14000,
        onSuccess: { stability: 3, noteEn: 'Full clock speeds maintained without disruption.', noteUk: 'Сервери працювали на повній потужності.' }
      }),
      c('throttle_peak', 'Throttle View Distance During Peak Hours', 'Знизити дальність промальовки в пікові години', 'Free, saves electricity; minor player annoyance', 'Безкоштовно, економить світло; легке невдоволення', {
        onSuccess: { sat: -3, stability: -2, noteEn: 'Trimming chunk distance shaved off peak power costs for free.', noteUk: 'Тимчасове зниження дальності промальовки допомогло заощадити без витрат.' }
      })
    ]),

  ev('cost_solar_rebate', 'costs', 10,
    'Green Energy Hosting Rebate', 'Еко-знижка за енергоефективність',
    'A local green-tech initiative offers a rebate for clean, low-waste computing setups.',
    'Місцева еко-програма надає грант за енергоефективне обладнання.',
    [
      c('apply_green', 'Audit Efficiency & Claim Rebate', 'Пройти аудит і отримати грант', 'Free, +4 burnout, +$320 cash + rep!', 'Безкоштовно, +4 вигорання, +$320 і репутація!', {
        burnout: 4,
        onSuccess: { cashCents: 32000, pop: 5, noteEn: 'Approved! You earned a $320 green efficiency rebate.', noteUk: 'Схвалено! Ви отримали $320 еко-відшкодування.' }
      }),
      c('skip_paperwork', 'Skip Paperwork', 'Пропустити паперову роботу', 'Save energy', 'Зберегти сили', {
        onSuccess: { burnout: -2, noteEn: 'Kept your week stress-free.', noteUk: 'Тиждень минув без зайвої бюрократії.' }
      })
    ]),

  ev('cost_domain_renewal', 'costs', 8,
    'Multi-Year Domain Renewal Deal', 'Вигідне продовження домену',
    'Your registrar offers a 5-year domain lock with free DDoS-safe DNS.',
    'Реєстратор пропонує вигідне продовження домену на 5 років із захищеним DNS.',
    [
      c('lock_domain', 'Lock In Domain & Protection ($160)', 'Закріпити домен і захист ($160)', 'Boosts brand trust & stability', 'Підсилює довіру та стабільність', {
        costCents: 16000,
        onSuccess: { pop: 5, stability: 5, noteEn: 'Long-term domain lock reassured players you are here to stay!', noteUk: 'Гравці побачили, що проєкт налаштований надовго!' }
      }),
      c('renew_basic', 'Basic Renewal ($40)', 'Базове продовження ($40)', 'Minimal cost', 'Мінімальні витрати', {
        costCents: 4000,
        onSuccess: { noteEn: 'Domain renewed smoothly for another year.', noteUk: 'Домен успішно продовжено.' }
      }),
      c('keep_current_dns', 'Keep Current Monthly Plan', 'Залишити поточний щомісячний тариф', 'Free, skips the multi-year discount', 'Безкоштовно, без довгострокової знижки', {
        onSuccess: { noteEn: 'You skipped the registrar promo and kept cash on hand.', noteUk: 'Ви пропустили акцію реєстратора й зберегли гроші в бюджеті.' }
      })
    ]),

  ev('cost_cooling_tax', 'costs', 12,
    'Datacenter Colocation Rack Fee Adjustment', 'Коригування вартості стійки в дата-центрі',
    'Rack facility utilities rose slightly this quarter.',
    'У дата-центрі дещо зросла вартість обслуговування стійок.',
    [
      c('renegotiate', 'Negotiate Multi-Host Bundle Discount', 'Домовитись про пакетну знижку', 'Free, +5 burnout; cuts surcharge', 'Безкоштовно, +5 вигорання; зменшує доплату', {
        burnout: 5,
        onSuccess: { cashCents: 15000, noteEn: 'Smart negotiation won you a loyalty credit!', noteUk: 'Вдалі переговори принесли знижку лояльності!' }
      }),
      c('pay_fee', 'Accept Standard Adjustment ($180)', 'Оплатити стандартну різницю ($180)', 'Zero hassle', 'Без клопоту', {
        costCents: 18000,
        onSuccess: { stability: 3, noteEn: 'Priority datacenter support remained active.', noteUk: 'Пріоритетна підтримка дата-центру збережена.' }
      })
    ], { prereq: { needsMultiHost: true } }),

  ev('cost_hardware_sale', 'costs', 4,
    'Component Supplier Flash Rebate', 'Знижка від постачальника заліза',
    'A local electronics shop is running a 1-week loyalty cashback on server parts.',
    'Локальний магазин електроніки дає кешбек на серверні комплектуючі.',
    [
      c('claim_credit', 'Order Preventive Spare Parts ($100)', 'Замовити запасні модулі ($100)', 'Repairs wear & adds $160 value', 'Зменшує знос і заощаджує кошти', {
        costCents: 10000,
        onSuccess: { condition: 15, stability: 5, noteEn: 'Fresh thermal paste and spares made every machine purr!', noteUk: 'Нова термопаста й запчастини оновили техніку!' }
      }),
      c('cash_voucher', 'Take Small Partner Voucher (+$120)', 'Взяти партнерський ваучер (+$120)', 'Instant cash boost', 'Миттєвий плюс до бюджету', {
        onSuccess: { cashCents: 12000, noteEn: 'Nice $120 hardware rebate added to treasury.', noteUk: 'Отримано $120 кешбеку на рахунок.' }
      })
    ]),

  ev('cost_billing_audit', 'costs', 6,
    'Unused Subscriptions Found in Audit', 'Знайдено зайві підписки в аудиті',
    'You spotted legacy test services quietly billing your account every month.',
    'Ви знайшли старі тестові сервіси, за які непомітно списувались кошти.',
    [
      c('cancel_waste', 'Clean Up Subscriptions Now', 'Скасувати зайві сервіси', 'Recovers $180 refund immediately!', 'Повертає $180 одразу!', {
        onSuccess: { cashCents: 18000, noteEn: 'Trimmed waste and recovered $180 in billing credits!', noteUk: 'Прибрано зайві витрати й повернуто $180!' }
      }),
      c('repurpose_dev', 'Repurpose Into Staging Test Box', 'Перетворити на тестовий стенд', 'Boosts stability +6', 'Підвищує стабільність на +6', {
        onSuccess: { stability: 6, noteEn: 'Testing updates on staging prevented live glitches.', noteUk: 'Тестовий стенд захистив основні світи від багів.' }
      })
    ]),

  // =========================================================================
  // 15. SPONSORSHIP & BRAND OPPORTUNITIES (6)
  // =========================================================================
  ev('spon_keyboard_brand', 'sponsors', 5,
    'Gaming Peripheral Brand Sponsorship', 'Спонсорство від бренду ігрових девайсів',
    'A clean gaming keyboard brand offers $450 for a tasteful lobby banner this week.',
    'Бренд ігрових клавіатур пропонує $450 за охайний банер у лобі цього тижня.',
    [
      c('accept_clean', 'Accept Tasteful Banner (+$450)', 'Прийняти охайний банер (+$450)', 'Great cash, tiny cosmetic ad presence', 'Чудовий дохід, мінімальний банер', {
        onSuccess: { cashCents: 45000, sat: -1, pop: 2, noteEn: 'Players didn’t mind the clean banner and $450 boosted your budget!', noteUk: 'Акуратний банер не заважав гравцям, а $450 підсилили бюджет!' }
      }),
      c('giveaway_split', 'Turn Half Into Community Giveaway (+$220)', 'Половину віддати на розіграш гравцям (+$220)', 'Cash + big satisfaction & hype!', 'Гроші + величезне задоволення гравців!', {
        onSuccess: { cashCents: 22000, sat: 9, pop: 8, members: 14, noteEn: 'Players cheered the peripheral giveaway and told their friends!', noteUk: 'Гравці у захваті від розіграшу й запросили друзів!' }
      }),
      c('decline_ad', 'Keep Lobby 100% Ad-Free', 'Залишити лобі повністю без реклами', 'Boosts pure brand reputation', 'Підсилює чисту репутацію', {
        onSuccess: { pop: 4, sat: 4, noteEn: 'Community loved your strictly ad-free aesthetic.', noteUk: 'Спільнота оцінила відсутність будь-якої реклами.' }
      })
    ]),

  ev('spon_sketchy_crypto', 'sponsors', 6,
    'Suspicious High-Paying Crypto Offer', 'Підозріла дорога реклама сумнівного проєкту',
    'An unknown promoter offers $900 to blast pop-up links to all your players.',
    'Невідомий рекламодавець пропонує $900 за нав’язливі посилання в чаті.',
    [
      c('reject_public', 'Reject & Warn Community', 'Відхилити й попередити спільноту', 'Protects players; huge trust gain!', 'Захищає гравців і піднімає довіру!', {
        onSuccess: { pop: 9, sat: 8, noteEn: 'Players deeply respected you for refusing shady sponsors!', noteUk: 'Гравці дуже поважають вашу принциповість!' }
      }),
      c('take_cash', 'Take the $900 Anyway', 'Взяти $900 попри ризик', 'Big cash, severe reputation backlash!', 'Великі гроші, сильний удар по репутації!', {
        onSuccess: { cashCents: 90000, pop: -18, sat: -16, members: -12, noteEn: 'Quick cash arrived, but angry regulars left over spam links.', noteUk: 'Гроші прийшли, але обурені гравці пішли через спам.' }
      })
    ]),

  ev('spon_energy_drink', 'sponsors', 9,
    'Soda Brand Parkour Cup Sponsorship', 'Бренд напоїв спонсорує паркур-кубок',
    'A playful soda brand wants to sponsor a weekend Minecraft parkour cup for $550.',
    'Бренд безалкогольних напоїв пропонує $550 за проведення паркур-кубка на вихідних.',
    [
      c('run_cup', 'Host the Sponsored Cup (+$550)', 'Провести спонсорський кубок (+$550)', '+6 burnout, great cash & turnout', '+6 вигорання, гарні гроші та онлайн', {
        burnout: 6,
        onSuccess: { cashCents: 55000, members: 16, pop: 6, sat: 4, noteEn: 'Fun weekend races paid for your next hardware tier!', noteUk: 'Веселі перегони окупили наступний апгрейд заліза!' }
      }),
      c('media_run_cup', 'Let Media Team Produce the Cup (+$620)', 'Доручити Медіа-команді провести кубок (+$620)', 'Media Team hosts & clips highlights with 0 burnout', 'Медіа-команда проводить івент і знімає хайлайти без вигорання', {
        requiredRole: 'media_team',
        onSuccess: { cashCents: 62000, members: 22, pop: 9, sat: 6, noteEn: 'Your Media Team turned the cup into a smash-hit highlight reel!', noteUk: 'Медіа-команда перетворила кубок на яскравий ролик із купою нових гравців!' }
      }),
      c('decline_cup', 'Skip This Week', 'Пропустити цього тижня', 'Save energy', 'Зберегти сили', {
        onSuccess: { noteEn: 'You kept the calendar light.', noteUk: 'Ви залишили тиждень вільним.' }
      })
    ]),

  ev('spon_indie_game', 'sponsors', 7,
    'Indie Dev Cross-Promotion', 'Крос-промо з інді-розробником',
    'A friendly indie studio wants to trade shout-outs with your Minecraft community.',
    'Дружня інді-студія пропонує взаємний піар із вашою спільнотою.',
    [
      c('cross_promo', 'Do Friendly Shout-Out Swap', 'Обмінятися згадками', 'Free mutual discovery', 'Безкоштовне взаємне зростання', {
        onSuccess: { members: 14, pop: 6, sat: 3, noteEn: 'Curious indie gamers hopped in to explore your world!', noteUk: 'Фанати інді-ігор із цікавістю завітали на сервер!' }
      }),
      c('pass_indie', 'Politely Pass', 'Чемно відмовити', 'No change', 'Без змін', {
        onSuccess: { noteEn: 'Kept announcements strictly Minecraft-only.', noteUk: 'Новини залишилися суто про Minecraft.' }
      })
    ]),

  ev('spon_merch_collab', 'sponsors', 11,
    'Community Merch Plushie Pre-Order', 'Лімітований мерч від фанатів',
    'A fan artist designed an adorable server mascot plushie with zero upfront risk.',
    'Художник зі спільноти створив милий дизайн талісмана сервера для лімітованого мерчу.',
    [
      c('launch_plush', 'Approve Official Mascot Collab ($120)', 'Підтримати випуск талісмана ($120)', 'Strong revenue + huge brand love', 'Дохід + любов спільноти', {
        costCents: 12000,
        onSuccess: { cashCents: 48000, pop: 10, sat: 9, noteEn: 'The mascot plushie sold out its first batch in two days!', noteUk: 'Перша партія розлетілася за два дні!' }
      }),
      c('digital_only', 'Make It a Free In-Game Banner Instead', 'Зробити безкоштовний ігровий банер', 'Free goodwill', 'Безкоштовна радість гравцям', {
        onSuccess: { sat: 6, pop: 4, noteEn: 'Players proudly hung the mascot banner on their castles.', noteUk: 'Гравці прикрасили банером свої замки.' }
      })
    ]),

  ev('spon_cloud_credits', 'sponsors', 8,
    'Developer Startup Hosting Credits', 'Грант для молодих проєктів',
    'An open-source developer program offers $400 in infrastructure support for educational server blogs.',
    'Open-source програма пропонує $400 за статтю про оптимізацію вашого сервера.',
    [
      c('write_post', 'Write Technical Optimization Post', 'Написати статтю про оптимізацію', '+7 burnout, +$400 + reputation!', '+7 вигорання, +$400 і репутація!', {
        burnout: 7,
        onSuccess: { cashCents: 40000, pop: 7, noteEn: 'Your transparent TPS engineering write-up went viral among server admins!', noteUk: 'Ваша стаття про оптимізацію TPS стала популярною серед адмінів!' }
      }),
      c('skip_blog', 'Too Busy Right Now', 'Немає часу цього тижня', 'Save energy', 'Зберегти сили', {
        onSuccess: { noteEn: 'You saved your energy for in-game management.', noteUk: 'Ви зберегли сили для керування сервером.' }
      })
    ]),

  // =========================================================================
  // 16. COMMUNITY REQUESTS (6)
  // =========================================================================
  ev('req_player_warps', 'requests', 2,
    'Players Request Public Town Warps', 'Гравці просять публічні варпи до міст',
    'Builders want an easy directory of player-built towns so newcomers can visit.',
    'Будівельники хочуть зручний каталог міст, щоб новачки могли ходити в гості.',
    [
      c('add_warps', 'Set Up Clean Town Directory ($70)', 'Створити каталог міст ($70)', 'Big satisfaction boost for builders & social', 'Радість для будівельників і соц-гравців', {
        costCents: 7000,
        onSuccess: { sat: 8, pop: 5, members: 7, noteEn: 'Players spent all weekend touring each other’s towns!', noteUk: 'Гравці всі вихідні ходили на екскурсії по містах!' }
      }),
      c('rail_network', 'Encourage Nether Ice-Rail Roads Instead', 'Запропонувати мережу доріг у Незері', 'Free, loved by Vanilla purists', 'Безкоштовно, подобається фанатам Vanilla', {
        onSuccess: { sat: 5, noteEn: 'Engineers teamed up to build an epic Nether highway!', noteUk: 'Інженери дружно збудували епічну трасу в Незері!' }
      })
    ]),

  ev('req_creative_plot', 'requests', 5,
    'Builders Ask for a Creative Test World', 'Будівельники просять креативний світ для тестів',
    'Architects want a side creative area to prototype huge builds before gathering survival materials.',
    'Архітектори хочуть креативну зону для планування масштабних проєктів.',
    [
      c('open_sandbox', 'Enable Light Prototype Plot Area ($120)', 'Додати легку зону для прототипів ($120)', 'Great retention for builders', 'Високе утримання будівельників', {
        costCents: 12000,
        onSuccess: { sat: 9, members: 10, pop: 5, noteEn: 'Spectacular new builds started popping up across survival!', noteUk: 'На виживанні почали з’являтися неймовірні проєкти!' }
      }),
      c('keep_pure', 'Keep Pure Survival Only', 'Залишити чисте виживання', 'Zero RAM impact', 'Без додаткового навантаження RAM', {
        onSuccess: { stability: 3, noteEn: 'Survival purists appreciated keeping one unified world.', noteUk: 'Фанати чистого виживання оцінили єдиний світ.' }
      })
    ]),

  ev('req_voice_chat', 'requests', 3,
    'Community Poll: Proximity Voice Chat', 'Опитування: голосовий чат поруч',
    '82% of voters say optional proximity voice chat would make hangouts way funnier.',
    '82% опитаних хочуть опціональний голосовий чат для живого спілкування.',
    [
      c('enable_voice', 'Configure Optional Voice Relay ($110)', 'Налаштувати голосовий релей ($110)', 'Huge social & retention boost', 'Потужний буст для спілкування', {
        costCents: 11000,
        onSuccess: { sat: 10, pop: 8, members: 14, noteEn: 'Hilarious voice moments turned casuals into tight-knit friends!', noteUk: 'Живий голос перетворив новачків на справжніх друзів!' }
      }),
      c('text_only', 'Stick to Text Chat Only', 'Залишити лише текстовий чат', 'Saves bandwidth', 'Економить канал мережі', {
        onSuccess: { stability: 3, sat: -2, noteEn: 'Text chat stayed calm and low-bandwidth.', noteUk: 'Текстовий чат зберіг мінімальне навантаження.' }
      })
    ]),

  ev('req_cosmetic_pets', 'requests', 6,
    'Supporters Ask for Cosmetic Shoulder Pets', 'Підписники просять косметичних улюбленців',
    'Regulars want cute non-gameplay shoulder pets as an optional supporter thank-you.',
    'Постійні гравці просять милих косметичних улюбленців за підтримку сервера.',
    [
      c('commission_pets', 'Commission Cute Cosmetic Pets ($150)', 'Додати косметичних улюбленців ($150)', 'Boosts voluntary supporter revenue!', 'Піднімає добровільну підтримку!', {
        costCents: 15000,
        onSuccess: { cashCents: 38000, sat: 7, pop: 4, noteEn: 'Tiny cosmetic parrots & bees funded a full week of upgrades!', noteUk: 'Милі косметичні улюбленці принесли $380 підтримки!' }
      }),
      c('skip_pets', 'Keep Vanilla Visuals Minimal', 'Залишити класичний мінімалізм', 'Free', 'Безкоштовно', {
        onSuccess: { stability: 2, noteEn: 'Clean Vanilla look preserved.', noteUk: 'Класичний вигляд збережено.' }
      })
    ]),

  ev('req_wiki_guide', 'requests', 4,
    'Newcomers Ask for a Clean Server Wiki', 'Новачки просять зручну вікі сервера',
    'New arrivals love the server but keep asking how custom features and rules work.',
    'Новачкам подобається сервер, але вони часто питають про правила та фішки.',
    [
      c('build_wiki', 'Publish Clean Bilingual Guide ($80)', 'Опублікувати двомовну вікі ($80)', 'Lifts newcomer retention & lowers mod load', 'Піднімає утримання новачків', {
        costCents: 8000,
        onSuccess: { sat: 7, members: 10, pop: 4, noteEn: 'Newcomers onboarded effortlessly and stayed twice as long!', noteUk: 'Новачки легко освоїлись і залишились грати!' }
      }),
      c('faq_signs', 'Add Quick FAQ Signs at Spawn', 'Поставити таблички FAQ на спавні', 'Free, +3 burnout', 'Безкоштовно, +3 вигорання', {
        burnout: 3,
        onSuccess: { sat: 4, noteEn: 'Clear spawn signs answered 80% of questions.', noteUk: 'Зручні таблички відповіли на більшість питань.' }
      })
    ]),

  ev('req_hardcore_season', 'requests', 9,
    'Veterans Pitch a Weekend Hardcore Challenge', 'Ветерани просять вікенд-челендж Hardcore',
    'Thrill-seekers want a temporary 48-hour Hardcore survival race.',
    'Шукачі пригод пропонують 48-годинну гонку в режимі Hardcore.',
    [
      c('run_hardcore', 'Spin Up Weekend Hardcore Race ($140)', 'Запустити вікенд-гонку Hardcore ($140)', 'Thrills veterans & speedrunners', 'Захоплює ветеранів і спідранерів', {
        costCents: 14000,
        onSuccess: { members: 18, pop: 8, sat: 8, noteEn: 'Nail-biting survival drama kept everyone glued to chat!', noteUk: 'Напружена гонка тримала всіх у захваті!' }
      }),
      c('skip_hc', 'Stick to Main Worlds', 'Залишити основні світи', 'Zero extra load', 'Без зайвого навантаження', {
        onSuccess: { stability: 3, noteEn: 'Hardware stayed cool and relaxed.', noteUk: 'Обладнання працювало без перевантажень.' }
      })
    ]),

  // =========================================================================
  // 17. PLAYER-CREATED MEGAPROJECTS (6)
  // =========================================================================
  ev('mega_grand_rail', 'megaprojects', 4,
    'Players Finish a 10,000-Block Railway', 'Гравці добудували 10-кілометрову залізницю',
    'A coalition of builders connected five player cities with a scenic rail network!',
    'Команда будівельників з’єднала п’ять міст мальовничою залізницею!',
    [
      c('ribbon_cut', 'Host Official Ribbon-Cutting Ride ($80)', 'Влаштувати урочисте відкриття ($80)', 'Great showcase clip & morale', 'Яскравий ролик і підйом настрою', {
        costCents: 8000,
        onSuccess: { members: 14, pop: 8, sat: 9, noteEn: '30 players rode the inaugural train cheering all the way!', noteUk: '30 гравців проїхалися першим потягом під оплески!' }
      }),
      c('congratulate', 'Celebrate in Announcements', 'Привітати в оголошеннях', 'Free warmth', 'Безкоштовне привітання', {
        onSuccess: { sat: 5, pop: 3, noteEn: 'Builders beamed with pride.', noteUk: 'Будівельники пишалися своєю працею.' }
      })
    ]),

  ev('mega_museum', 'megaprojects', 7,
    'Community Builds a History Museum', 'Спільнота звела музей історії сервера',
    'Veterans built a gorgeous museum preserving artifacts and books from Week 1 onward.',
    'Ветерани звели музей, де зберігаються артефакти та історія з першого тижня.',
    [
      c('feature_museum', 'Film Museum Tour & Archive ($100)', 'Зняти відеотур музеєм ($100)', 'Deep emotional retention + newcomers', 'Сильна прив’язаність і нові гравці', {
        costCents: 10000,
        onSuccess: { members: 16, sat: 10, pop: 8, noteEn: 'Viewers fell in love with your server’s living history!', noteUk: 'Глядачі закохалися в живу історію вашого сервера!' }
      }),
      c('media_museum_doc', 'Have Media Team Film Mini-Documentary', 'Доручити Медіа-команді зняти документалку', 'Media Team crafts a free lore video with huge reach', 'Медіа-команда знімає безкоштовний ролик із великим охопленням', {
        requiredRole: 'media_team',
        onSuccess: { members: 24, sat: 11, pop: 11, noteEn: 'Your Media Team’s server-history mini-doc drew waves of nostalgic builders!', noteUk: 'Мінідокументалка Медіа-команди про історію сервера зібрала хвилю захоплених будівельників!' }
      }),
      c('visit_in_game', 'Sign the Guestbook Personally', 'Особисто залишити запис у книзі гостей', 'Free, heartwarming', 'Безкоштовно, дуже тепло', {
        onSuccess: { sat: 6, pop: 3, noteEn: 'Players framed your signed book right at the entrance.', noteUk: 'Гравці помістили вашу книгу на почесному місці.' }
      })
    ]),

  ev('mega_map_art', 'megaprojects', 5,
    'Giant Pixel Map-Art Mural Completed', 'Завершено гігантський піксельний мурал',
    'Artists laid 65,000 blocks to render your server’s emblem on an in-game map wall!',
    'Художники виклали 65 000 блоків, щоб створити емблему сервера на мапі!',
    [
      c('hang_spawn', 'Display Copies Across Spawn ($60)', 'Розвісити копії на спавні ($60)', 'Boosts community identity & pride', 'Підсилює дух спільноти', {
        costCents: 6000,
        onSuccess: { sat: 8, pop: 7, members: 9, noteEn: 'Every newcomer asked how they could join the art guild!', noteUk: 'Новачки одразу захотіли приєднатися до гільдії художників!' }
      }),
      c('thank_artists', 'Give Artists Special Titles', 'Видати художникам почесні титули', 'Free appreciation', 'Безкоштовна подяка', {
        onSuccess: { sat: 6, pop: 3, noteEn: 'Artists felt recognized and inspired.', noteUk: 'Художники отримали заслужене визнання.' }
      })
    ]),

  ev('mega_minigame_district', 'megaprojects', 8,
    'Player-Built Mini-Game Arcade Opens', 'Гравці відкрили власний квартал міні-ігор',
    'Redstone fans built Spleef, archery, and maze games completely in survival!',
    'Фанати редстоуну збудували Спліф, тир і лабіринт повністю у виживанні!',
    [
      c('arcade_night', 'Promote Community Arcade Night ($110)', 'Прорекламувати вечір міні-ігор ($110)', 'Big weekend surge & retention', 'Високий вікендний онлайн', {
        costCents: 11000,
        onSuccess: { members: 19, sat: 9, pop: 8, noteEn: 'Players laughed for hours in the player-built arcade!', noteUk: 'Гравці годинами веселилися у новому кварталі!' }
      }),
      c('drop_by', 'Join a Few Rounds Yourself', 'Зіграти кілька раундів із гравцями', 'Free, +3 burnout, high fun', 'Безкоштовно, +3 вигорання, море позитиву', {
        burnout: 3,
        onSuccess: { sat: 8, pop: 5, noteEn: 'Watching the admin lose at Spleef made everyone’s week!', noteUk: 'Усі щиро сміялися, коли адмін програв у Спліф!' }
      })
    ]),

  ev('mega_world_download', 'megaprojects', 13,
    'World Showcase Map Highlighted Online', 'Вашу карту відзначили в добірці найкращих світів',
    'A popular architecture gallery showcased screenshots of your player-built capital city.',
    'Архітектурний портал додав скріншоти столиці вашого сервера у добірку тижня.',
    [
      c('open_tour_mode', 'Run Guided Visitor Tour Mode ($100)', 'Відкрити гостьові екскурсії ($100)', 'Big builder recruitment wave', 'Хвиля нових будівельників', {
        costCents: 10000,
        onSuccess: { members: 22, pop: 10, sat: 6, noteEn: 'Dozens of talented architects applied to build their next city here!', noteUk: 'Десятки талановитих архітекторів долучились до сервера!' }
      }),
      c('share_link', 'Share Gallery Link With Players', 'Поділитися новиною зі спільнотою', 'Free pride boost', 'Безкоштовна радість', {
        onSuccess: { sat: 7, pop: 5, members: 8, noteEn: 'Huge wave of community pride!', noteUk: 'Спільнота святкувала визнання!' }
      })
    ]),

  ev('mega_lag_farm', 'megaprojects', 6,
    'Enormous Gold Farm Tanking Evening TPS', 'Гігантська ферма золота просаджує TPS',
    'An ambitious engineer built a 400-entity gold farm that pulls MSPT up every evening.',
    'Амбітний інженер збудував гігантську ферму на 400 мобів, що навантажує CPU.',
    [
      c('co_optimize', 'Help Redesign It Into a Lag-Free Farm ($80)', 'Допомогти оптимізувати ферму ($80)', 'Fixes TPS AND delights engineers!', 'Повертає 20 TPS і тішить інженерів!', {
        costCents: 8000,
        onSuccess: { stability: 10, sat: 6, noteEn: 'Redesigned farm ran 3x cleaner — zero lag and happy engineers!', noteUk: 'Оновлена ферма працює втричі легше — без лагів!' }
      }),
      c('shut_farm', 'Disable the Farm Immediately', 'Негайно вимкнути ферму', 'Fixes TPS fast, annoys engineers', 'Швидко повертає TPS, але засмучує інженерів', {
        onSuccess: { stability: 9, sat: -5, noteEn: 'TPS snapped back to 20, though the builder grumbled.', noteUk: 'TPS повернувся до 20, хоча автор ферми образився.' }
      })
    ]),

  // =========================================================================
  // 18. UNEXPECTED DONATIONS & COMMUNITY GENEROSITY (4)
  // =========================================================================
  ev('don_whale_gift', 'donations', 2,
    'Grateful Supporter Sends Generous Gift', 'Вдячний гравець надіслав щедрий донат',
    'A longtime player who made close friends on your server sent a $350 voluntary thank-you gift!',
    'Давній гравець, який знайшов друзів на вашому сервері, надіслав $350 добровільної підтримки!',
    [
      c('reinvest_hw', 'Thank Them & Reinvest in Server (+$350)', 'Подякувати й вкласти в сервер (+$350)', 'Straight to treasury for upgrades', 'Поповнює бюджет для апгрейдів', {
        onSuccess: { cashCents: 35000, sat: 4, noteEn: 'The supporter beamed seeing their gift fund better hardware!', noteUk: 'Гравець зрадів, що підтримка пішла на розвиток сервера!' }
      }),
      c('share_party', 'Keep $200 & Throw Community Party', 'Залишити $200 і влаштувати свято', 'Cash + big morale & newcomer wave', 'Гроші + підйом настрою й новачків', {
        onSuccess: { cashCents: 20000, sat: 9, pop: 6, members: 10, noteEn: 'Everyone celebrated together in a joyful evening party!', noteUk: 'Уся спільнота радісно відсвяткувала разом!' }
      })
    ]),

  ev('don_server_fund', 'donations', 6,
    'Community Crowdfunds Next Hardware Upgrade', 'Спільнота запустила збір на новий апгрейд',
    'Regulars organized a voluntary tip jar to help upgrade your next server component.',
    'Постійні гравці самі організували добровільну банку підтримки на апгрейд заліза.',
    [
      c('publish_goal', 'Share Transparent Hardware Roadmap (+$420)', 'Опублікувати прозору ціль збору (+$420)', 'Big cash & trust', 'Гарні кошти й довіра', {
        onSuccess: { cashCents: 42000, sat: 7, pop: 5, noteEn: 'Transparent spending goals inspired generous community backing!', noteUk: 'Прозорий план розвитку надихнув гравців на щедру підтримку!' }
      }),
      c('modest_cap', 'Cap Contributions & Gift Cosmetics (+$250)', 'Обмежити внески й роздати косметику (+$250)', 'Humble & builds deep loyalty', 'Скромно й зміцнює лояльність', {
        onSuccess: { cashCents: 25000, sat: 10, pop: 7, noteEn: 'Players admired your fairness and restraint.', noteUk: 'Гравці високо оцінили вашу чесність і скромність.' }
      })
    ]),

  ev('don_hardware_gift', 'donations', 5,
    'Sysadmin Fan Donates Spare RAM & Cooling', 'Фанат-сисадмін подарував запасні деталі',
    'A community member upgrading their workstation shipped you clean spare fans and thermal pads.',
    'Учасник спільноти оновив свій ПК і подарував вам якісні кулери та комплектуючі.',
    [
      c('install_parts', 'Install Gifted Parts Immediately', 'Встановити подаровані деталі', 'Free +16% host condition & +6 stability!', 'Безкоштовно +16% стану й +6 стабільності!', {
        onSuccess: { condition: 16, stability: 6, sat: 4, noteEn: 'Your server room runs cooler thanks to community generosity!', noteUk: 'Серверна працює прохолодніше завдяки щедрості гравця!' }
      }),
      c('thank_spotlight', 'Feature Donor on Hall of Fame (+$180 saved)', 'Додати на Дошку пошани (+$180 економії)', 'Goodwill + modest savings', 'Подяка + економія', {
        onSuccess: { cashCents: 18000, condition: 8, sat: 6, noteEn: 'Warm community appreciation all around!', noteUk: 'Тепла подяка від усієї спільноти!' }
      })
    ]),

  ev('don_micro_wave', 'donations', 3,
    'Payday Weekend Cosmetic Support Wave', 'Хвиля косметичних покупок на вихідних',
    'Happy players grabbed cosmetic chat colors and capes over a smooth weekend.',
    'Задоволені гравці активно підтримали сервер косметичними плащами й кольорами ніків.',
    [
      c('add_bonus_color', 'Unlock Bonus Pastel Mint & Pink Colors', 'Додати бонусні м’ятний і рожевий кольори', '+$260 + satisfaction boost!', '+$260 і підйом настрою!', {
        onSuccess: { cashCents: 26000, sat: 6, pop: 4, noteEn: 'Mint & pink Hiko colors became instant favorites in chat!', noteUk: 'Фірмові м’ятний і рожевий кольори стали хітом у чаті!' }
      }),
      c('save_proceeds', 'Bank Proceeds Quietly (+$290)', 'Спокійно відкласти кошти (+$290)', 'Straight to savings', 'Одразу в бюджет', {
        onSuccess: { cashCents: 29000, noteEn: 'Steady cosmetic revenue strengthened your runway.', noteUk: 'Стабільна підтримка зміцнила фінансову подушку.' }
      })
    ]),

  // =========================================================================
  // v0.3.1 EXPANSION — 45 NEW MINECRAFT HOSTING & ROLE-GATED EVENTS
  // =========================================================================
  ...EXTRA_RANDOM_EVENTS
];

// Verify distinctness at load time during tests
export const RANDOM_EVENT_THEMES = [...new Set(RANDOM_EVENTS.map((e) => e.theme))];
export const RANDOM_EVENTS_BY_ID = new Map(RANDOM_EVENTS.map((e) => [e.id, e]));
