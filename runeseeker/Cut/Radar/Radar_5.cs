                    this.tmpTileName = string.Empty;
                    this.tmpDisplayName = string.Empty;
                }
            }
        }

        private void ShowPOIWidget()
        {
            if (ImGui.TreeNode(this.PluginText.Title("poi.common_all_areas", "Important Terrain POIs common for all Areas", "RadarPoiCommonAllAreas")))
            {
                if (this.Settings.ImportantTgts.ContainsKey("common"))
                {
                    foreach (var tgt in this.Settings.ImportantTgts["common"])
                    {
                        if (ImGui.SmallButton(this.PluginText.Label("button.delete", "Delete", tgt.Key)))
                        {
                            this.Settings.ImportantTgts["common"].Remove(tgt.Key);
                        }

                        ImGui.SameLine();
                        ImGui.Text(this.PluginText.F("poi.entry", "POI Path: {0}, Display: {1}", tgt.Key, tgt.Value));
                        ImGuiHelper.ToolTip(this.PluginText.T("poi.modify.tooltip", "Click me to Modify."));
                        if (ImGui.IsItemClicked())
                        {
                            this.tmpTileName = tgt.Key;
                            this.tmpDisplayName = tgt.Value;
                        }
                    }
                }

                ImGui.TreePop();
            }

            if (ImGui.TreeNode(this.PluginText.Title("poi.in_area", $"Important Terrain POIs in Area: {this.currentAreaName}", "import_time_in_area")))
            {
                if (this.Settings.ImportantTgts.ContainsKey(this.currentAreaName))
                {
                    foreach (var tgt in this.Settings.ImportantTgts[this.currentAreaName])
                    {
                        if (ImGui.SmallButton(this.PluginText.Label("button.delete", "Delete", tgt.Key)))
                        {
                            this.Settings.ImportantTgts[this.currentAreaName].Remove(tgt.Key);
                        }

                        ImGui.SameLine();
                        ImGui.Text(this.PluginText.F("poi.entry", "POI Path: {0}, Display: {1}", tgt.Key, tgt.Value));
                        ImGuiHelper.ToolTip(this.PluginText.T("poi.modify.tooltip", "Click me to Modify."));
                        if (ImGui.IsItemClicked())
                        {
                            this.tmpTileName = tgt.Key;
                            this.tmpDisplayName = tgt.Value;
                        }
                    }
                }

                ImGui.TreePop();
            }
        }

        private void CleanUpRadarPluginCaches()
        {
            this.delveChestCache.Clear();
            this.textHalfSizeCache.Clear();
            this.poiIndexHalfSizeCache.Clear();
            this.poiSnapshot.Clear();
            Interlocked.Exchange(ref this.poiPathCache, new());
            this.nextPoiRecomputeTime = 0;
            this.nextPoiFullRecomputeTime = 0;
            this.pendingPathTask = null;
            this.entityPathCache.Clear();
            this.nextEntityRecomputeTime = 0;
            this.nextEntityFullRecomputeTime = 0;
            this.pendingEntityPathTask = null;
            this.entityPathSnapshot.Clear();
            this.tileIconPathCache.Clear();
            this.tileIconPathSnapshot.Clear();
            this.RemoveMapTexture();
            this.currentAreaName = string.Empty;
            this.entityPois = new(null);
            this.observedAreaInstanceAddress = IntPtr.Zero;
            this.observedAreaHash = string.Empty;
        }

        private bool IsLocalCoopActive(Render playerRender, bool hasOtherPlayer)
        {
            if (!this.Settings.AutoDetectCoopMode)
            {
                return this.Settings.EnableCoopMode;
            }

            if (!Core.GHSettings.EnableControllerMode || !hasOtherPlayer)
            {
                return false;
            }

            var worldData = Core.States.InGameStateObject.CurrentWorldInstance;
            if (worldData == null || worldData.Address == IntPtr.Zero)
            {
                return false;
            }

            var screenPos = worldData.WorldToScreen(playerRender.WorldPosition, playerRender.TerrainHeight);
            if (screenPos == Vector2.Zero)
            {
                return false;
            }

            var screenCenter = new Vector2(
                Core.Process.WindowArea.Width / 2f,
                Core.Process.WindowArea.Height / 2f);
            return Vector2.Distance(screenPos, screenCenter) > 35f;
        }
    }
}
