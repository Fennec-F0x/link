#pragma once

namespace {
    constexpr uintptr_t kPanelLineModeOffset = 0x61F;
    constexpr uintptr_t kPanelLineIdOffset = 0x628;
    constexpr uintptr_t kPanelPendingVecOffset = 0x630;
    constexpr uintptr_t kPanelCommittedVecOffset = 0x648;
    constexpr uintptr_t kPanelCandTableBeginOffset = 0x578;
    constexpr uintptr_t kPanelCandTableEndOffset = 0x580;
    constexpr size_t kCandEntryStride = 0x44;
    constexpr int kStatAdditionalMaps = 0x670D;
    constexpr int kStatSecondModChance = 0x670E;
    constexpr uint32_t kSecondModCoinSalt = 0x91DA3AD9u;

    std::vector<GridPoint> ReadGridVec(const PluginSDK::Context* ctx, uintptr_t vecAddr, size_t maxElems = 64) {
        std::vector<GridPoint> res;
        auto raw = ctx->Memory.ReadStdVector(vecAddr, sizeof(GridPoint), maxElems);
        size_t count = raw.size() / sizeof(GridPoint);
        const auto* ptr = reinterpret_cast<const GridPoint*>(raw.data());
        res.assign(ptr, ptr + count);
        return res;
    }

    std::string ShortModLabel(const std::string& text) {
        if (text.empty()) return {};
        if (text.rfind("Omen of ", 0) == 0) return "Omen: " + text.substr(8);
        if (ContainsIgnoreCase(text, "very rare Unique")) return "Very Rare Unique";
        if (text.rfind("Contains ", 0) == 0) return text.substr(9);
        if (ContainsIgnoreCase(text, "additional pack")) return "+Monster Packs";
        if (ContainsIgnoreCase(text, "no Cost the first time")) return "+Free Reroll";
        if (ContainsIgnoreCase(text, "additional Favour reroll")) return "+1 Reroll";
        if (ContainsIgnoreCase(text, "reduced Tribute")) return "-Reroll Cost";
        if (ContainsIgnoreCase(text, "increased Tribute")) return "+25% Tribute";
        if (ContainsIgnoreCase(text, "increased number of Favours")) return "+Favours";
        return text;
    }

    using CandTable = std::unordered_map<GridPoint, std::vector<GridPoint>, GridPointHash>;

    CandTable ReadCandidateTable(const PluginSDK::Context* ctx, uintptr_t panel) {
        CandTable map;
        uintptr_t begin = 0, end = 0;
        if (!ctx->Memory.Read(panel + kPanelCandTableBeginOffset, &begin, sizeof(begin)) ||
            !ctx->Memory.Read(panel + kPanelCandTableEndOffset, &end, sizeof(end))) return map;
        if (!begin || end <= begin) return map;

        size_t bytes = end - begin;
        if (bytes % kCandEntryStride != 0 || bytes > kCandEntryStride * 65536) return map;
        size_t n = bytes / kCandEntryStride;
        std::vector<uint8_t> buf(bytes);
        if (!ctx->Memory.Read(begin, buf.data(), bytes)) return map;

        for (size_t e = 0; e < n; ++e) {
            size_t o = e * kCandEntryStride;
            int nx = *reinterpret_cast<const int32_t*>(buf.data() + o);
            int ny = *reinterpret_cast<const int32_t*>(buf.data() + o + 4);
            std::vector<GridPoint> cands;
            for (int c = 0; c < 5; ++c) {
                size_t co = o + 8 + c * 12;
                int cx = *reinterpret_cast<const int32_t*>(buf.data() + co);
                int cy = *reinterpret_cast<const int32_t*>(buf.data() + co + 4);
                if (cx != 0 || cy != 0) cands.push_back({ cx, cy });
            }
            map[{ nx, ny }] = std::move(cands);
        }
        return map;
    }

    const RitualRow* PredictModPass(uint32_t lineId, uint32_t cc, uint32_t candIdx,
        uint32_t modCount, const std::vector<RitualRow>& pool, int grantedStat) {
        uint32_t s[4];
        TinyMt32::Seed(lineId, cc, candIdx, modCount, s);
        int64_t total = 0;
        const RitualRow* sel = nullptr;
        for (const auto& row : pool) {
            if (grantedStat != 0 && row.Stat == grantedStat) continue;
            total += row.W;
            if (TinyMt32::RandBelow(s, static_cast<uint32_t>(total)) < static_cast<uint32_t>(row.W))
                sel = &row;
        }
        return sel;
    }

    std::pair<std::string, std::string> PredictMods(
        uint32_t lineId, uint32_t cc, uint32_t candIdx,
        const std::vector<RitualRow>& pool, int secondChance) {
        const RitualRow* first = PredictModPass(lineId, cc, candIdx, 0, pool, 0);
        if (!first) return {};

        bool hasSecond = false;
        if (secondChance >= 100) hasSecond = true;
        else if (secondChance > 0) {
            uint32_t s[4];
            TinyMt32::Seed(lineId, cc, candIdx, kSecondModCoinSalt, s);
            hasSecond = TinyMt32::RandBelow(s, 100) < static_cast<uint32_t>(secondChance);
        }

        if (!hasSecond) return { first->Text,{} };
        const RitualRow* second = PredictModPass(lineId, cc, candIdx, 1, pool, first->Stat);
        return { first->Text, second ? second->Text : std::string{} };
    }

    bool RitualCanComplete(
        const CandTable& candTable,
        const std::unordered_set<GridPoint, GridPointHash>& blocked,
        GridPoint node,
        std::unordered_set<GridPoint, GridPointHash>& visited,
        int need) {
        if (need <= 0) return true;
        auto it = candTable.find(node);
        if (it == candTable.end()) return false;
        for (const auto& c : it->second) {
            if (blocked.count(c) || visited.count(c)) continue;
            visited.insert(c);
            bool ok = RitualCanComplete(candTable, blocked, c, visited, need - 1);
            visited.erase(c);
            if (ok) return true;
        }
        return false;
    }
} //namespace

void Atlas2PluginImpl::UpdateRitualLogic(
    uintptr_t panel, const std::unordered_map<GridPoint, ImVec2, GridPointHash>& centers) {
    m_ritualPredictions.clear();
    if (!panel || m_ritualPool.empty()) return;

    uint8_t lineMode = 0;
    if (!ctx()->Memory.Read(panel + kPanelLineModeOffset, &lineMode, 1) || lineMode == 0) {
        m_plannerChains.clear();
        return;
    }

    uint32_t lineId = ctx()->Atlas.GetLineSeed();
    if (lineId == 0)
        ctx()->Memory.Read(panel + kPanelLineIdOffset, &lineId, sizeof(lineId));

    auto weights = ctx()->Atlas.Weights();
    std::unordered_map<int, int> stats;
    for (const auto& w : weights) {
        if (w.value != 0) stats[w.key] = w.value;
    }

    std::vector<RitualRow> activePool;
    for (const auto& r : m_ritualPool) {
        if (r.W > 0 && (r.Cond == 0 || stats.count(r.Cond + 1)))
            activePool.push_back(r);
    }
    if (activePool.empty()) return;

    int addlMaps = stats.count(kStatAdditionalMaps) ? stats[kStatAdditionalMaps] : 0;
    int lineLen = 5 + (std::max)(0, addlMaps);
    int secondChance = stats.count(kStatSecondModChance) ? stats[kStatSecondModChance] : 0;

    auto committed = ReadGridVec(ctx(), panel + kPanelCommittedVecOffset);
    auto pending = ReadGridVec(ctx(), panel + kPanelPendingVecOffset);
    auto candTable = ReadCandidateTable(ctx(), panel);

    std::unordered_set<GridPoint, GridPointHash> blocked;
    for (const auto& nd : m_nodeCache) {
        if (nd.State == NodeState::CompletedBase) blocked.insert(nd.GridPosition);
    }

    if (m_settings.ShowRitualPrediction && committed.empty() && pending.empty() && m_ritualHoverGrid) {
        GridPoint start = *m_ritualHoverGrid;
        int maxDepth = (std::min)(16, (std::max)(0, lineLen - 1));
        std::unordered_set<GridPoint, GridPointHash> visited = { start };

        struct BfsItem { GridPoint node; std::unordered_set<GridPoint, GridPointHash> cset; int depth; };
        std::queue<BfsItem> q;
        q.push({ start,{ start }, 0 });

        while (!q.empty()) {
            BfsItem cur = q.front();
            q.pop();
            if (cur.depth >= maxDepth) continue;
            auto it = candTable.find(cur.node);
            if (it == candTable.end()) continue;

            std::vector<GridPoint> cands;
            for (const auto& c : it->second) if (!cur.cset.count(c)) cands.push_back(c);
            std::sort(cands.begin(), cands.end());

            uint32_t cc = static_cast<uint32_t>(cur.cset.size());
            for (size_t i = 0; i < cands.size(); ++i) {
                GridPoint cand = cands[i];
                if (visited.count(cand)) continue;
                if (blocked.count(cand)) { visited.insert(cand); continue; }
                auto reachSet = cur.cset; reachSet.insert(cand);
                if (!RitualCanComplete(candTable, blocked, cand, reachSet, maxDepth - cur.depth - 1)) continue;
                visited.insert(cand);
                auto modsPair = PredictMods(lineId, cc, static_cast<uint32_t>(i), activePool, secondChance);
                if (!modsPair.first.empty())
                    m_ritualPredictions[cand] = modsPair.second.empty() ? modsPair.first : (modsPair.first + "\n" + modsPair.second);
                q.push({ cand, std::move(reachSet), cur.depth + 1 });
            }
        }
    }

        if (!m_settings.ShowRitualPlanner) return;

        m_plannerLineActive = !committed.empty();
        std::vector<GridPoint> roots;
        if (m_plannerLineActive) {
            roots.push_back(committed.back());
        }
        else {
            auto sel = ReadGridVec(ctx(), panel + kPanelPendingVecOffset, (std::max)(size_t(64), m_nodeCache.size()));
            for (const auto& g : sel) if (!blocked.count(g)) roots.push_back(g);
        }
        std::sort(roots.begin(), roots.end());
        roots.erase(std::unique(roots.begin(), roots.end()), roots.end());
        m_plannerStartCount = static_cast<int>(roots.size());

        int prefixCount = m_plannerLineActive ? static_cast<int>(committed.size()) : 1;
        int maxDepth = (std::max)(0, lineLen - prefixCount);
        if (roots.empty() || maxDepth <= 0) { m_plannerChains.clear(); return; }

        std::unordered_map<GridPoint, std::string, GridPointHash> gridNames;
        for (const auto& nd : m_nodeCache) gridNames[nd.GridPosition] = nd.MapName;

        m_plannerChains.clear();
        m_plannerEnumerated = 0;
        m_plannerCapped = false;
        int perStart = (std::max)(32, 8192 / static_cast<int>(roots.size()));

        std::vector<GridPoint> path;
        std::vector<std::pair<std::string, std::string>> mods;
        std::unordered_set<GridPoint, GridPointHash> visited;
        int startEmitted = 0;

        auto emitChain = [&]() {
            if (static_cast<int>(mods.size()) < maxDepth) return;
            m_plannerEnumerated++;
            if (m_plannerChains.size() >= 8192 || startEmitted >= perStart) { m_plannerCapped = true; return; }
            startEmitted++;

            PlannerChain ch;
            for (size_t idx = prefixCount - 1; idx < path.size(); ++idx) {
                GridPoint g = path[idx];
                ch.Nodes.push_back(g);
                ch.Key += std::to_string(g.X) + "," + std::to_string(g.Y) + "|";
                if (!ch.PathLine.empty()) ch.PathLine += " > ";
                ch.PathLine += gridNames.count(g) ? gridNames[g] : "???";
            }
            for (const auto& m : mods) {
                std::string s1 = ShortModLabel(m.first);
                std::string s2 = m.second.empty() ? "" : ShortModLabel(m.second);
                ch.ShortMods.push_back(s1);
                ch.ShortMods2.push_back(s2);
                if (!ch.ModsLine.empty()) ch.ModsLine += " - ";
                ch.ModsLine += s1 + (s2.empty() ? "" : (" + " + s2));
                if (m_settings.RitualRewardWeights.count(s1)) ch.Weight += m_settings.RitualRewardWeights[s1];
                if (!s2.empty() && m_settings.RitualRewardWeights.count(s2)) ch.Weight += m_settings.RitualRewardWeights[s2];
            }
            m_plannerChains.push_back(std::move(ch));
            };

        auto dfs = [&](auto& self, GridPoint node, int depth) -> void {
            if (depth >= maxDepth || m_plannerChains.size() >= 8192 || startEmitted >= perStart) { emitChain(); return; }
            auto it = candTable.find(node);
            if (it == candTable.end() || it->second.empty()) { emitChain(); return; }
            std::vector<GridPoint> cands;
            for (const auto& c : it->second) if (!visited.count(c)) cands.push_back(c);
            std::sort(cands.begin(), cands.end());

            uint32_t cc = static_cast<uint32_t>(prefixCount + depth);
            bool any = false;
            for (size_t i = 0; i < cands.size() && m_plannerChains.size() < 8192 && startEmitted < perStart; ++i) {
                GridPoint cand = cands[i];
                if (blocked.count(cand)) continue;
                auto roll = PredictMods(lineId, cc, static_cast<uint32_t>(i), activePool, secondChance);
                if (roll.first.empty()) continue;
                any = true;
                path.push_back(cand); mods.push_back(std::move(roll)); visited.insert(cand);
                self(self, cand, depth + 1);
                visited.erase(cand); mods.pop_back(); path.pop_back();
            }
            if (!any) emitChain();
            };

        for (GridPoint root : roots) {
            path.clear(); mods.clear(); visited.clear(); startEmitted = 0;
            if (m_plannerLineActive) { path = committed; visited.insert(committed.begin(), committed.end()); }
            else { path.push_back(root); visited.insert(root); }
            dfs(dfs, root, 0);
            if (m_plannerChains.size() >= 8192) break;
        }

        std::sort(m_plannerChains.begin(), m_plannerChains.end(), [](const PlannerChain& a, const PlannerChain& b) {
            return a.Weight != b.Weight ? a.Weight > b.Weight : a.PathLine < b.PathLine;
            });
}

void Atlas2PluginImpl::DrawPlannerOverlay(
    ImDrawList* dl, const std::unordered_map<GridPoint, ImVec2, GridPointHash>& centers, float uiScale) {

    if (m_plannerSelected.empty() || m_plannerChains.empty()) return;

    static const ImVec4 palette[] = {
        { 1.f, 0.85f, 0.2f, 1.f },{ 1.f, 0.5f, 0.15f, 1.f },{ 1.f, 0.3f, 0.3f, 1.f },
        { 0.3f, 0.85f, 1.f, 1.f },{ 0.45f, 1.f, 0.45f, 1.f },{ 0.9f, 0.45f, 1.f, 1.f }
    };

    float th = (std::max)(2.f, 2.5f * uiScale);
    ImU32 pillBg = Vec4ToImU32({ 0.05f, 0.05f, 0.05f, 0.92f });

    for (const auto& c : m_plannerChains) {
        auto sIt = m_plannerSelected.find(c.Key);
        if (sIt == m_plannerSelected.end() || c.Nodes.empty()) continue;

        ImU32 col = Vec4ToImU32(palette[sIt->second % 6]);
        auto startIt = centers.find(c.Nodes[0]);
        if (startIt == centers.end()) continue;

        dl->ChannelsSetCurrent(1);
        dl->AddCircle(startIt->second, 16.f * uiScale, col, 0, th);
        ImVec2 prev = startIt->second;
        for (size_t i = 1; i < c.Nodes.size(); ++i) {
            auto pIt = centers.find(c.Nodes[i]);
            if (pIt == centers.end()) continue;
            dl->AddLine(prev, pIt->second, col, th);
            prev = pIt->second;
        }

        dl->ChannelsSetCurrent(3);
        for (size_t i = 1; i < c.Nodes.size(); ++i) {
            auto pIt = centers.find(c.Nodes[i]);
            if (pIt == centers.end()) continue;
            std::string lbl = c.ShortMods2[i - 1].empty() ? c.ShortMods[i - 1] : (c.ShortMods[i - 1] + " + " + c.ShortMods2[i - 1]);
            ImVec2 ts = ImGui::CalcTextSize(lbl.c_str());
            ImVec2 pad{ 4.f * uiScale, 2.f * uiScale };
            ImVec2 pos{ pIt->second.x - ts.x * 0.5f, pIt->second.y - ts.y - 12.f * uiScale };
            dl->AddRectFilled({ pos.x - pad.x, pos.y - pad.y }, { pos.x + ts.x + pad.x, pos.y + ts.y + pad.y }, pillBg, 3.f * uiScale);
            dl->AddText(pos, col, lbl.c_str());
        }
    }
}

void Atlas2PluginImpl::DrawPlannerWindow() {
    if (m_plannerChains.empty()) return;

    PluginSDK::InfoWindowOptions opts;
    opts.id = "AtlasRitualPlanner";
    opts.title = "Head of the King Rewards";
    opts.defaultPos = ImVec2(80, 120);
    opts.defaultSize = ImVec2(640, 420);

    PluginSDK::InfoWindow win(ctx()->Overlay, opts, &m_settings.ShowRitualPlanner);
    if (!win) return;

    if (!win.Detached()) {
        bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
        ctx()->Overlay.SetWantsOverlayInput(hovered);
    }

    ImGui::Text("Routes found: %zu (starts: %d)", m_plannerChains.size(), m_plannerStartCount);
    ImGui::Separator();

    ImGui::BeginChild("##plannerRows");
    size_t limit = (std::min)(m_plannerChains.size(), size_t(200));
    for (size_t i = 0; i < limit; ++i) {
        const auto& c = m_plannerChains[i];
        bool sel = m_plannerSelected.count(c.Key) > 0;
        std::string chkId = "##sel_" + std::to_string(i);
        if (ImGui::Checkbox(chkId.c_str(), &sel)) {
            if (sel) m_plannerSelected[c.Key] = static_cast<int>(m_plannerSelected.size());
            else m_plannerSelected.erase(c.Key);
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(c.PathLine.c_str());
        ImGui::TextColored({ 0.45f, 0.75f, 1.f, 1.f }, "%s", c.ModsLine.c_str());
        ImGui::Separator();
    }
    ImGui::EndChild();
}

