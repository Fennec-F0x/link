            // Serialize with opening observations from the other scan. An opened chest
            // can be observed before its decoration, especially on an area revisit.
            lock (target)
            {
                if (!target.Any(pair => MatchesSupply(pair.Value, pos)))
                {
                    target.TryAdd(key, new TrackedNode(pos, height, "supplies", RadarSettings.SuppliesChestKey));
                }
            }
        }

        // The chest and its decoration occupy different positions in the room.
        private static bool MatchesSupply(TrackedNode node, Vector2 pos) =>
            node.Category == "supplies" && Vector2.DistanceSquared(node.GridPos, pos) <= 24f * 24f;

        private static void ObserveSupplyOpening(ConcurrentDictionary<string, TrackedNode> target, Entity entity, Render render)
        {
            if (!entity.TryGetComponent<Chest>(out var chest) || !chest.IsOpened)
            {
                return;
            }

            var grid = render.GridPosition;
            var pos = new Vector2(grid.X, grid.Y);
            var key = $"opened|supplies|{(int)pos.X}|{(int)pos.Y}";
            if (target.ContainsKey(key))
            {
                return;
            }

            lock (target)
            {
                target[key] = new TrackedNode(pos, render.TerrainHeight, "supplies", RadarSettings.SuppliesChestKey) { IsOpened = true };
                foreach (var pair in target)
                {
                    if (!pair.Value.IsOpened && MatchesSupply(pair.Value, pos))
                    {
                        target[pair.Key] = pair.Value with { IsOpened = true };
                    }
                }
            }
        }

        /// <summary>
        /// Classifies an entity path into a tracked (category, iconKey), or null if not tracked.
        /// Static + side-effect-free so it is safe to call from the background scan thread.
        /// </summary>
        private static (string category, string iconKey)? ClassifyTrackedPath(string path)
        {
            if (path == Entity.SuppliesChestPath)
            {
                return ("supplies", RadarSettings.SuppliesChestKey);
            }

            if (path.Contains("AbyssCrack"))
            {
                return ("abyss", "Abyss Crack");
            }

            if (path.Contains("AbyssFinalNodeBase"))
            {
                return ("abyss", "Abyss Pit");
            }

            var strongboxKey = RadarSettings.StrongboxKeyForPath(path);
            if (strongboxKey != null)
            {
                return ("strongbox", strongboxKey);
            }

            return null;
        }

        /// <summary>
        /// Resolves the configured icon for a tracked node's category + key.
        /// </summary>
        private IconPicker? ResolveTrackedIcon(TrackedNode node)
        {
            // Keep closed pits in the cache so they still suppress nearby terrain estimates.
            if (node.IsOpened || node.IsClosed)
            {
                return null;
            }

            if (node.IsEstimate &&
                this.trackedNodes.Any(pair => !pair.Value.IsEstimate && pair.Value.IconKey == RadarSettings.AbyssPitKey &&
                    Vector2.DistanceSquared(pair.Value.GridPos, node.GridPos) <= 23f * 23f))
            {
                return null;
            }

            var dict = node.Category switch
            {
                "supplies" => this.Settings.SuppliesIcons,
                "strongbox" => this.Settings.StrongboxIcons,
                _ => this.Settings.AbyssIcons,
            };
            return dict.TryGetValue(node.IconKey, out var icon) ? icon : null;
        }

        internal static string? SpiritIconKey(string path)
        {
            // Match the base name before @level, excluding PossesedDaemon variants.
            var level = path.IndexOf('@');
            var basePath = level < 0 ? path.AsSpan() : path.AsSpan(0, level);
            foreach (var (spiritPath, key) in RadarSettings.AzmeriSpiritPathMap)
            {
                if (basePath.SequenceEqual(spiritPath.AsSpan()))
                {
                    return key;
                }
            }

            return null;
        }

        /// <summary>
        /// Throttled background scan for sleeping spirits, static objects and campaign POIs.
        /// Found nodes are merged into the per-map cache so they're revealed at the larger
        /// sleeping-entity radius and persist once seen.
        /// </summary>
        private void RebuildTrackedNodes(bool suppliesEnabled)
        {
            var pois = this.entityPois;
            var findPois = this.Settings.ShowImportantPOI && pois.HasMissing;
            var findAbyss = this.Settings.AbyssIcons.TryGetValue(RadarSettings.AbyssPitKey, out var encounter) && encounter.Draw;
            var findSpirits = this.Settings.ShowMapContent ||
                (!this.Settings.HideOutsideNetworkBubble && this.Settings.AzmeriSpiritIcons.Values.Any(i => i.Draw));
            var findBreaches = this.Settings.ShowMapContent || (!this.Settings.HideOutsideNetworkBubble &&
                this.Settings.BreachIcons.TryGetValue("Breach", out var breach) && breach.Draw);
            var findEssences = this.Settings.ShowMapContent || (!this.Settings.HideOutsideNetworkBubble &&
                this.Settings.EssenceIcons.TryGetValue("Essence", out var essence) && essence.Draw);
            var anyEnabled =
                findEssences || findBreaches || findSpirits || findPois || findAbyss ||
                (this.Settings.AbyssIcons.TryGetValue("Abyss Crack", out var crackIcon) && crackIcon.Draw) ||
                this.Settings.StrongboxIcons.Values.Any(i => i.Draw) ||
                this.Settings.SuppliesIcons.Values.Any(i => i.Draw);
            if (!anyEnabled)
            {
                return;
            }

            var now = Environment.TickCount64;
            if (now < this.nextTrackedScanTime)
            {
                return;
            }

            this.nextTrackedScanTime = now + TrackedScanIntervalMs;

            if (this.pendingTrackedScanTask != null && !this.pendingTrackedScanTask.IsCompleted)
            {
                return;
            }

            var areaInstance = Core.States.InGameStateObject.CurrentAreaInstance;
            var target = this.trackedNodes;
            var heights = areaInstance.GridHeightData;
            var scatter = findAbyss && now >= this.nextAbyssScanTime && heights.Length > 0 ? this.abyssScatter : null;
            if (scatter != null)
            {
                this.nextAbyssScanTime = now + 5000;
                foreach (var entry in areaInstance.AwakeEntities)
                {
                    if (entry.Value.IsValid && entry.Value.Path == AbyssScatter.EntityPath)
                    {
                        scatter.Observe(entry.Value, heights);
                    }
                }
            }
            // Reading animated models for hundreds of generic decorations is more expensive
            // than classifying by entity path. Retry periodically as the area loads.
            SupplyRooms? rooms = null;
            if (suppliesEnabled && now >= this.nextSupplyScanTime)
            {
                this.nextSupplyScanTime = now + 5000;
                rooms = new SupplyRooms();
                foreach (var entry in areaInstance.AwakeEntities)
                {
                    if (entry.Value.IsValid && IsSupplyDoodad(entry.Value.Path))
                    {
                        RecordSupplyDecoration(target, entry.Value, rooms);
                    }
                }
            }

            var areaHash = areaInstance.AreaHash;
            var content = this.mapContent;
            const string doodad = "Metadata/MiscellaneousObjects/Doodad";
            var camp = content.ShouldCheckCamps(now) ? new ConcurrentBag<Vector2>() : null;

            var walls = content.NeedsStrongholdScan ? new ConcurrentBag<Vector2>() : null;

            void ObserveBreachDecoration(Entity entity)
            {
                if (walls != null && entity.Path == MapContent.BreachBlockerPath &&
                    entity.TryGetComponent<Render>(out var wall))
                {
                    var position = wall.GridPosition;
                    walls.Add(new Vector2(position.X, position.Y));
                    return;
                }

                if (camp != null && entity.Path == doodad &&
                    entity.TryGetComponent<Animated>(out var animated) &&
                    animated.ModelPath.StartsWith("Metadata/Terrain/Doodads/Leagues/Expedition/Encampment/", StringComparison.OrdinalIgnoreCase) &&
                    entity.TryGetComponent<Render>(out var render))
                {
                    var grid = render.GridPosition;
                    camp.Add(new Vector2(grid.X, grid.Y));
                }
            }

            if (camp != null || walls != null)
            {
                foreach (var entry in areaInstance.AwakeEntities)
                {
                    if (entry.Value.IsValid)
                    {
                        ObserveBreachDecoration(entry.Value);
                    }
                }
            }

            this.pendingTrackedScanTask = Task.Run(() =>
            {
                var markers = new ConcurrentBag<SleepingMarker>();
                areaInstance.ScanSleepingEntities(
                    p => (camp != null && p == doodad) ||
                         (findEssences && p == MapContent.EssencePath) ||
                         (findBreaches && MapContent.IsBreachTarget(p)) ||
                         (walls != null && p == MapContent.BreachBlockerPath) ||
                         (findSpirits && p.StartsWith(RadarSettings.AzmeriSpiritPathPrefix, StringComparison.Ordinal)) ||
                         (rooms != null && IsSupplyDoodad(p)) ||
                         (scatter != null && p == AbyssScatter.EntityPath) ||
                         ClassifyTrackedPath(p) != null || (findPois && pois.MayMatch(p)),
                    (key, entity) =>
                    {
                        if (findPois)
                        {
                            pois.Observe(entity);
                        }

                        ObserveBreachDecoration(entity);

                        if (findEssences && entity.Path == MapContent.EssencePath &&
                            entity.TryGetComponent<Targetable>(out var targetable) && targetable.IsTargetable &&
                            entity.TryGetComponent<Render>(out var crystal))
                        {
                            var grid = crystal.GridPosition;
                            entity.TryGetComponent<Monolith>(out var monolith);
                            markers.Add(new SleepingMarker(key, new Vector2(grid.X, grid.Y), crystal.TerrainHeight, "Essence", monolith?.Rewards));
                            return;
                        }

                        if (findBreaches && MapContent.IsBreachTarget(entity.Path) &&
                            entity.TryGetComponent<Render>(out var initiator))
                        {
                            var grid = initiator.GridPosition;
                            markers.Add(new SleepingMarker(key, new Vector2(grid.X, grid.Y), initiator.TerrainHeight, entity.Path));
                            return;
                        }

                        if (findSpirits && entity.Path.StartsWith(RadarSettings.AzmeriSpiritPathPrefix, StringComparison.Ordinal) &&
                            SpiritIconKey(entity.Path) is { } spiritKey && entity.TryGetComponent<MinimapIcon>(out _) &&
                            entity.TryGetComponent<Render>(out var render))
                        {
                            var grid = render.GridPosition;
                            markers.Add(new SleepingMarker(key, new Vector2(grid.X, grid.Y), render.TerrainHeight, spiritKey));
                            return;
                        }

                        if (scatter != null && entity.Path == AbyssScatter.EntityPath)
                        {
                            scatter.Observe(entity, heights);
                            return;
                        }

                        if (rooms != null && IsSupplyDoodad(entity.Path))
                        {
                            RecordSupplyDecoration(target, entity, rooms);
                            return;
                        }

                        var classified = ClassifyTrackedPath(entity.Path);
                        if (classified == null)
                        {
                            return;
                        }

                        if (!entity.TryGetComponent<Render>(out var r))
                        {
                            return;
                        }

                        var (category, iconKey) = classified.Value;
                        if (category == "abyss")
                        {
                            content.ObserveAbyss();
                        }

                        if (iconKey == RadarSettings.AbyssPitKey)
                        {
                            ObservePit(target, entity, r);
                            return;
                        }

                        if (category == "supplies")
                        {
                            ObserveSupplyOpening(target, entity, r);
                            return;
                        }

                        var gridPos = new Vector2(r.GridPosition.X, r.GridPosition.Y);
                        var k = $"{category}|{iconKey}|{(int)gridPos.X}|{(int)gridPos.Y}";
                        target[k] = new TrackedNode(gridPos, r.TerrainHeight, category, iconKey);
                    });
                if (areaHash == areaInstance.AreaHash && ReferenceEquals(target, this.trackedNodes))
                {
                    if (camp != null)
                    {
                        content.ExcludeCamps(camp);
                    }

                    if (walls != null)
                    {
                        content.ObserveStrongholdWalls(walls);
                    }

                    this.sleepingMarkers = markers.ToArray();
                }

                rooms?.Find((pos, height) => RecordSupplyLocation(target, pos, height));
                if (scatter != null && ReferenceEquals(target, this.trackedNodes) && ReferenceEquals(scatter, this.abyssScatter))
                {
                    var targets = scatter.Targets(areaInstance.GridWalkableData, areaInstance.TerrainMetadata.BytesPerRow);
                    var keys = new HashSet<string>();
                    foreach (var position in targets)
                    {
                        if ((uint)position.Y < heights.Length && (uint)position.X < heights[(int)position.Y].Length)
                        {
                            var height = heights[(int)position.Y][(int)position.X];
                            var key = $"abyss|scatter|{(int)position.X}|{(int)position.Y}";
                            keys.Add(key);
                            content.ObserveAbyss();
                            target[key] = new TrackedNode(position, height, "abyss", RadarSettings.AbyssPitKey) { IsEstimate = true };
                        }
                    }

                    foreach (var pair in target)
                    {
                        if (pair.Value.IsEstimate && !keys.Contains(pair.Key))
                        {
                            target.TryRemove(pair.Key, out _);
                        }
                    }
                }
            });
        }

        /// <summary>
        /// If the feature is enabled and the player is within
        /// <see cref="RadarSettings.ReachedPathDistance"/> of the target, records
        /// <paramref name="key"/> as reached for the current map instance so its path stays
        /// hidden for the rest of the map (even after the player moves away). Called during
        /// path collection, where the player position is available.
        /// </summary>
        private void MarkReachedIfClose(string key, Vector2 playerPos, Vector2 targetPos)
        {
            if (!this.Settings.HideReachedPaths || this.areaPaths.Reached.Contains(key))
            {
                return;
            }

            var threshold = this.Settings.ReachedPathDistance;
            if (Vector2.DistanceSquared(playerPos, targetPos) <= threshold * threshold)
            {
                this.areaPaths.Reached.Add(key);
            }
        }

        /// <summary>
        /// Whether a cached Abyss crack has been reached. Abyss entities can disappear
        /// while their tracked nodes intentionally remain cached, so this uses the node's stable
        /// position key and the per-area reached set to keep both its icon and path retired after
        /// leaving and returning to the same map instance.
        /// </summary>
        private bool IsAbyssNodeReached(string key, Vector2 playerPos, Vector2 nodePos)
        {
            if (this.areaPaths.Reached.Contains(key))
            {
                return true;
            }

            var threshold = this.Settings.ReachedPathDistance;
            if (Vector2.DistanceSquared(playerPos, nodePos) > threshold * threshold)
            {
                return false;
            }

            this.areaPaths.Reached.Add(key);
            return true;
        }

        /// <summary>
        /// Whether a Runestone Encounter's socket-count label should be hidden because the player
        /// has gotten close to it. Gated by <see cref="RadarSettings.HideRunestoneSocketsWhenNear"/>
        /// and uses the single <see cref="RadarSettings.ReachedPathDistance"/>. Remembered per map
        /// (its own key namespace in the reached set), independent of path hiding.
        /// </summary>
        private bool IsRunestoneSocketHidden(uint entityId, Vector2 playerPos, Vector2 runestonePos)
        {
            if (!this.Settings.HideRunestoneSocketsWhenNear)
            {
                return false;
            }

            var key = $"rune-socket|{entityId}";
            if (this.areaPaths.Reached.Contains(key))
            {
                return true;
            }

            var threshold = this.Settings.ReachedPathDistance;
            if (Vector2.DistanceSquared(playerPos, runestonePos) <= threshold * threshold)
            {
                this.areaPaths.Reached.Add(key);
                return true;
            }

            return false;
        }

        /// <summary>
        /// Smart path computation with optional partial recompute.
        /// If segments > 0 and a previous path exists, only recomputes the first
        /// N segments and splices the tail of the old path.
        /// </summary>
        private static List<Vector2>? ComputePath(
            byte[] walkableData,
            int bytesPerRow,
            Vector2 playerPos,
            Vector2 targetPos,
            HashSet<(int, int)>? doorOverrides,
            List<Vector2>? previousPath,
            int segments,
            float maxDistance = Pathfinder.DefaultMaxDistance)
        {
            // Full recompute if segments is 0, no previous path, or path is too short
            if (segments <= 0 || previousPath == null || previousPath.Count <= segments + 1)
            {
                var lineResult = LineWalker.CheckLine(walkableData, bytesPerRow, playerPos, targetPos, doorOverrides);
                if (lineResult.IsClear)
                {
                    return new List<Vector2> { playerPos, targetPos };
                }

                return Pathfinder.FindPath(walkableData, bytesPerRow, playerPos, targetPos, doorOverrides, maxDistance: maxDistance);
            }

            // Partial recompute: path from player to old path point N, then splice
            var splicePoint = previousPath[segments];
            var partialPath = Pathfinder.FindPath(walkableData, bytesPerRow, playerPos, splicePoint, doorOverrides, maxDistance: maxDistance);

            if (partialPath == null || partialPath.Count == 0)
            {
                // Partial path failed â€” fall back to full recompute
                var lineResult = LineWalker.CheckLine(walkableData, bytesPerRow, playerPos, targetPos, doorOverrides);
                if (lineResult.IsClear)
                {
                    return new List<Vector2> { playerPos, targetPos };
                }

                return Pathfinder.FindPath(walkableData, bytesPerRow, playerPos, targetPos, doorOverrides, maxDistance: maxDistance);
            }

            // Splice: partial path + tail of old path (skip the splice point to avoid duplicate)
            var result = new List<Vector2>(partialPath.Count + previousPath.Count - segments);
            result.AddRange(partialPath);
            for (var i = segments + 1; i < previousPath.Count; i++)
            {
                result.Add(previousPath[i]);
            }

            return result;
        }

        private IEnumerator<Wait> ClearCachesAndUpdateAreaInfo()
        {
            while (true)
            {
                yield return new Wait(RemoteEvents.AreaChanged);
                this.RefreshAreaInfo();
            }
        }

        private void RefreshAreaIfIdentityChanged()
        {
            var instance = Core.States.InGameStateObject.CurrentAreaInstance;
            if (instance.Address == IntPtr.Zero ||
                (instance.Address == this.observedAreaInstanceAddress &&
                 instance.AreaHash == this.observedAreaHash))
            {
                return;
            }

            Console.WriteLine(
                $"[Radar] Area identity changed to 0x{instance.Address.ToInt64():X} " +
                $"(hash {instance.AreaHash}); refreshing map caches.");
            this.RefreshAreaInfo();
        }

        private void RefreshAreaInfo()
        {
            this.CleanUpRadarPluginCaches();
            var instance = Core.States.InGameStateObject.CurrentAreaInstance;
            this.observedAreaInstanceAddress = instance.Address;
            this.observedAreaHash = instance.AreaHash;
            this.currentAreaName = Core.States.InGameStateObject.CurrentWorldInstance.AreaDetails.Id;
            this.Settings.ImportantTgts.TryGetValue(this.currentAreaName, out var defaults);
            this.entityPois = new(defaults);
            this.SwitchReachedPathsToCurrentArea();
            this.LogBossArenaTgtMatches();
        }

        private void LogBossArenaTgtMatches()
        {
            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;
            Console.WriteLine($"BossArena: area={this.currentAreaName}, TgtTilesLocations count={currentAreaInstance.TgtTilesLocations.Count}, BossArenaTgts count={this.Settings.BossArenaTgts.Count}");
            foreach (var bossTgt in this.Settings.BossArenaTgts)
            {
                if (currentAreaInstance.TgtTilesLocations.ContainsKey(bossTgt.Key))
                {
                    Console.WriteLine($"  BossArena MATCH: \"{bossTgt.Key}\"");
                }
            }
        }

        private IEnumerator<Wait> OnMove()
        {
            while (true)
            {
                yield return new Wait(GameHelperEvents.OnMoved);
                this.UpdateMiniMapDetails();
                this.UpdateLargeMapDetails();
                if (this.Settings.MakeCullWindowFullScreen)
                {
                    this.Settings.CullWindowPos = Vector2.Zero;

                    this.Settings.CullWindowSize.X = Core.Process.WindowArea.Size.Width;
                    this.Settings.CullWindowSize.Y = Core.Process.WindowArea.Size.Height;
                    this.skipOneSettingChange = false;
                }
                else if (this.skipOneSettingChange)
                {
                    this.skipOneSettingChange = false;
                }
                else
                {
                    this.Settings.ModifyCullWindow = true;
                }
            }
        }

        private IEnumerator<Wait> OnClose()
        {
            while (true)
            {
                yield return new Wait(GameHelperEvents.OnClose);
                this.SwitchPathHistory(string.Empty);
                this.skipOneSettingChange = true;
                this.CleanUpRadarPluginCaches();
            }
        }

        private IEnumerator<Wait> OnForegroundChange()
        {
            while (true)
            {
                yield return new Wait(GameHelperEvents.OnForegroundChanged);
                this.UpdateMiniMapDetails();
                this.UpdateLargeMapDetails();
            }
        }

        private void UpdateMiniMapDetails()
        {
            // Scale the base-resolution diagonal with the window height so that
            // the world-to-pixel ratio tracks the game's own vertical scaling.
            // Changing only the window width does not affect the map scale.
            var map = Core.States.InGameStateObject.GameUi.MiniMap;
            var baseRes = GameOffsets.Objects.UiElement.UiElementBaseFuncs.BaseResolution;
            var baseDiag = Math.Sqrt((baseRes.X * baseRes.X) + (baseRes.Y * baseRes.Y));
            this.miniMapDiagonalLength = baseDiag * map.Size.Y / baseRes.Y;
        }

        private void UpdateLargeMapDetails()
        {
            var map = Core.States.InGameStateObject.GameUi.LargeMap;
            var baseRes = GameOffsets.Objects.UiElement.UiElementBaseFuncs.BaseResolution;
            var baseDiag = Math.Sqrt((baseRes.X * baseRes.X) + (baseRes.Y * baseRes.Y));
            this.largeMapDiagonalLength = baseDiag * map.Size.Y / baseRes.Y;
        }

        private void RemoveMapTexture()
        {
            this.walkableMapTexture = IntPtr.Zero;
            this.walkableMapDimension = Vector2.Zero;
            this.nextMapTextureAttemptTime = 0;
            Core.Overlay.RemoveImage("walkable_map");
        }

        // AreaChanged can arrive during loading. Build on a drawable frame and retry
        // missing terrain without clearing paths or waiting for another area change.
        private void EnsureMapTexture()
        {
            if (!this.Settings.DrawWalkableMap || this.walkableMapTexture != IntPtr.Zero)
            {
                return;
            }

            var now = Environment.TickCount64;
            if (now < this.nextMapTextureAttemptTime)
            {
                return;
            }

            var firstAttempt = this.nextMapTextureAttemptTime == 0;
            this.nextMapTextureAttemptTime = now + 1000;
            var instance = Core.States.InGameStateObject.CurrentAreaInstance;
            var gridHeightData = instance.GridHeightData;
            var mapWalkableData = instance.GridWalkableData;
            var bytesPerRow = instance.TerrainMetadata.BytesPerRow;
            var worldToGridHeightMultiplier = instance.WorldToGridConvertor * 2f;
            if (bytesPerRow <= 0 || mapWalkableData == null || mapWalkableData.Length == 0 ||
                gridHeightData == null || gridHeightData.Length == 0)
            {
                // Log only once for areas with no terrain (e.g. Sekhemas).
                if (!firstAttempt)
                {
                    return;
                }

                var meta = instance.TerrainMetadata;
                Console.WriteLine(
                    $"[Radar] No terrain data for area {instance.AreaHash}. " +
                    $"TotalTiles=({meta.TotalTiles.X},{meta.TotalTiles.Y}) " +
                    $"BytesPerRow={meta.BytesPerRow} " +
                    $"WalkableLen={mapWalkableData?.Length ?? -1} " +
                    $"HeightLen={gridHeightData?.Length ?? -1} " +
                    $"TileHeightMul={meta.TileHeightMultiplier}");
                return;
            }

            var mapEdgeDetector = new MapEdgeDetector(mapWalkableData, bytesPerRow);
            var imageWidth = bytesPerRow * 2;
            var imageHeight = mapEdgeDetector.TotalRows;

            // Guard against enormous images (e.g. procedurally generated areas)
            if (imageWidth <= 0 || imageHeight <= 0 ||
                (long)imageWidth * imageHeight > 200_000_000)
            {
                return;
            }

            using var image = new SKBitmap(imageWidth, imageHeight, SKColorType.Rgba8888, SKAlphaType.Unpremul);
            image.Erase(SKColors.Transparent);
            var color = ImGui.ColorConvertFloat4ToU32(this.Settings.WalkableMapColor);
            Parallel.For(0, gridHeightData.Length, y =>
            {
                var pixels = System.Runtime.InteropServices.MemoryMarshal.Cast<byte, uint>(image.GetPixelSpan());
                for (var x = 1; x < gridHeightData[y].Length - 1; x++)
                {
                    if (!mapEdgeDetector.IsBorder(x, y))
                    {
                        continue;
                    }

                    var height = (int)(gridHeightData[y][x] / worldToGridHeightMultiplier);
                    var imageX = x - height;
                    var imageY = y - height;

                    if (mapEdgeDetector.IsInsideMapBoundary(imageX, imageY))
                    {
                        pixels[(imageY * imageWidth) + imageX] = color;
                    }
                }
            });
#if DEBUG
            using (var file = File.Create(Path.Combine(this.DllDirectory,
                       $"current_map_{Core.States.InGameStateObject.CurrentAreaInstance.AreaHash}.jpeg")))
            {
                image.Encode(file, SKEncodedImageFormat.Jpeg, 90);
            }
#endif
            this.walkableMapDimension = new Vector2(imageWidth, imageHeight);
            var longestSide = Math.Max(imageWidth, imageHeight);
            using var resized = longestSide > 8192
                ? image.Resize(
                    new SKSizeI(Math.Max(1, (int)(imageWidth * 8192L / longestSide)),
                                Math.Max(1, (int)(imageHeight * 8192L / longestSide))),
                    new SKSamplingOptions(SKFilterMode.Linear))
                    ?? throw new InvalidOperationException("Failed to resize the walkable map.")
                : null;
            Core.Overlay.AddOrGetImagePointer("walkable_map", resized ?? image, false, out var t);
            this.walkableMapTexture = t;
        }

        private IconPicker RarityToIconMapping(
            Rarity rarity,
            IconPicker normalMonsterIcon,
            IconPicker magicMonsterIcon,
            IconPicker rareMonsterIcon,
            IconPicker uniqueMonsterIcon)
        {
            return rarity switch
            {
                Rarity.Magic => magicMonsterIcon,
                Rarity.Rare => rareMonsterIcon,
                Rarity.Unique => uniqueMonsterIcon,
                _ => normalMonsterIcon,
            };
        }

        private Vector2 GetTextHalfSize(string text)
        {
            if (string.IsNullOrEmpty(text))
            {
                return Vector2.Zero;
            }

            if (!this.textHalfSizeCache.TryGetValue(text, out var size))
            {
                size = ImGui.CalcTextSize(text) / 2;
                this.textHalfSizeCache[text] = size;
            }

            return size;
        }

        private string DelveChestPathToIcon(string path)
        {
            return path.Replace(this.delveChestStarting, null, StringComparison.Ordinal);
        }

        private void DrawEntityPathEnding(string path, ImDrawListPtr fgDraw, Vector2 pos)
        {
            var lastIndex = path.LastIndexOf('/') + 1;
            if (lastIndex < 0 || lastIndex >= path.Length)
            {
                lastIndex = 0;
            }

            var displayName = path.AsSpan(lastIndex, path.Length - lastIndex);
            var pNameSizeH = ImGui.CalcTextSize(displayName) / 2;
            fgDraw.AddRectFilled(pos - pNameSizeH, pos + pNameSizeH,
                ImGuiHelper.Color(0, 0, 0, 200));
            fgDraw.AddText(ImGui.GetFont(), ImGui.GetFontSize(), pos - pNameSizeH,
                ImGuiHelper.Color(255, 128, 128, 255), displayName);

        }

        private void AddNewPOIWidget()
        {
            var tgttilesInArea = Core.States.InGameStateObject.CurrentAreaInstance.TgtTilesLocations;
            ImGui.InputText(this.PluginText.Label("poi.area_name", "Area Name", "RadarPoiAreaName"), ref this.currentAreaName, 200, ImGuiInputTextFlags.ReadOnly);
            ImGui.NewLine();
            ImGui.InputInt(this.PluginText.Label("poi.max_frequency_filter", "Filter on Max POI frenquency", "RadarPoiMaxFrequencyFilter"), ref this.Settings.POIFrequencyFilter);
            ImGui.InputText(this.PluginText.Label("poi.filter_text", "Filter by text", "RadarPoiFilterText"), ref this.tmpTileFilter, 200);
            if (ImGui.InputInt(this.PluginText.Title("poi.select_by_index", "Select POI via Index", "tgtSelectorCounter"), ref this.tmpTgtSelectionCounter) &&
                this.tmpTgtSelectionCounter < tgttilesInArea.Keys.Count)
            {
                this.tmpTileName = tgttilesInArea.Keys.ElementAt(this.tmpTgtSelectionCounter);
            }

            ImGui.NewLine();
            if (ImGuiHelper.IEnumerableComboBox<string>(this.PluginText.Label("poi.path", "POI Path", "RadarPoiPath"),
                tgttilesInArea.Keys.Where(k => string.IsNullOrEmpty(this.tmpTileFilter) ||
                k.Contains(this.tmpTileFilter, StringComparison.OrdinalIgnoreCase)),
                ref this.tmpTileName))
            {
                Console.WriteLine($"POI Path selected: {this.tmpTileName}");
            }
            ImGui.InputText(this.PluginText.Label("poi.display_name", "POI Display Name", "RadarPoiDisplayName"), ref this.tmpDisplayName, 200);
            ImGui.Checkbox(this.PluginText.Label("poi.add_all_areas", "Add for all Areas", "RadarPoiAddAllAreas"), ref this.addTileForAllAreas);
            ImGui.SameLine();
            if (ImGui.Button(this.PluginText.Label("button.add_poi", "Add POI", "RadarAddPoi")))
            {
                var key = this.addTileForAllAreas ? "common" : this.currentAreaName;
                if (!string.IsNullOrEmpty(key) &&
                    !string.IsNullOrEmpty(this.tmpTileName) &&
                    !string.IsNullOrEmpty(this.tmpDisplayName))
                {
                    if (!this.Settings.ImportantTgts.ContainsKey(key))
                    {
                        this.Settings.ImportantTgts[key] = new();
                    }

                    this.Settings.ImportantTgts[key]
                        [this.tmpTileName] = this.tmpDisplayName;

