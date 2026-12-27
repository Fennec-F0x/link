Runeseeker — справочник полей, меток и настроек (Rules v1)


Строка статуса на карте (RuneseekerOverlay)

• Mode — режим планировщика (PlannerMode): 1 (максимум цены рецептов) или 2 (уникальные переносимые руны + волны).
• X/Y — поставлено зарядов (X) из стартового максимума активного детонатора (Y, при недоступности HUD берётся расчётный maxK).
• Path — число шагов в текущем маршруте ActivePath.
• Runes — число уникальных рун (PopCount), собранных по всем шагам ActivePath.
• Score — итоговая оценка маршрута LastNetScore за вычетом штрафа расхождения (ChangePenalty * Div, если выключен Full rebuild (no change penalty)).
• Div — число шагов LastDiverge, где свободный хвост маршрута отклонился от прошлой сохранённой цепи.
• Rebuild / Pause — принудительный пересчёт маршрута и пауза автоматического пересчёта (PauseAutoRebuild).

Окно Runeseeker Summary (Show summary window)

• Readable mode — переключает раскрытые строки между читаемым текстом и техническими полями (CanReroll, hex-маски).
• Active rules — текущие активные флаги: Mode, Strat (0 = Max value, 1 = Max unique runes), Tiers, FullRebuild, IgnoreWaves, Rerolls, Thr, MinFinal.
• Remnants:
	• S — число слотов (Sockets) в рецепте ремнанта.
	• W — число волн монстров (max(1, S - 1)).
	• CarryW — сумма весов рун в золотых (переносимых) слотах выбранного или зафиксированного рецепта.
	• Plan — оценка награды по порогам RewardTiers (при включённом Include reward tiers).
	• raw / locked — нетронутый камень или камень с зафиксированным после реролла рецептом (LockedRuneNames != null).
	• Reroll (в Readable mode) — статус рекомендации реролла по весу камня, порогу Reroll threshold и Min final sockets.
	• Mask (в техническом виде) — 64-битная маска индексов рун в золотых слотах (1UL << runeIndex).
• Chain steps:
	• empty — промежуточный мостовой шаг (не накрывает ремнанты напрямую, нужен для обхода препятствий или дотяжки радиуса).
	• +N new / M dup — сколько уникальных рун добавилось впервые на этом шаге и сколько совпало с уже собранными раньше.
	• NewMask / DupMask — битовые маски новых и повторных рун шага.
	• TotalUnique — накопленное число уникальных рун с шага 1 по текущий.

Метки на карте и панели комбинаций

• [REROLL] — нетронутый камень на цепи (при включённом Consider rerolls): на промежуточном шаге новый вклад ниже Reroll threshold, либо на последнем шаге Sockets < Min final sockets.
• [REROLL?] — нетронутый камень вне текущей цепи, но в пределах досягаемости rangeL от детонатора или любой точки ActivePath, с новым вкладом ниже Reroll threshold.
• [BEST] — рецепт или строка панели Runeshape Combinations / Рунотворческие комбинации с максимальным весом руны среди подходящих для этого камня в режиме Mode 2.

Настройки, профили и раздел Advanced / Technical

• Profiles (Rules v1) — встроенные пресеты (Value (Mode 1), M2: Max value, M2: Max unique) и сохранение/загрузка именованных профилей (SavedProfiles). Хранят только 7 параметров поведения планировщика и не перезаписывают веса рун и тиры наград.
• Planner mode (1=Value, 2=Runes) — выбор базового режима работы.
• Consider rerolls — включает учёт попытки реролла в расчёте и показ меток [REROLL] / [REROLL?].
• Show summary window — открывает отдельное окно Runeseeker Summary.
• Mode 2 strategy — Max value (вес каждой новой уникальной руны из RuneWeights) или Max unique runes (1 за каждую новую руну с весом > 0).
• Include reward tiers — добавляет к шагу бонус Plan из таблицы Reward tiers (Mode 2).
• Full rebuild (no change penalty) — обнуляет штраф ChangePenalty * Div при пересчёте свободного хвоста цепи.
• Ignore waves in unique mode — в стратегии Max unique runes фиксирует множитель волн W = 1 вместо max(1, S - 1).
• Reroll threshold и Use avg (...) — ручной порог ценности попытки реролла и кнопка подстановки среднего положительного веса рун из RuneWeightsByIndex.
• Min final sockets (0=off) — при значении > 0 подсвечивает [REROLL] на последнем нетронутом камне цепи, если Sockets < Min final sockets.
• Display currency / Min reward — валюта отображения цен (Divine, Chaos, Exalt) и минимальный порог цены рецепта.
• Change penalty — штраф за каждый шаг отклонения Div от предыдущей цепи (защита от дёрганья маршрута).
• Snap tolerance — допуск сопоставления координат поставленных зарядов и узлов цепи.
• Radius statId / Placement statId / Charges statId — идентификаторы статов радиуса взрыва, дальности установки и числа зарядов (13234, 13448, 13236).
• Duplicated runic statId — сохранённый идентификатор 21301 (в текущей формуле EvalStep не используется и оставлен для справки).
• Rune weights (Mode 2) — пользовательские веса рун, разделённые на Base runes (0..22) и Rare runes (23+).
• Reward tiers (Mode 2) — таблица порогов минимальной цены награды и соответствующего бонусного веса Plan.
• Max blocked line cells (0=strict) (MaxBlockedLineCells, по умолчанию 3) — сколько подряд идущих непроходимых клеток (0..20) метод CheckLine пропускает на отрезке между двумя шагами цепи. Значение 2–4 не рвёт линию на узких бордюрах; при 0 отрезок отклоняется на первой же непроходимой клетке (полезно на картах с высокими уступами).
• Учёт количества награды (RewardCount из поля rewardCount в expedition2_recipes.json) — цены рецептов в ValueScore (Price в Runeseeker Summary) и в окне Runeseeker Recipes умножаются на количество предметов в награде; при равном весе золотых слотов CarryRunesMask берётся от самого дорогого рецепта камня.