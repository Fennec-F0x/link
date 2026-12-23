                fgDraw.AddText(
                    ImGui.GetFont(),
                    ImGui.GetFontSize(),
                    textMin,
                    col,
                    text);
            }

            if (this.isAddNewPOIHeaderOpened)
            {
                var counter = 0;
                foreach (var tgtKV in currentAreaInstance.TgtTilesLocations)
                {
                    if (!(this.Settings.POIFrequencyFilter > 0 &&
                        tgtKV.Value.Count > this.Settings.POIFrequencyFilter))
                    {
                        if (!this.poiIndexHalfSizeCache.TryGetValue(counter, out var tgtKImGuiSize))
                        {
                            tgtKImGuiSize = ImGui.CalcTextSize(counter.ToString()) / 2;
                            this.poiIndexHalfSizeCache[counter] = tgtKImGuiSize;
                        }

                        for (var i = 0; i < tgtKV.Value.Count; i++)
                        {
                            drawString(counter.ToString(), tgtKV.Value[i], tgtKImGuiSize, false);
                        }
                    }

                    counter++;
                }
            }
            else if (this.Settings.ShowImportantPOI)
            {
                if (this.Settings.ImportantTgts.TryGetValue(this.currentAreaName, out var importantTgtsOfCurrentArea))
                {
                    foreach (var tile in importantTgtsOfCurrentArea)
                    {
                        if (currentAreaInstance.TgtTilesLocations.TryGetValue(tile.Key, out var locations) ||
                            this.entityPois.Locations.TryGetValue(tile.Key, out locations))
                        {
                            var strSize = this.GetTextHalfSize(tile.Value);
                            for (var i = 0; i < locations.Count; i++)
                            {
                                drawString(tile.Value, locations[i], strSize, this.Settings.EnablePOIBackground);
                            }
                        }
                    }
                }

                if (this.Settings.ImportantTgts.TryGetValue("common", out var importantTgtsOfAllAreas))
                {
                    foreach (var tile in importantTgtsOfAllAreas)
                    {
                        if (currentAreaInstance.TgtTilesLocations.TryGetValue(tile.Key, out var locations))
                        {
                            var strSize = this.GetTextHalfSize(tile.Value);
                            for (var i = 0; i < locations.Count; i++)
                            {
                                drawString(tile.Value, locations[i], strSize, this.Settings.EnablePOIBackground);
                            }
                        }
                    }
                }
            }
        }

        private void CollectPoiPaths(Dictionary<string, List<Vector2>> tiles, Vector2 playerPos)
        {
            this.pathRows.Clear();
            this.poiSnapshot.Clear();
            if (!this.Settings.ShowImportantPOI || (!this.Settings.ShowStraightLine && !this.Settings.ShowSmoothPath))
            {
                return;
            }

            void CollectFrom(Dictionary<string, string> tileDict, string prefix)
            {
                foreach (var tile in tileDict)
                {
                    var locations = tiles.GetValueOrDefault(tile.Key);
                    var terrain = locations != null;
                    if (locations != null || this.entityPois.Locations.TryGetValue(tile.Key, out locations))
                    {
                        for (var i = 0; i < locations.Count; i++)
                        {
                            var poiKey = $"{prefix}|{tile.Key}|{i}";
                            // Terrain locations are the minimum grid corner of a tile. Entity
                            // markers already have an exact position.
                            var target = locations[i];
                            var nearest = terrain
                                ? Vector2.Clamp(playerPos, target, target + new Vector2(TileStructure.TileToGridConversion))
                                : target;
                            this.MarkReachedIfClose(poiKey, playerPos, nearest);
                            this.poiSnapshot.Add((poiKey, target));
                            this.AddPathRow(poiKey, tile.Value, target, PathKind.Poi);
                        }
                    }
                }
            }

            if (this.Settings.ImportantTgts.TryGetValue(this.currentAreaName, out var importantTgtsOfCurrentArea))
            {
                CollectFrom(importantTgtsOfCurrentArea, "area");
            }

            if (this.Settings.ImportantTgts.TryGetValue("common", out var importantTgtsOfAllAreas))
            {
                CollectFrom(importantTgtsOfAllAreas, "common");
            }
        }

        private void DrawDirectionLines(
            Vector2 mapCenter,
            Vector2 trackingPos,
            float trackingHeight,
            bool forceWindowDrawList = false)
        {
            var showStraight = this.Settings.ShowStraightLine;
            var showSmooth = this.Settings.ShowSmoothPath;
            if ((!showStraight && !showSmooth) || !this.Settings.ShowImportantPOI)
            {
                return;
            }

            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;
            if (!currentAreaInstance.Player.TryGetComponent<Render>(out var playerRender))
            {
                return;
            }

            var walkableData = currentAreaInstance.GridWalkableData;
            var bytesPerRow = currentAreaInstance.TerrainMetadata.BytesPerRow;
            if (walkableData == null || walkableData.Length == 0 || bytesPerRow <= 0)
            {
                return;
            }

            var actualPlayerPos = new Vector2(playerRender.GridPosition.X, playerRender.GridPosition.Y);
            var pPos = actualPlayerPos;
            var gridHeightData = currentAreaInstance.GridHeightData;

            // Build door-override map: open doors force their cells to walkable
            var doorOverrides = LineWalker.BuildDoorOverrideMap(currentAreaInstance);

            ImDrawListPtr fgDraw;
            if (forceWindowDrawList || this.Settings.DrawPOIInCull)
            {
                fgDraw = ImGui.GetWindowDrawList();
            }
            else
            {
                fgDraw = ImGui.GetBackgroundDrawList();
            }

            var clearColor = ImGuiHelper.Color(0, 255, 0, 220);
            var blockedColor = ImGuiHelper.Color(255, 60, 60, 220);
            var thickness = this.Settings.DirectionLineThickness;
            const float ArrowSize = 9f;

            // Predefined palette of distinct colors for POI paths, cycled per POI
            var poiPalette = new[]
            {
                ImGuiHelper.Color(0, 220, 255, 220),   // cyan
                ImGuiHelper.Color(255, 200, 0, 220),    // gold
                ImGuiHelper.Color(255, 105, 180, 220),  // hot pink
                ImGuiHelper.Color(0, 255, 127, 220),    // spring green
                ImGuiHelper.Color(255, 99, 71, 220),    // tomato
                ImGuiHelper.Color(123, 104, 238, 220),  // medium slate blue
                ImGuiHelper.Color(255, 165, 0, 220),    // orange
                ImGuiHelper.Color(50, 205, 50, 220),    // lime green
            };
            var poiColorIndex = 0;

            if (this.poiSnapshot.Count == 0)
            {
                return;
            }

            // --- Throttled background pathfinding ---
            var now = Environment.TickCount64;
            var forceFull = now >= this.nextPoiFullRecomputeTime;
            var shouldRecompute = now >= this.nextPoiRecomputeTime;
            if (forceFull)
            {
                this.nextPoiFullRecomputeTime = now + this.Settings.PathFullRecomputeIntervalMs;
                shouldRecompute = true;
            }
            if (shouldRecompute)
            {
                this.nextPoiRecomputeTime = now + this.Settings.PathRecomputeIntervalMs;

                // Only launch if no previous task is still running
                if (this.pendingPathTask == null || this.pendingPathTask.IsCompleted)
                {
                    // Skip reached POIs â€” see the note in RebuildEntityPaths. Safe because the
                    // previous task has completed and this is a private list for the new task.
                    var snap = this.poiSnapshot.Where(p => !this.IsPathHidden(p.cacheKey)).ToList();
                    var wd = walkableData;
                    var bpr = bytesPerRow;
                    var pp = pPos;
                    var doors = doorOverrides;
                    var segs = forceFull ? 0 : this.Settings.PathRecomputeSegments;
                    var oldCache = this.poiPathCache;
                    this.pendingPathTask = Task.Run(() =>
                    {
                        var newCache = new Dictionary<string, List<Vector2>?>();
                        foreach (var (key, pos) in snap)
                        {
                            oldCache.TryGetValue(key, out var prev);
                            newCache[key] = ComputePath(wd, bpr, pp, pos, doors, prev, segs);
                        }

                        // Discard results if an area change replaced the cache during this task.
                        Interlocked.CompareExchange(ref this.poiPathCache, newCache, oldCache);
                    });
                }
            }

            // --- Draw each POI from cache ---
            foreach (var (cacheKey, gridPos) in this.poiSnapshot)
            {
                var paletteColor = poiPalette[poiColorIndex % poiPalette.Length];
                poiColorIndex++;

                // Reached POIs aren't recomputed (so the smooth path drops out of the cache),
                // but the straight-line arrow below is computed inline and isn't cache-gated,
                // so this explicit skip is still required to hide reached POIs.
                if (this.IsPathHidden(cacheKey))
                {
                    continue;
                }

                // Get terrain height at the POI location
                float poiHeight = 0;
                if (gridPos.X < gridHeightData[0].Length &&
                    gridPos.Y < gridHeightData.Length)
                {
                    poiHeight = gridHeightData[(int)gridPos.Y][(int)gridPos.X];
                }

                var poiFpos = Helper.DeltaInWorldToMapDelta(
                    gridPos - trackingPos, -trackingHeight + poiHeight);
                var poiScreen = mapCenter + poiFpos;
                var playerScreen = mapCenter + Helper.DeltaInWorldToMapDelta(
                    actualPlayerPos - trackingPos, -trackingHeight + playerRender.TerrainHeight);

                // --- Straight-line arrow ---
                if (showStraight)
                {
                    var lineResult = LineWalker.CheckLine(walkableData, bytesPerRow, pPos, gridPos, doorOverrides);
                    var color = lineResult.IsClear ? clearColor : blockedColor;

                    fgDraw.AddLine(playerScreen, poiScreen, color, thickness);

                    var dir = poiScreen - playerScreen;
                    var len = dir.Length();
                    if (len > 0.5f)
                    {
                        dir /= len;
                        var perp = new Vector2(-dir.Y, dir.X);
                        var tip = poiScreen;
                        var baseCenter = tip - (dir * ArrowSize);
                        var leftWing = baseCenter + (perp * (ArrowSize * 0.45f));
                        var rightWing = baseCenter - (perp * (ArrowSize * 0.45f));
                        fgDraw.AddTriangleFilled(leftWing, rightWing, tip, color);
                    }
                }

                // --- A* smooth path from cache ---
                if (showSmooth &&
                    this.poiPathCache.TryGetValue(cacheKey, out var cachedPath) &&
                    cachedPath != null && cachedPath.Count > 1)
                {
                    var prevScreen = playerScreen;
                    for (var pi = 1; pi < cachedPath.Count; pi++)
                    {
                        var pt = cachedPath[pi];
                        float ptHeight = 0;
                        var ix = (int)pt.X;
                        var iy = (int)pt.Y;
                        if (ix >= 0 && ix < gridHeightData[0].Length &&
                            iy >= 0 && iy < gridHeightData.Length)
                        {
                            ptHeight = gridHeightData[iy][ix];
                        }

                        var ptFpos = Helper.DeltaInWorldToMapDelta(pt - trackingPos, -trackingHeight + ptHeight);
                        var ptScreen = mapCenter + ptFpos;
                        fgDraw.AddLine(prevScreen, ptScreen, paletteColor, thickness + 1f);
                        prevScreen = ptScreen;
                    }
                }
            }
        }

        private void DrawTgtIcons(Vector2 mapCenter, Vector2 trackingPos, float trackingHeight, float iconSizeMultiplier)
        {
            var fgDraw = ImGui.GetWindowDrawList();
            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;

            foreach (var tgtKV in currentAreaInstance.TgtTilesLocations)
            {
                if (tgtKV.Key.StartsWith(TempleTgtPrefix) && tgtKV.Key.EndsWith(":1-y:1"))
                {
                    if (!this.Settings.TempleIcons.TryGetValue("Vaal Ruins", out var templeIcon))
                    {
                        continue;
                    }

                    this.DrawIconAtTgtLocations(fgDraw, mapCenter, trackingPos, trackingHeight, tgtKV.Value, templeIcon, iconSizeMultiplier, shiftUp: true);
                }
                else if (tgtKV.Key.StartsWith(RunestoneTgtPrefix) && tgtKV.Key.EndsWith(":1-y:1"))
                {
                    if (!this.Settings.RunestoneIcons.TryGetValue("Runestones", out var runestoneIcon))
                    {
                        continue;
                    }

                    this.DrawIconAtTgtLocations(fgDraw, mapCenter, trackingPos, trackingHeight, tgtKV.Value, runestoneIcon, iconSizeMultiplier, shiftUp: true);
                }
                else if (this.Settings.BossArenaTgts.ContainsKey(tgtKV.Key))
                {
                    if (!this.Settings.BossIcons.TryGetValue("Boss Arena", out var bossIcon))
                    {
                        continue;
                    }

                    this.DrawIconAtTgtLocations(fgDraw, mapCenter, trackingPos, trackingHeight, tgtKV.Value, bossIcon, iconSizeMultiplier);
                }
                else if (this.Settings.StairsTgts.ContainsKey(tgtKV.Key))
                {
                    if (!this.Settings.BaseIcons.TryGetValue("Stairs", out var stairsIcon))
                    {
                        continue;
                    }

                    this.DrawIconAtTgtLocations(fgDraw, mapCenter, trackingPos, trackingHeight, tgtKV.Value, stairsIcon, iconSizeMultiplier);
                }
            }
        }

        private void DrawIconAtTgtLocations(
            ImDrawListPtr fgDraw,
            Vector2 mapCenter,
            Vector2 trackingPos,
            float trackingHeight,
            List<Vector2> locations,
            IconPicker icon,
            float iconSizeMultiplier,
            bool shiftUp = false)
        {
            if (!icon.Draw)
            {
                return;
            }

            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;
            for (var i = 0; i < locations.Count; i++)
            {
                var location = locations[i];
                float height = 0;
                if (location.X < currentAreaInstance.GridHeightData[0].Length &&
                    location.Y < currentAreaInstance.GridHeightData.Length)
                {
                    height = currentAreaInstance.GridHeightData[(int)location.Y][(int)location.X];
                }

                var fpos = Helper.DeltaInWorldToMapDelta(
                    location - trackingPos, -trackingHeight + height);
                var iconSizeMultiplierVector = new Vector2(iconSizeMultiplier);
                iconSizeMultiplierVector *= icon.IconScale;
                var offset = shiftUp ? new Vector2(0, iconSizeMultiplierVector.Y) : Vector2.Zero;
                fgDraw.AddImage(
                    icon.TexturePtr,
                    mapCenter + fpos - iconSizeMultiplierVector - offset,
                    mapCenter + fpos + iconSizeMultiplierVector - offset,
                    icon.UV0,
                    icon.UV1);
            }
        }

        private void DrawMapIcons(Vector2 mapCenter, Vector2 trackingPos, float trackingHeight, float iconSizeMultiplier)
        {
            var fgDraw = ImGui.GetWindowDrawList();
            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;

            var clipMin = ImGui.GetWindowPos();
            var clipMax = clipMin + ImGui.GetWindowSize();
            var clipPadding = iconSizeMultiplier * 4f;
            var pPos = trackingPos;
            var reachedCheckPos = currentAreaInstance.Player.TryGetComponent<Render>(out var localPlayerRender)
                ? new Vector2(localPlayerRender.GridPosition.X, localPlayerRender.GridPosition.Y)
                : pPos;

            var baseIcons = this.Settings.BaseIcons;
            var azmeriSpiritIcons = this.Settings.AzmeriSpiritIcons;
            var expeditionIcons = this.Settings.ExpeditionIcons;
            var breachIcons = this.Settings.BreachIcons;
            var deliriumIcons = this.Settings.DeliriumIcons;
            var poiMonsterIcons = this.Settings.POIMonsters;
            var otherImportantObjects = this.Settings.OtherImportantObjects;

            var npcIcon = baseIcons["NPC"];
            var specialNpcIcon = baseIcons["Special NPC"];
            var leaderIcon = baseIcons["Leader"];
            var playerIcon = baseIcons["Player"];
            var selfIcon = baseIcons["Self"];
            var allOtherChestIcon = baseIcons["All Other Chest"];
            var rareChestIcon = baseIcons["Rare Chests"];
            var magicChestIcon = baseIcons["Magic Chests"];
            var expeditionChestIcon = expeditionIcons["Generic Expedition Chests"];
            var breachChestIcon = breachIcons["Breach Chest"];
            var strongboxIcon = baseIcons["Strongbox"];
            var shrineIcon = baseIcons["Shrine"];
            var pinnacleBossHiddenIcon = baseIcons["Pinnacle Boss Not Attackable"];
            var friendlyIcon = baseIcons["Friendly"];
            var deliriumBombIcon = deliriumIcons["Delirium Bomb"];
            var deliriumSpawnerIcon = deliriumIcons["Delirium Spawner"];
            var hiddenMonsterIcon = baseIcons["Hidden Monster"];
            var normalMonsterIcon = baseIcons["Normal Monster"];
            var magicMonsterIcon = baseIcons["Magic Monster"];
            var rareMonsterIcon = baseIcons["Rare Monster"];
            var uniqueMonsterIcon = baseIcons["Unique Monster"];

            foreach (var entity in currentAreaInstance.AwakeEntities)
            {
                var entityValue = entity.Value;
                if (entityValue.EntitySubtype == EntitySubtypes.SuppliesChest)
                {
                    // Draw once from the same cache as sleeping supplies.
                    continue;
                }

                var isLoathsomeMire = entityValue.Path.StartsWith(LoathsomeMirePath, StringComparison.Ordinal);
                var isDeliriumShardBoss = entityValue.Path.StartsWith(DeliriumShardBossPath, StringComparison.Ordinal);
                var isAzmeriSpiritCandidate = entityValue.Path.StartsWith(
                    RadarSettings.AzmeriSpiritPathPrefix,
                    StringComparison.Ordinal);
                var hasAzmeriMinimapIcon = false;
                if (isAzmeriSpiritCandidate && entityValue.TryGetComponent<MinimapIcon>(out _))
                {
                    hasAzmeriMinimapIcon = true;
                }

                if (!entityValue.IsValid && (this.Settings.HideOutsideNetworkBubble || isAzmeriSpiritCandidate))
                {
                    continue;
                }

                if (entityValue.EntityState == EntityStates.Useless &&
                    !hasAzmeriMinimapIcon &&
                    !isLoathsomeMire &&
                    !isDeliriumShardBoss)
                {
                    continue;
                }

                if (!entityValue.TryGetComponent<Render>(out var entityRender))
                {
                    continue;
                }

                var ePos = new Vector2(entityRender.GridPosition.X, entityRender.GridPosition.Y);
                var fpos = Helper.DeltaInWorldToMapDelta(ePos - pPos, entityRender.TerrainHeight - trackingHeight);
                var screenPos = mapCenter + fpos;
                if (screenPos.X < clipMin.X - clipPadding || screenPos.X > clipMax.X + clipPadding ||
                    screenPos.Y < clipMin.Y - clipPadding || screenPos.Y > clipMax.Y + clipPadding)
                {
                    continue;
                }

                var iconSizeMultiplierVector = Vector2.One * iconSizeMultiplier;

                void DrawIcon(IconPicker icon)
                {
                    if (!icon.Draw)
                    {
                        return;
                    }

                    var scaled = iconSizeMultiplierVector * icon.IconScale;
                    fgDraw.AddImage(
                        icon.TexturePtr,
                        screenPos - scaled,
                        screenPos + scaled,
                        icon.UV0,
                        icon.UV1);
                }

                if (hasAzmeriMinimapIcon && SpiritIconKey(entityValue.Path) is { } spiritKey &&
                    azmeriSpiritIcons.TryGetValue(spiritKey, out var azmeriSpiritIcon))
                {
                    DrawIcon(azmeriSpiritIcon);
                    continue;
                }

                if (isLoathsomeMire)
                {
                    DrawIcon(deliriumIcons["Loathsome Mire"]);
                    continue;
                }

                if (isDeliriumShardBoss)
                {
                    DrawIcon(deliriumIcons["Delirium Shard Boss"]);
                    continue;
                }

                switch (entityValue.EntityType)
                {
                    case EntityTypes.NPC:
                        DrawIcon(entityValue.EntitySubtype == EntitySubtypes.SpecialNPC ? specialNpcIcon : npcIcon);
                        break;
                    case EntityTypes.Player:
                        if (entityValue.EntitySubtype == EntitySubtypes.PlayerOther)
                        {
                            if (this.Settings.ShowPlayersNames && entityValue.TryGetComponent<Player>(out var playerComp))
                            {
                                var pNameSizeH = this.GetTextHalfSize(playerComp.Name);
                                fgDraw.AddRectFilled(screenPos - pNameSizeH, screenPos + pNameSizeH,
                                    ImGuiHelper.Color(0, 0, 0, 200));
                                fgDraw.AddText(ImGui.GetFont(), ImGui.GetFontSize(), screenPos - pNameSizeH,
                                    ImGuiHelper.Color(255, 128, 128, 255), playerComp.Name);
                            }
                            else
                            {
                                DrawIcon(entityValue.EntityState == EntityStates.PlayerLeader ? leaderIcon : playerIcon);
                            }
                        }
                        else
                        {
                            DrawIcon(selfIcon);
                        }

                        break;
                    case EntityTypes.Chest:
                        var strongboxKey = RadarSettings.StrongboxKeyForPath(entityValue.Path);
                        if (strongboxKey != null)
                        {
                            // Record into the tracked cache (drawn from there so it persists and
                            // merges with the sleeping scan â€” strongboxes are static).
                            this.RecordTrackedNode("strongbox", strongboxKey, ePos, entityRender.TerrainHeight);
                            break;
                        }

                        switch (entityValue.EntitySubtype)
                        {
                            case EntitySubtypes.None:
                                DrawIcon(allOtherChestIcon);
                                break;
                            case EntitySubtypes.ChestWithRareRarity:
                                DrawIcon(rareChestIcon);
                                break;
                            case EntitySubtypes.ChestWithMagicRarity:
                                DrawIcon(magicChestIcon);
                                break;
                            case EntitySubtypes.ExpeditionChest:
                                if (entityValue.Path.Contains("LeagueFaction") &&
                                    this.Settings.ExpeditionMarkerIcons.TryGetValue("Logbook", out var logbookIcon) &&
                                    logbookIcon.Draw)
                                {
                                    DrawIcon(logbookIcon);
                                }
                                else
                                {
                                    DrawIcon(expeditionChestIcon);
                                }

                                break;
                            case EntitySubtypes.BreachChest:
                                DrawIcon(breachChestIcon);
                                break;
                            case EntitySubtypes.Strongbox:
                                DrawIcon(strongboxIcon);
                                break;
                        }

                        break;
                    case EntityTypes.Shrine:
                        if ((entityValue.TryGetComponent<Shrine>(out var shrineComp) && shrineComp.IsUsed) ||
                            (entityValue.TryGetComponent<Targetable>(out var targ) && !targ.IsTargetable))
                        {
                            break;
                        }

                        DrawIcon(shrineIcon);
                        break;
                    case EntityTypes.Monster:
                        if (entityValue.TryGetComponent<Stats>(out var monsterStats) &&
                            monsterStats.StatsChangedByBuffAndActions.TryGetValue(
                                GameStats.is_hidden_monster, out var isHiddenMonster) &&
                            isHiddenMonster == 1)
                        {
                            DrawIcon(hiddenMonsterIcon);
                            break;
                        }

                        switch (entityValue.EntityState)
                        {
                            case EntityStates.None:
                                if (entityValue.EntitySubtype == EntitySubtypes.POIMonster)
                                {
                                    if (!poiMonsterIcons.TryGetValue(entityValue.EntityCustomGroup, out var poiIcon))
                                    {
                                        poiIcon = poiMonsterIcons[-1];
                                    }

                                    DrawIcon(poiIcon);
                                }
                                else if (entityValue.TryGetComponent<ObjectMagicProperties>(out var omp))
                                {
                                    DrawIcon(this.RarityToIconMapping(omp.Rarity, normalMonsterIcon, magicMonsterIcon, rareMonsterIcon, uniqueMonsterIcon));
                                }

                                break;
                            case EntityStates.PinnacleBossHidden:
                                DrawIcon(pinnacleBossHiddenIcon);
                                break;
                            case EntityStates.MonsterFriendly:
                                DrawIcon(friendlyIcon);
                                break;
                            default:
                                break;
                        }

                        break;
                    case EntityTypes.DeliriumBomb:
                        DrawIcon(deliriumBombIcon);
                        break;
                    case EntityTypes.DeliriumSpawner:
                        DrawIcon(deliriumSpawnerIcon);
                        break;
                    case EntityTypes.OtherImportantObjects:
                        if (entityValue.EntityCustomGroup == RadarSettings.ExpeditionMarkerGroup)
                        {
                            // Known reward chest (post-detonation, via MinimapIcon).
                            if (entityValue.TryGetComponent<MinimapIcon>(out var minimapIcon) &&
                                !string.IsNullOrEmpty(minimapIcon.IconName) &&
                                RadarSettings.ExpeditionMarkerIconNameMap.TryGetValue(minimapIcon.IconName, out var displayName))
                            {
                                if (this.Settings.ExpeditionMarkerIcons.TryGetValue(displayName, out var expMarkerIcon) &&
                                    expMarkerIcon.Draw)
                                {
                                    DrawIcon(expMarkerIcon);
                                }
                            }
                            // Known model variant (works pre-detonation, via the .ao model).
                            else if (entityValue.TryGetComponent<Animated>(out var markerModel) &&
                                RadarSettings.ExpeditionModelKeyForPath(markerModel.ModelPath) is { } modelKey)
                            {
                                if (this.Settings.ExpeditionModelIcons.TryGetValue(modelKey, out var modelIcon) &&
                                    modelIcon.Draw)
                                {
                                    DrawIcon(modelIcon);
                                }
                            }
                            // Catch-all: an ExpeditionMarker we haven't mapped yet.
                            else if (this.Settings.ExpeditionModelIcons.TryGetValue(
                                         RadarSettings.UnknownExpeditionMarkerKey, out var unknownIcon) &&
                                     unknownIcon.Draw)
                            {
                                DrawIcon(unknownIcon);
                            }
                        }
                        else if (entityValue.EntityCustomGroup == RadarSettings.ExpeditionRemnantGroup)
                        {
                            if (entityValue.TryGetComponent<ObjectMagicProperties>(out var remnantOmp))
                            {
                                foreach (var modName in remnantOmp.ModNames)
                                {
                                    foreach (var (modSubstring, remnantDisplayName) in RadarSettings.ExpeditionRemnantModMap)
                                    {
                                        if (modName.Contains(modSubstring) &&
                                            this.Settings.ExpeditionRemnantIcons.TryGetValue(remnantDisplayName, out var remnantIcon) &&
                                            remnantIcon.Draw)
                                        {
                                            DrawIcon(remnantIcon);
                                            goto doneRemnant;
                                        }
                                    }
                                }
                                doneRemnant:;
                            }
                        }
                        else if (entityValue.EntityCustomGroup == RadarSettings.RuneEncounterGroup)
                        {
                            var hasMinimapIcon = entityValue.TryGetComponent<MinimapIcon>(out var runeMmIcon);

                            IconPicker? drawnRuneIcon = null;
                            if (hasMinimapIcon &&
                                !string.IsNullOrEmpty(runeMmIcon!.IconName) &&
                                RadarSettings.RunestoneIconNameMap.TryGetValue(runeMmIcon.IconName, out var runeDisplayName) &&
                                this.Settings.RunestoneIcons.TryGetValue(runeDisplayName, out var runeIcon) &&
                                runeIcon.Draw)
                            {
                                DrawIcon(runeIcon);
                                drawnRuneIcon = runeIcon;
                            }
                            else if (this.Settings.RunestoneIcons.TryGetValue("Runestone Encounter", out runeIcon) &&
                                     runeIcon.Draw)
                            {
                                DrawIcon(runeIcon);
                                drawnRuneIcon = runeIcon;
                            }

                            // Show the runestone's socket count (StateMachine state "sockets")
                            // just to the right of the icon.
                            if (drawnRuneIcon != null &&
                                entityValue.TryGetComponent<StateMachine>(out var runeSm))
                            {
                                // Mark the runestone reached so its path hides like other paths.
                                this.MarkReachedIfClose($"entity|{entity.Key.id}", pPos, ePos);

                                // Prefer the authoritative RuneStation count; the "sockets"
                                // state caps at 6 and under-reports higher-hole recipes.
                                long sockets;
                                if (runeSm.TryGetRuneStationSocketCount(out var stationSockets))
                                {
                                    sockets = stationSockets;
                                }
                                else
                                {
                                    sockets = 0;
                                    foreach (var state in runeSm.States)
                                    {
                                        if (state.Name == "sockets")
                                        {
                                            sockets = state.Value;
                                            break;
                                        }
                                    }
                                }

                                if (sockets > 0 && !this.IsRunestoneSocketHidden(entity.Key.id, pPos, ePos))
                                {
                                    var socketText = sockets.ToString();

                                    // Bigger text overall; 5+ sockets get an even larger, red label.
                                    var highSockets = sockets >= 5;
                                    var fontScale = highSockets ? 3f : 1.8f;
                                    var fontSize = ImGui.GetFontSize() * fontScale;
                                    var textColor = highSockets
                                        ? ImGuiHelper.Color(255, 40, 40, 255)
                                        : ImGuiHelper.Color(255, 255, 255, 255);

                                    var textSize = ImGui.CalcTextSize(socketText) * fontScale;
                                    var textHalf = textSize / 2f;
                                    var iconHalfWidth = iconSizeMultiplier * drawnRuneIcon.IconScale;
                                    var textPos = new Vector2(
                                        screenPos.X + iconHalfWidth + 2f + this.Settings.RunestoneSocketOffsetX,
                                        screenPos.Y - textHalf.Y + this.Settings.RunestoneSocketOffsetY);
                                    fgDraw.AddText(ImGui.GetFont(), fontSize, textPos,
                                        textColor, socketText);
                                }
                            }
                        }
                        else if (entityValue.EntityCustomGroup == RadarSettings.RitualGroup)
                        {
                            if (this.Settings.RitualIcons.TryGetValue("Ritual", out var ritualIcon) &&
                                ritualIcon.Draw)
                            {
                                DrawIcon(ritualIcon);
                            }
                        }
                        else if (entityValue.EntityCustomGroup == RadarSettings.AbyssGroup)
                        {
                            // Pits are observed before path selection even while the map is hidden.
                            if (entityValue.Path.Contains("AbyssCrack"))
                            {
                                this.RecordTrackedNode("abyss", "Abyss Crack", ePos, entityRender.TerrainHeight);
                            }
                        }
                        else if (entityValue.EntityCustomGroup == RadarSettings.SekhemasGroup)
                        {
                            if (this.Settings.SekhemasIcons.TryGetValue("Sacred Water", out var sacredWaterIcon) &&
                                sacredWaterIcon.Draw)
                            {
                                DrawIcon(sacredWaterIcon);
                            }
                        }
                        else
                        {
                            if (!otherImportantObjects.TryGetValue(entityValue.EntityCustomGroup, out var mopoiIcon))
                            {
                                mopoiIcon = otherImportantObjects[-1];
                            }

                            DrawIcon(mopoiIcon);
                        }

                        break;
                    case EntityTypes.Renderable:
                        fgDraw.AddCircleFilled(screenPos, 3f, 0xFFFFFFFF);
                        break;
                    default:
                        break;
                }
            }

