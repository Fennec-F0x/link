Runeseeker — устройство плагина и принятые решения


Задача плагина

Плагин читает живое состояние камней экспедиции и детонаторов на карте, строит оптимальную цепь взрывов в пределах дальности установки и проходимости рельефа и подсказывает, какие нетронутые камни имеет смысл перероллить.

Основные модули

• Runeseeker.cs — сбор сущностей карты, чтение остатка зарядов с HUD, отрисовка маршрута и меток [REROLL] / [REROLL?], оверлей панели Runeshape Combinations, окно Runeseeker Recipes, окно Runeseeker Summary, настройки, профили и кэш сигнатуры пересчёта (ComputeNodesSignature).
• StateMachineRemnantSocketReader.cs — читает структуру RuneStation (sub - 0xA0), число сокетов, якорную руну, битовую маску золотых слотов (CarrySlotsMask) и зафиксированный после реролла рецепт (до 16 слотов). Рефлексия доступа к памяти кэшируется один раз в статических полях.
• RecipeCatalog.cs — загружает локальный expedition2_recipes.json, сопоставляет кандидаты рецептов с параметрами камня, хранит имена рун (RuneNames) и пользовательские веса (RuneWeightsByIndex).
• ChainPlanner.cs — лучевой планировщик (BeamWidth): формирует кандидатов с буфером проходимости ±3 клетки (IsWalkableWithMargin), проверяет линию видимости по сетке проходимости (CheckLine), добавляет веерные мостовые шаги (AddFanSteps) и оценивает переходы в EvalStep и Rank.
• LargeMapProjector.cs — переводит сетку координат карты в экранные координаты большой карты.
• LootValuePriceProvider.cs — читает цены через рефлексию внешнего плагина LootValue (LootValue.PoeNinjaPriceFetcher) с откатом на локальный price_snapshot.json.
• RuneseekerSettings.cs — сериализуемые параметры, пороги наград (RewardTiers), веса рун (RuneWeightsByName) и словарь профилей SavedProfiles.

Ключевые проектные решения

• Уникальность переносимых рун через ulong: каждая руна переносится один раз за цепь; 64-битная маска CollectedRunesMask отбрасывает дубликаты побитовой операцией CarryRunesMask & ~seenRunes.
• Учёт волн max(1, Sockets - 1): на каждом накрытом камне накопленный и вновь собранный уникальный пул работает на всех волнах рецепта ((carryBefore + freshW) * waves), если не включён флаг IgnoreWavesInUniqueMode в стратегии Max unique runes.
• Порог реролла вместо скрытой таблицы шансов: вероятности выпадения рун и сокетов после реролла отсутствуют в данных игры, поэтому используется порог RerollExpectedValue, затухающий по доле оставшихся шагов remSteps / maxSteps (на последнем шаге 0 для переноса, плюс отдельное правило MinFinalSockets).
• Привязка счётчика зарядов по EntityId детонатора: кнопки остатка зарядов в правом нижнем углу сортируются по pos.X и сопоставляются с отсортированными сетевыми EntityId детонаторов.
• Проходимость и линия между шагами: конечная точка (с запасом ±3 клетки) и отрезок между соседними шагами проверяются по GridWalkableData.
• Разделение профилей и весов: SavedProfiles хранит только 7 параметров поведения планировщика (PlannerMode, Mode2Strategy, IncludeRewardTiers, FullRebuildNoPenalty, IgnoreWavesInUniqueMode, ConsiderRerolls, MinFinalSockets), не затирая веса рун и тиры наград.

Что проверять и обновлять после патчей игры (хрупкие места и эвристики)

• Сырые смещения памяти RuneStation (StateMachineRemnantSocketReader.cs): база sub - 0xA0 от nodes[0] в StateMachine.Address + 0x20, флаг фиксации (+0x5C), указатель рецепта (+0x60), вектор переносимых слотов (+0x40, с лимитом 16 элементов) и лимит чтения массива зафиксированных рун (rCnt <= 16). При обновлении структуры RuneStation переснимаются дампом памяти от StateMachine.Address и сверяются с OFFSETS_NOTES.md.
• Имена полей рефлексии GameHelper и внешних плагинов: Handle, ReadMemory, ReadMemoryArray, ReadStdVector, UiElementPositionProperty, UiElementSizeProperty, CreateUiElement, ReadLabelText, а также LootValue.PoeNinjaPriceFetcher / LootValue.PoeNinjaPrice в LootValuePriceProvider.cs.
• Базовые параметры и идентификаторы статов (RuneseekerSettings.cs): BaseBlastRadius = 37f, BasePlacementRange = 108f, BaseCharges = 15, RadiusStatId = 13234, PlacementRangeStatId = 13448, ChargesStatId = 13236, DuplicatedRunicMonstersStatId = 21301 (в текущей формуле EvalStep не используется).
• Проекционные константы большой карты (LargeMapProjector.cs): угол камеры 38.7°, масштаб 0.187812f, делитель высоты 10.86957f и сдвиги центра 0.6f / 0.3f, подобранные эмпирически.
• Данные рецептов и сопоставление имён (RecipeCatalog.cs, Runeseeker.cs): при добавлении новых рун или рецептов обновляется expedition2_recipes.json; имена зафиксированных рун из памяти сопоставляются со справочником по подстроке без учёта регистра.
• Фильтры сущностей и HUD (Runeseeker.cs): ActivatedState (0 — одиночный камень вне экспедиции, >= 5 — завершённый), фильтр локальных объектов id < 0x40000000, зона поиска кнопки остатка зарядов (pos.X >= 0.45 * DisplaySize.X, pos.Y >= 0.78 * DisplaySize.Y, потолок числа Math.Max(fallbackMax, 40)) и лимит обхода дерева UI 8000 узлов (для содержимого окна панели — 2000 узлов).
• Геометрические эвристики (ChainPlanner.cs): буфер проходимости margin = 3 клетки, радиус поиска ближайшей проходимой клетки r <= 4, шаг моста stepLen = placeRange * 0.96f, веер AddFanSteps (8 колец по 0.24f рад, до 4 точек, фильтр дублей 324f), порог сопоставления детонатора 10000f (100 клеток в квадрате).
• Известный краевой случай: перезаход на уже начатую карту с двумя экспедициями и обход детонаторов в обратном порядке может нарушить соответствие порядка кнопок HUD и EntityId.
• Количество предметов в награде (RewardCount): RecipeCatalog.Load читает поле rewardCount из expedition2_recipes.json (минимум 1), а IngestEntity и DrawRecipesWindow умножают цену единицы на r.RewardCount; при равном весе золотых слотов CarryRunesMask выбирается от рецепта с большей итоговой ценой.
• Допуск непроходимых клеток на отрезке (MaxBlockedLineCells): в ChainPlanner.CheckLine параметр maxBlocked (диапазон 0..20 в Advanced / Technical, по умолчанию 0) задаёт число подряд идущих непроходимых клеток, которое может пересечь отрезок между соседними шагами цепи, и входит в ComputeNodesSignature().