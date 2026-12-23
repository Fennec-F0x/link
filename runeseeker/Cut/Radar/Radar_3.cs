            if (!this.Settings.HideOutsideNetworkBubble)
            {
                foreach (var marker in this.sleepingMarkers)
                {
                    if (currentAreaInstance.AwakeEntities.TryGetValue(marker.Key, out var awake) && awake.IsValid)
                    {
                        continue;
                    }

                    if (azmeriSpiritIcons.TryGetValue(marker.IconKey, out var icon) && icon.Draw)
                    {
                        DrawMarker(marker.GridPos, marker.Height, icon, 0xFFFFFFFFu);
                    }
                }
            }

            if (this.Settings.EssenceIcons.TryGetValue("Essence", out var essenceIcon) && essenceIcon.Draw)
            {
                foreach (var (id, crystal) in this.mapContent.Essences)
                {
                    DrawMarker(crystal.Position, crystal.Height, essenceIcon, 0xFFFFFFFFu, this.mapContent.RewardsFor(id));
                }
            }

            if (breachIcons.TryGetValue("Breach", out var breachIcon) && breachIcon.Draw)
            {
                foreach (var (position, height) in this.mapContent.Breaches)
                {
                    DrawMarker(position, height, breachIcon, this.mapContent.BreachPreview == position ? 0x99FFFFFFu : 0xFFFFFFFFu);
                }
            }

            // Draw cached tracked nodes persisted per map,
            // fed by the awake pass above and the throttled sleeping-entity scan. Static objects, so
            // cached positions stay valid.
            foreach (var node in this.trackedNodes)
            {
                var (gridPos, height, category, _) = node.Value;
                var icon = this.ResolveTrackedIcon(node.Value);
                if (icon == null || !icon.Draw)
                {
                    continue;
                }

                if (node.Value.IconKey == "Abyss Crack" && this.IsAbyssNodeReached(node.Key, reachedCheckPos, gridPos))
                {
                    continue;
                }

                DrawMarker(gridPos, height, icon, node.Value.IsEstimate ? 0x99FFFFFFu : 0xFFFFFFFFu);
            }

            void DrawMarker(Vector2 gridPos, float height, IconPicker icon, uint tint, string? rewards = null)
            {
                var fpos = Helper.DeltaInWorldToMapDelta(gridPos - pPos, height - trackingHeight);
                var sp = mapCenter + fpos;
                if (sp.X < clipMin.X - clipPadding || sp.X > clipMax.X + clipPadding ||
                    sp.Y < clipMin.Y - clipPadding || sp.Y > clipMax.Y + clipPadding)
                {
                    return;
                }

                var scaled = Vector2.One * iconSizeMultiplier * icon.IconScale;
                fgDraw.AddImage(icon.TexturePtr, sp - scaled, sp + scaled, icon.UV0, icon.UV1, tint);
                if (rewards != null && ImGui.IsMouseHoveringRect(sp - scaled, sp + scaled, false))
                {
                    MapContent.ShowTooltip(rewards);
                }
            }
        }

        /// <summary>
        /// Collects entities whose icon has ShowPath enabled.
        /// Mirrors the icon-selection logic from DrawMapIcons but only gathers
        /// entities that need paths, without drawing anything.
        /// </summary>
        private void CollectEntityPaths()
        {
            this.entityPathSnapshot.Clear();
            this.tileIconPathSnapshot.Clear();

            if (!this.Settings.ShowEntityPaths)
            {
                return;
            }

            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;
            if (!currentAreaInstance.Player.TryGetComponent<Render>(out var playerRender))
            {
                return;
            }

            var pPos = new Vector2(playerRender.GridPosition.X, playerRender.GridPosition.Y);
            var baseIcons = this.Settings.BaseIcons;

            // Helper: if icon exists and has ShowPath, add to snapshot
            void TryAdd(uint entityId, Vector2 ePos, IconPicker icon, string? name = null)
            {
                if (icon != null && icon.ShowPath && icon.Draw)
                {
                    // Record "reached" here (player position is available), but keep the
                    // target in the snapshot so the background recompute pipeline stays
                    // stable. Reached paths are skipped at draw time instead.
                    var key = $"entity|{entityId}";
                    this.MarkReachedIfClose(key, pPos, ePos);
                    this.entityPathSnapshot.Add((entityId, key, ePos, icon.PathColor));
                    this.AddPathRow(key, name ?? this.pathIconNames[icon], ePos, PathKind.Entity, entityId);
                }
            }

            foreach (var entity in currentAreaInstance.AwakeEntities)
            {
                var ev = entity.Value;
                var isLoathsomeMire = ev.Path.StartsWith(LoathsomeMirePath, StringComparison.Ordinal);
                var isDeliriumShardBoss = ev.Path.StartsWith(DeliriumShardBossPath, StringComparison.Ordinal);
                if (!ev.IsValid && this.Settings.HideOutsideNetworkBubble)
                {
                    continue;
                }

                if (ev.EntityState == EntityStates.Useless && !isLoathsomeMire && !isDeliriumShardBoss)
                {
                    continue;
                }

                if (!ev.TryGetComponent<Render>(out var er))
                {
                    continue;
                }

                var ePos = new Vector2(er.GridPosition.X, er.GridPosition.Y);
                var eId = entity.Key.id;

                if (isLoathsomeMire)
                {
                    TryAdd(eId, ePos, this.Settings.DeliriumIcons["Loathsome Mire"]);
                    continue;
                }

                if (isDeliriumShardBoss)
                {
                    TryAdd(eId, ePos, this.Settings.DeliriumIcons["Delirium Shard Boss"]);
                    continue;
                }

                switch (ev.EntityType)
                {
                    case EntityTypes.NPC:
                        TryAdd(eId, ePos,
                            ev.EntitySubtype == EntitySubtypes.SpecialNPC
                                ? baseIcons["Special NPC"]
                                : baseIcons["NPC"]);
                        break;

                    case EntityTypes.Player:
                        if (ev.EntitySubtype == EntitySubtypes.PlayerOther)
                        {
                            TryAdd(eId, ePos,
                                ev.EntityState == EntityStates.PlayerLeader
                                    ? baseIcons["Leader"]
                                    : baseIcons["Player"]);
                        }

                        break;

                    case EntityTypes.Chest:
                        // Static chests get a single path from the cache, even when asleep.
                        if (ev.EntitySubtype == EntitySubtypes.SuppliesChest || RadarSettings.StrongboxKeyForPath(ev.Path) != null)
                        {
                            break;
                        }

                        IconPicker? chestIcon = ev.EntitySubtype switch
                        {
                            EntitySubtypes.ChestWithRareRarity => baseIcons["Rare Chests"],
                            EntitySubtypes.ChestWithMagicRarity => baseIcons["Magic Chests"],
                            EntitySubtypes.BreachChest => this.Settings.BreachIcons["Breach Chest"],
                            EntitySubtypes.Strongbox => baseIcons["Strongbox"],
                            EntitySubtypes.ExpeditionChest => ev.Path.Contains("LeagueFaction") &&
                                this.Settings.ExpeditionMarkerIcons.TryGetValue("Logbook", out var lb) && lb.Draw
                                    ? lb
                                    : this.Settings.ExpeditionIcons["Generic Expedition Chests"],
                            _ => baseIcons["All Other Chest"],
                        };
                        TryAdd(eId, ePos, chestIcon);
                        break;

                    case EntityTypes.Shrine:
                        if ((ev.TryGetComponent<Shrine>(out var sc) && sc.IsUsed) ||
                            (ev.TryGetComponent<Targetable>(out var t) && !t.IsTargetable))
                        {
                            break;
                        }

                        TryAdd(eId, ePos, baseIcons["Shrine"]);
                        break;

                    case EntityTypes.Monster:
                        if (ev.TryGetComponent<Stats>(out var monsterStats) &&
                            monsterStats.StatsChangedByBuffAndActions.TryGetValue(
                                GameStats.is_hidden_monster, out var isHiddenMonster) &&
                            isHiddenMonster == 1)
                        {
                            TryAdd(eId, ePos, baseIcons["Hidden Monster"]);
                            break;
                        }

                        switch (ev.EntityState)
                        {
                            case EntityStates.None:
                                if (ev.EntitySubtype == EntitySubtypes.POIMonster)
                                {
                                    if (!this.Settings.POIMonsters.TryGetValue(ev.EntityCustomGroup, out var poiIcon))
                                    {
                                        poiIcon = this.Settings.POIMonsters[-1];
                                    }

                                    TryAdd(eId, ePos, poiIcon, Path.GetFileName(ev.Path));
                                }
                                else if (ev.TryGetComponent<ObjectMagicProperties>(out var omp))
                                {
                                    TryAdd(eId, ePos, this.RarityToIconMapping(
                                        omp.Rarity,
                                        baseIcons["Normal Monster"],
                                        baseIcons["Magic Monster"],
                                        baseIcons["Rare Monster"],
                                        baseIcons["Unique Monster"]));
                                }

                                break;

                            case EntityStates.PinnacleBossHidden:
                                TryAdd(eId, ePos, baseIcons["Pinnacle Boss Not Attackable"]);
                                break;

                            case EntityStates.MonsterFriendly:
                                TryAdd(eId, ePos, baseIcons["Friendly"]);
                                break;
                        }

                        break;

                    case EntityTypes.DeliriumBomb:
                        TryAdd(eId, ePos, this.Settings.DeliriumIcons["Delirium Bomb"]);
                        break;

                    case EntityTypes.DeliriumSpawner:
                        TryAdd(eId, ePos, this.Settings.DeliriumIcons["Delirium Spawner"]);
                        break;

                    case EntityTypes.OtherImportantObjects:
                        if (ev.EntityCustomGroup == RadarSettings.AbyssGroup)
                        {
                            break; // Tracked separately below, never add a second generic object path.
                        }
                        if (ev.EntityCustomGroup == RadarSettings.ExpeditionMarkerGroup)
                        {
                            // Known reward chest (post-detonation, via MinimapIcon).
                            if (ev.TryGetComponent<MinimapIcon>(out var mmIcon) &&
                                !string.IsNullOrEmpty(mmIcon.IconName) &&
                                RadarSettings.ExpeditionMarkerIconNameMap.TryGetValue(
                                    mmIcon.IconName, out var displayName))
                            {
                                if (this.Settings.ExpeditionMarkerIcons.TryGetValue(
                                        displayName, out var expIcon) &&
                                    expIcon.Draw)
                                {
                                    TryAdd(eId, ePos, expIcon);
                                }
                            }
                            // Known model variant (works pre-detonation, via the .ao model).
                            else if (ev.TryGetComponent<Animated>(out var markerModel) &&
                                RadarSettings.ExpeditionModelKeyForPath(markerModel.ModelPath) is { } modelKey)
                            {
                                if (this.Settings.ExpeditionModelIcons.TryGetValue(modelKey, out var modelIcon) &&
                                    modelIcon.Draw)
                                {
                                    TryAdd(eId, ePos, modelIcon);
                                }
                            }
                            // Catch-all: an ExpeditionMarker we haven't mapped yet.
                            else if (this.Settings.ExpeditionModelIcons.TryGetValue(
                                         RadarSettings.UnknownExpeditionMarkerKey, out var unknownIcon) &&
                                     unknownIcon.Draw)
                            {
                                TryAdd(eId, ePos, unknownIcon);
                            }
                        }
                        else if (ev.EntityCustomGroup == RadarSettings.ExpeditionRemnantGroup)
                        {
                            if (ev.TryGetComponent<ObjectMagicProperties>(out var remnantOmp))
                            {
                                foreach (var modName in remnantOmp.ModNames)
                                {
                                    foreach (var (modSubstring, remnantDisplayName) in
                                        RadarSettings.ExpeditionRemnantModMap)
                                    {
                                        if (modName.Contains(modSubstring) &&
                                            this.Settings.ExpeditionRemnantIcons.TryGetValue(
                                                remnantDisplayName, out var remnantIcon) &&
                                            remnantIcon.Draw)
                                        {
                                            TryAdd(eId, ePos, remnantIcon);
                                            goto doneRemnantCollect;
                                        }
                                    }
                                }

                                doneRemnantCollect:;
                            }
                        }
                        else if (ev.EntityCustomGroup == RadarSettings.RuneEncounterGroup)
                        {
                            if (ev.TryGetComponent<MinimapIcon>(out var runeMmIcon) &&
                                !string.IsNullOrEmpty(runeMmIcon.IconName) &&
                                RadarSettings.RunestoneIconNameMap.TryGetValue(
                                    runeMmIcon.IconName, out var runeDisplayName) &&
                                this.Settings.RunestoneIcons.TryGetValue(
                                    runeDisplayName, out var runeIcon) &&
                                runeIcon.Draw)
                            {
                                TryAdd(eId, ePos, runeIcon);
                            }
                            else if (this.Settings.RunestoneIcons.TryGetValue(
                                         "Runestone Encounter", out runeIcon) &&
                                     runeIcon.Draw)
                            {
                                TryAdd(eId, ePos, runeIcon);
                            }
                        }
                        else if (ev.EntityCustomGroup == RadarSettings.RitualGroup)
                        {
                            if (this.Settings.RitualIcons.TryGetValue("Ritual", out var ritualIcon) &&
                                ritualIcon.Draw)
                            {
                                TryAdd(eId, ePos, ritualIcon);
                            }
                        }
                        else if (ev.EntityCustomGroup == RadarSettings.SekhemasGroup)
                        {
                            if (this.Settings.SekhemasIcons.TryGetValue("Sacred Water", out var sacredWaterIcon) &&
                                sacredWaterIcon.Draw)
                            {
                                TryAdd(eId, ePos, sacredWaterIcon);
                            }
                        }
                        else
                        {
                            if (!this.Settings.OtherImportantObjects.TryGetValue(
                                    ev.EntityCustomGroup, out var mopoiIcon))
                            {
                                mopoiIcon = this.Settings.OtherImportantObjects[-1];
                            }

                            TryAdd(eId, ePos, mopoiIcon, Path.GetFileName(ev.Path));
                        }

                        break;

                    // Renderable entities have no icon â€” skip
                }
            }

            // --- Terrain-tile icon paths (Temple, Runestone, Boss Arena, Stairs) ---
            var tgtLocations = currentAreaInstance.TgtTilesLocations;
            foreach (var tgtKV in tgtLocations)
            {
                IconPicker? tileIcon = null;

                if (tgtKV.Key.StartsWith(TempleTgtPrefix) && tgtKV.Key.EndsWith(":1-y:1"))
                {
                    this.Settings.TempleIcons.TryGetValue("Vaal Ruins", out tileIcon);
                }
                else if (tgtKV.Key.StartsWith(RunestoneTgtPrefix) && tgtKV.Key.EndsWith(":1-y:1"))
                {
                    this.Settings.RunestoneIcons.TryGetValue("Runestones", out tileIcon);
                }
                else if (this.Settings.BossArenaTgts.ContainsKey(tgtKV.Key))
                {
                    this.Settings.BossIcons.TryGetValue("Boss Arena", out tileIcon);
                }
                else if (this.Settings.StairsTgts.ContainsKey(tgtKV.Key))
                {
                    this.Settings.BaseIcons.TryGetValue("Stairs", out tileIcon);
                }

                if (tileIcon != null && tileIcon.ShowPath && tileIcon.Draw)
                {
                    for (var i = 0; i < tgtKV.Value.Count; i++)
                    {
                        var tileKey = $"tile|{tgtKV.Key}|{i}";
                        this.MarkReachedIfClose(tileKey, pPos, tgtKV.Value[i]);
                        this.AddPathRow(tileKey, this.pathIconNames[tileIcon], tgtKV.Value[i], PathKind.Tile);
                        this.tileIconPathSnapshot.Add((
                            tileKey,
                            tgtKV.Value[i],
                            tileIcon.PathColor));
                    }
                }
            }

            if (this.Settings.EssenceIcons.TryGetValue("Essence", out var essenceIcon))
            {
                foreach (var (id, crystal) in this.mapContent.Essences)
                {
                    TryAdd(id, crystal.Position, essenceIcon);
                }
            }

            if (this.Settings.BreachIcons.TryGetValue("Breach", out var breachIcon) && breachIcon.Draw && breachIcon.ShowPath)
            {
                foreach (var position in this.mapContent.Breaches.Keys)
                {
                    var ring = this.mapContent.StrongholdApproaches != null && this.mapContent.IsStronghold(position);
                    var prefix = ring ? "stronghold" : "breach";
                    var key = $"{prefix}|{(int)position.X}|{(int)position.Y}";
                    var destination = ring && this.tileIconPathCache.TryGetValue(key, out var route) && route is { Count: > 0 }
                        ? route[^1] : position;
                    this.MarkReachedIfClose(key, pPos, destination);
                    this.tileIconPathSnapshot.Add((key, position, breachIcon.PathColor));
                    this.AddPathRow(key, ring ? this.PluginText.T("content.breach_stronghold", "Breach Stronghold") :
                        this.PluginText.T("content.breach", "Breach"), position, PathKind.Tile);
                }
            }

            // Compare all pit markers by grid distance, independent of the order of the cache.
            (string key, Vector2 pos, Vector4 color)? nearest = null;
            var bestDistance = float.PositiveInfinity;
            foreach (var node in this.trackedNodes)
            {
                var (gridPos, _, category, _) = node.Value;
                var icon = this.ResolveTrackedIcon(node.Value);
                if (icon == null || !icon.ShowPath || !icon.Draw)
                {
                    continue;
                }

                if (node.Value.IconKey == RadarSettings.AbyssPitKey)
                {
                    var distance = Vector2.DistanceSquared(pPos, gridPos);
                    if (distance < bestDistance ||
                        (distance == bestDistance && string.CompareOrdinal(node.Key, nearest?.key) < 0))
                    {
                        nearest = (node.Key, gridPos, icon.PathColor);
                        bestDistance = distance;
                    }

                    continue;
                }

                if (category == "abyss")
                {
                    this.IsAbyssNodeReached(node.Key, pPos, gridPos);
                }
                // Supplies stay routable while their icon is visible, even after reaching them.
                else if (category != "supplies")
                {
                    this.MarkReachedIfClose(node.Key, pPos, gridPos);
                }

                this.tileIconPathSnapshot.Add((node.Key, gridPos, icon.PathColor));
                this.AddPathRow(node.Key, node.Value.IconKey, gridPos, PathKind.Tile);
            }

            if (nearest.HasValue)
            {
                this.tileIconPathSnapshot.Add(nearest.Value);
                this.AddPathRow(nearest.Value.key, RadarSettings.AbyssPitKey, nearest.Value.pos, PathKind.Tile);
            }
        }

        /// <summary>
        /// Rebuilds entity paths on a background thread (throttled).
        /// </summary>
        private void RebuildEntityPaths()
        {
            if (!this.Settings.ShowEntityPaths)
            {
                return;
            }

            var now = Environment.TickCount64;
            var forceFull = now >= this.nextEntityFullRecomputeTime;
            if (now < this.nextEntityRecomputeTime && !forceFull)
            {
                return;
            }

            if (forceFull)
            {
                this.nextEntityFullRecomputeTime = now + this.Settings.PathFullRecomputeIntervalMs;
            }

            this.nextEntityRecomputeTime = now + this.Settings.PathRecomputeIntervalMs;

            if (this.entityPathSnapshot.Count == 0 && this.tileIconPathSnapshot.Count == 0)
            {
                return;
            }

            if (this.pendingEntityPathTask != null && !this.pendingEntityPathTask.IsCompleted)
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

            var pPos = new Vector2(playerRender.GridPosition.X, playerRender.GridPosition.Y);
            var doorOverrides = LineWalker.BuildDoorOverrideMap(currentAreaInstance);

            // Exclude reached targets from the work the background task does. This is safe:
            // the task gets its own private copy here, and the throttle above guarantees the
            // previous task has already completed (the pipeline is effectively "restarted"
            // each cycle), so we never mutate data a running task is reading. Reached entries
            // drop out of the cache on the next swap, and the draw path skips them regardless.
            var snap = this.entityPathSnapshot
                .Where(e => !this.IsPathHidden(e.cacheKey)).ToArray();
            var tileSnap = this.tileIconPathSnapshot
                .Where(t => !this.IsPathHidden(t.cacheKey)).ToArray();
            var segs = forceFull ? 0 : this.Settings.PathRecomputeSegments;
            var oldEntityCache = this.entityPathCache;
            var oldTileCache = this.tileIconPathCache;
            var approaches = this.mapContent.StrongholdApproaches;
            var wd = walkableData;
            var bpr = bytesPerRow;
            var pp = pPos;
            var doors = doorOverrides;

            this.pendingEntityPathTask = Task.Run(() =>
            {
                var newCache = new Dictionary<uint, List<Vector2>?>();
                foreach (var (id, _, pos, _) in snap)
                {
                    oldEntityCache.TryGetValue(id, out var prev);
                    newCache[id] = ComputePath(wd, bpr, pp, pos, doors, prev, segs);
                }

                var newTileCache = new Dictionary<string, List<Vector2>?>();
                foreach (var (key, pos, _) in tileSnap)
                {
                    oldTileCache.TryGetValue(key, out var prev);
                    if (approaches != null && key.StartsWith("stronghold|", StringComparison.Ordinal))
                    {
                        // Keep the selected wall even on full path refreshes.
                        var route = prev is { Count: > 0 }
                            ? ComputePath(wd, bpr, pp, prev[^1], doors, prev, segs, float.PositiveInfinity)
                            : null;
                        newTileCache[key] = route ?? Pathfinder.FindPath(
                            wd, bpr, (int)Math.Round(pp.X), (int)Math.Round(pp.Y), (int)pos.X, (int)pos.Y,
                            doors, maxDistance: float.PositiveInfinity, approachCells: approaches);
                        continue;
                    }

                    var maxDistance = key.StartsWith("supplies|", StringComparison.Ordinal)
                        ? float.PositiveInfinity
                        : Pathfinder.DefaultMaxDistance;
                    newTileCache[key] = ComputePath(wd, bpr, pp, pos, doors, prev, segs, maxDistance);
                }

                Interlocked.Exchange(ref this.entityPathCache, newCache);
                Interlocked.Exchange(ref this.tileIconPathCache, newTileCache);
            });
        }

        /// <summary>
        /// Draws cached entity paths. Must be called after CollectEntityPaths.
        /// </summary>
        private void DrawEntityPaths(
            Vector2 mapCenter,
            Vector2 trackingPos,
            float trackingHeight,
            bool forceWindowDrawList = false)
        {
            if (!this.Settings.ShowEntityPaths ||
                (this.entityPathSnapshot.Count == 0 && this.tileIconPathSnapshot.Count == 0))
            {
                return;
            }

            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;
            var gridHeightData = currentAreaInstance.GridHeightData;

            ImDrawListPtr fgDraw;
            if (forceWindowDrawList || this.Settings.DrawPOIInCull)
            {
                fgDraw = ImGui.GetWindowDrawList();
            }
            else
            {
                fgDraw = ImGui.GetBackgroundDrawList();
            }

            var thickness = this.Settings.IconPathThickness;

            foreach (var (entityId, cacheKey, _, color) in this.entityPathSnapshot)
            {
                if (this.IsPathHidden(cacheKey) ||
                    !this.entityPathCache.TryGetValue(entityId, out var cachedPath) ||
                    cachedPath == null || cachedPath.Count <= 1)
                {
                    continue;
                }

                var pathColor = ImGuiHelper.Color(
                    (uint)(color.X * 255),
                    (uint)(color.Y * 255),
                    (uint)(color.Z * 255),
                    (uint)(color.W * 255));

                var startPt = cachedPath[0];
                float startPtHeight = 0;
                var sx = (int)startPt.X;
                var sy = (int)startPt.Y;
                if (sx >= 0 && sx < gridHeightData[0].Length &&
                    sy >= 0 && sy < gridHeightData.Length)
                {
                    startPtHeight = gridHeightData[sy][sx];
                }
                var prevScreen = mapCenter + Helper.DeltaInWorldToMapDelta(startPt - trackingPos, -trackingHeight + startPtHeight);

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
                    fgDraw.AddLine(prevScreen, ptScreen, pathColor, thickness + 1f);
                    prevScreen = ptScreen;
                }
            }

            // --- Terrain-tile icon paths ---
            foreach (var (cacheKey, _, color) in this.tileIconPathSnapshot)
            {
                if (this.IsPathHidden(cacheKey) ||
                    !this.tileIconPathCache.TryGetValue(cacheKey, out var cachedPath) ||
                    cachedPath == null || cachedPath.Count <= 1)
                {
                    continue;
                }

                var pathColor = ImGuiHelper.Color(
                    (uint)(color.X * 255),
                    (uint)(color.Y * 255),
                    (uint)(color.Z * 255),
                    (uint)(color.W * 255));

                var startPt = cachedPath[0];
                float startPtHeight = 0;
                var sx = (int)startPt.X;
                var sy = (int)startPt.Y;
                if (sx >= 0 && sx < gridHeightData[0].Length &&
                    sy >= 0 && sy < gridHeightData.Length)
                {
                    startPtHeight = gridHeightData[sy][sx];
                }
                var prevScreen = mapCenter + Helper.DeltaInWorldToMapDelta(startPt - trackingPos, -trackingHeight + startPtHeight);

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
                    fgDraw.AddLine(prevScreen, ptScreen, pathColor, thickness + 1f);
                    prevScreen = ptScreen;
                }
            }
        }

        /// <summary>
        /// Select the path history and tracked nodes for this map instance.
        /// </summary>
        private void SwitchReachedPathsToCurrentArea()
        {
            this.mapContent = new();
            this.sleepingMarkers = [];
            this.nextSupplyScanTime = 0;
            this.nextAbyssScanTime = 0;
            this.abyssScatter = new();
            var areaHash = Core.States.InGameStateObject.CurrentAreaInstance.AreaHash;
            this.SwitchPathHistory(areaHash);
            if (string.IsNullOrEmpty(areaHash))
            {
                this.trackedNodes = new();
                return;
            }

            if (!this.trackedNodesByArea.TryGetValue(areaHash, out var tracked))
            {
                tracked = new();
                this.trackedNodesByArea[areaHash] = tracked;
            }

            this.trackedNodes = tracked;
        }

        /// <summary>
        /// Records a static tracked node into the per-map cache
        /// so it stays drawn for the rest of the map. Keyed by category + icon key + rounded grid
        /// position (stable for static objects). Safe to call from any thread.
        /// </summary>
        private void RecordTrackedNode(string category, string iconKey, Vector2 gridPos, float height)
        {
            var key = $"{category}|{iconKey}|{(int)gridPos.X}|{(int)gridPos.Y}";
            this.trackedNodes[key] = new TrackedNode(gridPos, height, category, iconKey);
        }

        private static void ObservePit(ConcurrentDictionary<string, TrackedNode> target, Entity entity, Render render)
        {
            var grid = render.GridPosition;
            if (!(grid.X > 0 && grid.Y > 0) || !float.IsFinite(grid.X) || !float.IsFinite(grid.Y))
            {
                return;
            }

            var key = $"abyss|{RadarSettings.AbyssPitKey}|{(int)grid.X}|{(int)grid.Y}";
            // AbyssNodeBase.ot: 1 is untouched, 2 is spawning, 3/4 close on failure/success.
            // A late sleeping scan cannot undo a confirmed closure.
            var closed = entity.TryGetComponent<Transitionable>(out var transition) &&
                transition.CurrentState is 3 or 4;
            var node = new TrackedNode(new Vector2(grid.X, grid.Y), render.TerrainHeight, "abyss", RadarSettings.AbyssPitKey)
            {
                IsClosed = closed,
            };
            if (closed)
            {
                target[key] = node;
            }
            else
            {
                target.TryAdd(key, node);
            }
        }

        // The same model appears in several rotated room templates. Use its actual position
        // as an approximate target and never infer an opened state from a decoration.
        private static void RecordSupplyDecoration(ConcurrentDictionary<string, TrackedNode> target, Entity entity, SupplyRooms rooms)
        {
            if (!entity.TryGetComponent<Animated>(out var animated))
            {
                return;
            }

            var dedicated = animated.ModelPath.StartsWith(SupplyModelPrefix, StringComparison.OrdinalIgnoreCase);
            if ((!dedicated && !SupplyRooms.Uses(animated.ModelPath)) || !entity.TryGetComponent<Render>(out var render))
            {
                return;
            }

            var grid = render.GridPosition;
            if (grid.X <= 0 || grid.Y <= 0 || !float.IsFinite(grid.X) || !float.IsFinite(grid.Y))
            {
                return;
            }

            var pos = new Vector2(grid.X, grid.Y);
            if (dedicated)
            {
                RecordSupplyLocation(target, pos, render.TerrainHeight);
            }
            else
            {
                rooms.Add(animated.ModelPath, pos, render.TerrainHeight);
            }
        }

        private static void RecordSupplyLocation(ConcurrentDictionary<string, TrackedNode> target, Vector2 pos, float height)
        {
            var key = $"supplies|{RadarSettings.SuppliesChestKey}|{(int)pos.X}|{(int)pos.Y}";
            if (target.ContainsKey(key))
            {
                return;
            }

