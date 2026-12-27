Runeseeker — смещения и заметки


RuneStation (StateMachineRemnantSocketReader.cs)

База: station = sub - 0xA0, где sub = *(IntPtr*)(nodes[0]), nodes = *(StdVector*)(StateMachine.Address + 0x20).
• +0x28: rowPtr строки Dat якорной руны (+0x00 указывает на UTF-16 имя)
• +0x38: int количество сокетов (Sockets)
• +0x3C: int индекс якорного слота (AnchorSlot)
• +0x40: StdVector<int> индексы переносящих (золотых) слотов (CarrySlotsMask, фильтруется (uint)slot < (uint)sockets && slot != anchorSlot, верхний предел 16 элементов)
• +0x5C: int флаг зафиксированного рецепта после реролла (!= 0, если зафиксирован)
• +0x60: IntPtr запись зафиксированного рецепта Dat:
	• +0x00: указатель на UTF-16 идентификатор рецепта (например, 3SlotChaosOrb1)
	• +0x08: int количество рун rCnt (проверяется 1..16)
	• +0x10: указатель на массив пар (rowPtr, tablePtr) по 16 байт на руну; по rowPtr лежит указатель на UTF-16 строку (читается до 96 байт)

Идентификаторы статов (RuneseekerSettings.cs)

• RadiusStatId = 13234
• PlacementRangeStatId = 13448
• ChargesStatId = 13236
• DuplicatedRunicMonstersStatId = 21301 (сохранён для справки, в EvalStep не участвует)

Фильтрация сущностей и HUD (Runeseeker.cs)

• StateMachine ремнанта: ActivatedState == 0 — одиночный ремнант вне экспедиции (отсекается); ActivatedState >= 5 — завершённый.
• AwakeEntities и SleepingEntities: фильтр id < 0x40000000 отсекает локальные клиентские объекты.
• Кнопки остатка зарядов: нижняя правая область pos.X >= DisplaySize.X * 0.45f, pos.Y >= DisplaySize.Y * 0.78f, сортировка по pos.X, привязка к отсортированным сетевым EntityId детонаторов (допуск квадрата расстояния 10000f).
• Заголовки панели комбинаций: Runeshape Combinations / Рунотворческие комбинации.