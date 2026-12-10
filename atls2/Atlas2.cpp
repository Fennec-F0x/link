#ifndef PLUGIN_EXPORTS
#define PLUGIN_EXPORTS
#endif

#include <functional>
#include "plugin_sdk/PluginSDK.h"
#include "plugin_sdk/PluginUi.h"
#include "plugin_sdk/PluginInfoWindow.h"
#include "imgui/imgui.h"
#include "Atlas2Helpers.h"
#include <queue>
#include <set>

using namespace Atlas2Plugin;

class Atlas2PluginImpl : public PluginSDK::Plugin {
public:
    const char* GetName() const override { return "Atlas2"; }

    void OnEnable(bool isGameAttached) override;
    void OnDisable() override;
    void DrawSettings() override;
    void DrawUI() override;
    void SaveSettings() override;

private:
    int m_activeEditGroupIdx = 0;
    Atlas2Settings m_settings;
    std::map<uint8_t, BiomeInfo> m_biomes;
    std::map<std::string, ContentInfo> m_mapTags;
    std::map<std::string, ContentInfo> m_mapPlain;
    TextureCache m_textures;

    std::vector<NodeData> m_nodeCache;
    int m_cacheFrameCounter = 9999;
    size_t m_cachedAtlasCount = 0;

    std::unordered_map<GridPoint, std::vector<GridPoint>, GridPointHash> m_routeGraph;
    std::unordered_set<GridPoint, GridPointHash> m_accessibleNodes;
    std::unordered_map<GridPoint, GridPoint, GridPointHash> m_bfsTree;

    // Ritual state
    std::vector<RitualRow> m_ritualPool;
    std::vector<PlannerChain> m_plannerChains;
    std::map<std::string, int> m_plannerSelected;
    std::string m_plannerSig;
    int m_plannerStartCount = 0;
    bool m_plannerLineActive = false;
    int m_plannerEnumerated = 0;
    bool m_plannerCapped = false;
    std::vector<std::string> m_plannerRewardOptions;
    int m_plannerWeightsVersion = 0;
    int m_plannerChainsWeightsVersion = -1;
    std::optional<GridPoint> m_ritualHoverGrid;
    std::unordered_map<GridPoint, std::string, GridPointHash> m_ritualPredictions;
    std::string m_ritualPredSig;

    void LoadConfigs();
    void LoadBiomeMap();
    void LoadContentMap();
    void LoadRitualPool();
    void LoadUserSettings();
    void ApplyOverrides();

    void RefreshNodeCache();
    void RebuildRoutingGraph();
    std::vector<GridPoint> FindPathFromAccessible(GridPoint target) const;

    void DrawAtlasOverlay(ImDrawList* dl, float uiScale);
    void DrawNodePath(ImDrawList* dl, const std::vector<GridPoint>& path,
        const std::unordered_map<GridPoint, ImVec2, GridPointHash>& centers,
        ImU32 color, float thickness) const;
    void DrawContentBadges(ImDrawList* dl, const std::vector<ContentInfo>& infos,
        float centerX, float& nextY, float rowGap, float uiScale) const;
    void DrawContentIcons(ImDrawList* dl, const std::vector<std::string>& icons,
        float centerX, float labelTopY, float uiScale);

    void UpdateRitualLogic(uintptr_t panel, const std::unordered_map<GridPoint, ImVec2, GridPointHash>& centers);
    void DrawPlannerOverlay(ImDrawList* dl, const std::unordered_map<GridPoint, ImVec2, GridPointHash>& centers, float uiScale);
    void DrawPlannerWindow();

};

void Atlas2PluginImpl::OnEnable(bool) {
    if (!HostCompatible()) {
        ctx()->Log.Error("Atlas2: Host ABI mismatch");
        return;
    }
    if (ctx()->ImGuiContext)
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));

    m_settings.InitDefaults();
    LoadConfigs();
    LoadUserSettings();
    ApplyOverrides();
}

void Atlas2PluginImpl::OnDisable() {
    ctx()->Overlay.SetWantsOverlayInput(false);
    m_textures.Clear();
    m_nodeCache.clear();
}

void Atlas2PluginImpl::LoadConfigs() {
    LoadBiomeMap();
    LoadContentMap();
    LoadRitualPool();
}

void Atlas2PluginImpl::LoadBiomeMap() {
    m_biomes.clear();
    auto raw = ReadTextFileUtf8(DirectoryPath() / "json" / "biome.json");
    auto root = MiniJson::Parse(raw);
    if (root.type != JsonVal::Obj) return;
    for (const auto& [k, v] : root.o) {
        int id = std::atoi(k.c_str());
        if (id < 0 || id > 255 || v.type != JsonVal::Obj) continue;
        BiomeInfo info;
        info.Label = v.StrOr("Label");
        info.BorderColor = ParseJsonColor(v.Get("BorderColor"), { 1.f, 1.f, 1.f, 1.f });
        info.Show = v.BoolOr("Show", true);
        m_biomes[static_cast<uint8_t>(id)] = std::move(info);
    }
}

void Atlas2PluginImpl::LoadContentMap() {
    m_mapTags.clear();
    m_mapPlain.clear();
    auto raw = ReadTextFileUtf8(DirectoryPath() / "json" / "content.json");
    auto root = MiniJson::Parse(raw);
    if (root.type != JsonVal::Obj) return;
    for (const auto& [k, v] : root.o) {
        if (v.type != JsonVal::Obj) continue;
        ContentInfo info;
        info.Label = v.StrOr("Label");
        info.Abbrev = v.StrOr("Abbrev");
        info.BackgroundColor = ParseJsonColor(v.Get("BackgroundColor"), { 0.f, 0.f, 0.f, 0.85f });
        info.FontColor = ParseJsonColor(v.Get("FontColor"), { 1.f, 1.f, 1.f, 1.f });
        info.IsFlag = v.BoolOr("IsFlag", false);
        info.Show = v.BoolOr("Show", true);
        bool allAlpha = !k.empty() && std::all_of(k.begin(), k.end(), [](unsigned char c) { return std::isalpha(c); });
        if (allAlpha) m_mapTags[k] = std::move(info);
        else m_mapPlain[k] = std::move(info);
    }
}

void Atlas2PluginImpl::LoadRitualPool() {
    m_ritualPool.clear();
    auto raw = ReadTextFileUtf8(DirectoryPath() / "json" / "ritualmods.json");
    auto root = MiniJson::Parse(raw);
    const JsonVal* rows = root.Get("rows");
    if (!rows || rows->type != JsonVal::Arr) return;
    for (const auto& r : rows->a) {
        if (r.type != JsonVal::Obj) continue;
        RitualRow row;
        row.Row = r.IntOr("row");
        row.W = r.IntOr("w");
        row.Cond = r.IntOr("cond");
        row.Stat = r.IntOr("stat");
        row.Text = r.StrOr("text");
        m_ritualPool.push_back(std::move(row));
    }
}

void Atlas2PluginImpl::ApplyOverrides() {
    for (auto& [id, ov] : m_settings.BiomeOverrides) {
        auto it = m_biomes.find(id);
        if (it == m_biomes.end()) continue;
        if (ov.BorderColor) it->second.BorderColor = *ov.BorderColor;
        if (ov.Show) it->second.Show = *ov.Show;
    }
}

void Atlas2PluginImpl::SaveSettings() {
    auto p = DirectoryPath() / "config" / "settings.json";
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary);
    if (!out.is_open()) return;

    auto esc = [](const std::string& s) {
        std::string r;
        for (char c : s) {
            if (c == '"') r += "\\\"";
            else if (c == '\\') r += "\\\\";
            else r.push_back(c);
        }
        return r;
        };

    out << "{\n";
    out << "  \"HideCompletedMaps\": " << (m_settings.HideCompletedMaps ? "true" : "false") << ",\n";
    out << "  \"HideNotAccessibleMaps\": " << (m_settings.HideNotAccessibleMaps ? "true" : "false") << ",\n";
    out << "  \"ShowMapBadges\": " << (m_settings.ShowMapBadges ? "true" : "false") << ",\n";
    out << "  \"ShowMapCounts\": " << (m_settings.ShowMapCounts ? "true" : "false") << ",\n";
    out << "  \"ShowContent\": " << (m_settings.ShowContent ? "true" : "false") << ",\n";
    out << "  \"ShowContentIcons\": " << (m_settings.ShowContentIcons ? "true" : "false") << ",\n";
    out << "  \"ContentIconSize\": " << m_settings.ContentIconSize << ",\n";
    out << "  \"ShowBiomeBorder\": " << (m_settings.ShowBiomeBorder ? "true" : "false") << ",\n";
    out << "  \"BiomeBorderThickness\": " << m_settings.BiomeBorderThickness << ",\n";
    out << "  \"PathLineThickness\": " << m_settings.PathLineThickness << ",\n";
    out << "  \"ShowAtlasGraph\": " << (m_settings.ShowAtlasGraph ? "true" : "false") << ",\n";
    out << "  \"FilterGraphWithMaps\": " << (m_settings.FilterGraphWithMaps ? "true" : "false") << ",\n";
    out << "  \"ShowRitualPrediction\": " << (m_settings.ShowRitualPrediction ? "true" : "false") << ",\n";
    out << "  \"ShowRitualPlanner\": " << (m_settings.ShowRitualPlanner ? "true" : "false") << ",\n";
    out << "  \"ScaleMultiplier\": " << m_settings.ScaleMultiplier << ",\n";
    out << "  \"AnchorNudgeX\": " << m_settings.AnchorNudge.x << ",\n";
    out << "  \"AnchorNudgeY\": " << m_settings.AnchorNudge.y << ",\n";
    out << "  \"SearchQuery\": \"" << esc(m_settings.SearchQuery) << "\",\n";
    out << "  \"RitualRewardFilter\": \"" << esc(m_settings.RitualRewardFilter) << "\",\n";

    out << "  \"BiomeOverrides\": {\n";
    size_t bi = 0;
    for (const auto& [id, ov] : m_settings.BiomeOverrides) {
        out << "    \"" << static_cast<int>(id) << "\": { \"Show\": " << (ov.Show.value_or(true) ? "true" : "false");
        if (ov.BorderColor) {
            const auto& c = *ov.BorderColor;
            out << ", \"BorderColor\": [" << c.x << ", " << c.y << ", " << c.z << ", " << c.w << "]";
        }
        out << " }" << (++bi < m_settings.BiomeOverrides.size() ? "," : "") << "\n";
    }
    out << "  },\n";

    out << "  \"RitualRewardWeights\": {\n";
    size_t wi = 0;
    for (const auto& [k, v] : m_settings.RitualRewardWeights) {
        out << "    \"" << esc(k) << "\": " << v << (++wi < m_settings.RitualRewardWeights.size() ? "," : "") << "\n";
    }
    out << "  },\n";

    out << "  \"MapGroups\": [\n";
    for (size_t gi = 0; gi < m_settings.MapGroups.size(); ++gi) {
        const auto& g = m_settings.MapGroups[gi];
        out << "    {\n";
        out << "      \"Name\": \"" << esc(g.Name) << "\",\n";
        out << "      \"BuiltInKey\": \"" << esc(g.BuiltInKey) << "\",\n";
        out << "      \"Enabled\": " << (g.Enabled ? "true" : "false") << ",\n";
        out << "      \"DrawPath\": " << (g.DrawPath ? "true" : "false") << ",\n";
        out << "      \"MaxHops\": " << g.MaxHops << ",\n";
        out << "      \"BackgroundColor\": [" << g.BackgroundColor.x << ", " << g.BackgroundColor.y << ", " << g.BackgroundColor.z << ", " << g.BackgroundColor.w << "],\n";
        out << "      \"FontColor\": [" << g.FontColor.x << ", " << g.FontColor.y << ", " << g.FontColor.z << ", " << g.FontColor.w << "],\n";
        out << "      \"Maps\": [";
        for (size_t mi = 0; mi < g.Maps.size(); ++mi) {
            out << "\"" << esc(g.Maps[mi]) << "\"" << (mi + 1 < g.Maps.size() ? ", " : "");
        }
        out << "]\n";
        out << "    }" << (gi + 1 < m_settings.MapGroups.size() ? "," : "") << "\n";
    }
    out << "  ]\n";
    out << "}\n";
}


void Atlas2PluginImpl::LoadUserSettings() {
    auto p = DirectoryPath() / "config" / "settings.json";
    auto raw = ReadTextFileUtf8(p);
    auto root = MiniJson::Parse(raw);
    if (root.type != JsonVal::Obj) return;

    m_settings.HideCompletedMaps = root.BoolOr("HideCompletedMaps", m_settings.HideCompletedMaps);
    m_settings.HideNotAccessibleMaps = root.BoolOr("HideNotAccessibleMaps", m_settings.HideNotAccessibleMaps);
    m_settings.ShowMapBadges = root.BoolOr("ShowMapBadges", m_settings.ShowMapBadges);
    m_settings.ShowMapCounts = root.BoolOr("ShowMapCounts", m_settings.ShowMapCounts);
    m_settings.ShowContent = root.BoolOr("ShowContent", m_settings.ShowContent);
    m_settings.ShowContentIcons = root.BoolOr("ShowContentIcons", m_settings.ShowContentIcons);
    m_settings.ContentIconSize = static_cast<float>(root.NumOr("ContentIconSize", m_settings.ContentIconSize));
    m_settings.ShowBiomeBorder = root.BoolOr("ShowBiomeBorder", m_settings.ShowBiomeBorder);
    m_settings.BiomeBorderThickness = static_cast<float>(root.NumOr("BiomeBorderThickness", m_settings.BiomeBorderThickness));
    m_settings.PathLineThickness = static_cast<float>(root.NumOr("PathLineThickness", m_settings.PathLineThickness));
    m_settings.ShowAtlasGraph = root.BoolOr("ShowAtlasGraph", m_settings.ShowAtlasGraph);
    m_settings.FilterGraphWithMaps = root.BoolOr("FilterGraphWithMaps", m_settings.FilterGraphWithMaps);
    m_settings.ShowRitualPrediction = root.BoolOr("ShowRitualPrediction", m_settings.ShowRitualPrediction);
    m_settings.ShowRitualPlanner = root.BoolOr("ShowRitualPlanner", m_settings.ShowRitualPlanner);
    m_settings.ScaleMultiplier = static_cast<float>(root.NumOr("ScaleMultiplier", m_settings.ScaleMultiplier));
    m_settings.AnchorNudge.x = static_cast<float>(root.NumOr("AnchorNudgeX", m_settings.AnchorNudge.x));
    m_settings.AnchorNudge.y = static_cast<float>(root.NumOr("AnchorNudgeY", m_settings.AnchorNudge.y));

    std::string sq = root.StrOr("SearchQuery");
    strncpy_s(m_settings.SearchQuery, sq.c_str(), sizeof(m_settings.SearchQuery) - 1);
    m_settings.RitualRewardFilter = root.StrOr("RitualRewardFilter", m_settings.RitualRewardFilter);

    const JsonVal* bo = root.Get("BiomeOverrides");
    if (bo && bo->type == JsonVal::Obj) {
        m_settings.BiomeOverrides.clear();
        for (const auto& [k, v] : bo->o) {
            int id = std::atoi(k.c_str());
            if (id < 0 || id > 255 || v.type != JsonVal::Obj) continue;
            auto& ov = m_settings.BiomeOverrides[static_cast<uint8_t>(id)];
            if (v.Get("Show")) ov.Show = v.BoolOr("Show", true);
            if (const JsonVal* bc = v.Get("BorderColor")) ov.BorderColor = ParseJsonColor(bc, { 1.f, 1.f, 1.f, 1.f });
            m_settings.BiomeOverrides[static_cast<uint8_t>(id)] = std::move(ov);
        }
    }

    const JsonVal* rw = root.Get("RitualRewardWeights");
    if (rw && rw->type == JsonVal::Obj) {
        m_settings.RitualRewardWeights.clear();
        for (const auto& [k, v] : rw->o) {
            if (v.type == JsonVal::Num) m_settings.RitualRewardWeights[k] = static_cast<int>(v.n);
        }
    }

    const JsonVal* mg = root.Get("MapGroups");
    if (mg && mg->type == JsonVal::Arr && !mg->a.empty()) {
        m_settings.MapGroups.clear();
        for (const auto& item : mg->a) {
            if (item.type != JsonVal::Obj) continue;
            MapGroupSettings g;
            g.Name = item.StrOr("Name");
            g.BuiltInKey = item.StrOr("BuiltInKey");
            g.Enabled = item.BoolOr("Enabled", true);
            g.DrawPath = item.BoolOr("DrawPath", false);
            g.MaxHops = item.IntOr("MaxHops", 15);
            g.BackgroundColor = ParseJsonColor(item.Get("BackgroundColor"), { 0.f, 0.f, 0.f, 0.85f });
            g.FontColor = ParseJsonColor(item.Get("FontColor"), { 1.f, 1.f, 1.f, 1.f });
            if (const JsonVal* mapsArr = item.Get("Maps"); mapsArr && mapsArr->type == JsonVal::Arr) {
                for (const auto& m : mapsArr->a) {
                    if (m.type == JsonVal::Str && !m.s.empty()) g.Maps.push_back(m.s);
                }
            }
            m_settings.MapGroups.push_back(std::move(g));
        }
    }
}

void Atlas2PluginImpl::RefreshNodeCache() {
    m_nodeCache.clear();
    auto nodes = ctx()->Atlas.Nodes(PSDK_ATLAS_NODE_RECORD | PSDK_ATLAS_NODE_UISTATE);
    auto conns = ctx()->Atlas.Connections();

    std::unordered_map<GridPoint, std::vector<GridPoint>, GridPointHash> adj;
    for (const auto& c : conns) {
        GridPoint src{ c.x, c.y };
        for (const auto& nb : c.neighbors) {
            GridPoint dst{ nb.first, nb.second };
            adj[src].push_back(dst);
            adj[dst].push_back(src);
        }
    }


    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        NodeData nd;
        nd.ExtraAddress = n.extraAddress;
        nd.Index = static_cast<int>(i);
        nd.Address = n.uiAddress;
        nd.GridPosition = { n.gridX, n.gridY };
        nd.MapName = NormalizeName(ctx()->Atlas.GetNodeName(n.uiAddress));
        nd.BiomeId = static_cast<uint8_t>(n.biome);
        nd.State = static_cast<NodeState>(n.mapState);
        nd.Flags = n.flags;
        nd.Marker = n.marker;


        auto it = adj.find(nd.GridPosition);
        if (it != adj.end()) nd.ConnectedGridPositions = it->second;

        if (n.marker != 0) {
            std::string mStr = std::to_string(n.marker);
            nd.RawContents.push_back(mStr);
            nd.ContentDisplay.push_back(mStr);
            nd.ContentDisplayAll.push_back(mStr);
        }

        nd.Drawable = !nd.MapName.empty() || !nd.ConnectedGridPositions.empty();
        if (nd.MapName.empty() && nd.Drawable)
            nd.MapName = "Unknown Map [" + std::to_string(i) + "]";

        m_nodeCache.push_back(std::move(nd));
    }

    static bool loggedOnce = false;
    if (!loggedOnce && !nodes.empty()) {
        for (const auto& n0 : nodes) {
            std::string nodeName = ctx()->Atlas.GetNodeName(n0.uiAddress);
            if (!nodeName.empty()) {
                loggedOnce = true;
                ctx()->Log.Info(("Atlas2 sample: name=" + nodeName +
                    " biome=" + std::to_string(n0.biome) +
                    " state=" + std::to_string(n0.mapState) +
                    " flags=" + std::to_string(n0.flags) +
                    " marker=" + std::to_string(n0.marker)).c_str());
                break;
            }
        }
    }



    m_cachedAtlasCount = nodes.size();
    RebuildRoutingGraph();
}


void Atlas2PluginImpl::RebuildRoutingGraph() {
    m_routeGraph.clear();
    m_accessibleNodes.clear();
    m_bfsTree.clear();

    for (const auto& nd : m_nodeCache) {
        m_routeGraph[nd.GridPosition] = nd.ConnectedGridPositions;
        int st = static_cast<int>(nd.State);
        bool completed = (st == 4) || ((nd.Flags & 0x10u) != 0 && nd.Marker != 0);
        bool accessible = !completed && (st == 2 || st == 17);
        if (accessible) {
            m_accessibleNodes.insert(nd.GridPosition);
        }
    }



    std::unordered_set<GridPoint, GridPointHash> visited;
    std::queue<GridPoint> q;

    for (const auto& s : m_accessibleNodes) {
        if (m_routeGraph.count(s) && visited.insert(s).second) {
            q.push(s);
        }
    }

    while (!q.empty()) {
        GridPoint cur = q.front();
        q.pop();
        auto it = m_routeGraph.find(cur);
        if (it == m_routeGraph.end()) continue;
        for (const auto& nb : it->second) {
            if (visited.insert(nb).second) {
                m_bfsTree[nb] = cur;
                q.push(nb);
            }
        }
    }
}

std::vector<GridPoint> Atlas2PluginImpl::FindPathFromAccessible(GridPoint target) const {
    if (m_accessibleNodes.count(target)) return { target };
    auto it = m_bfsTree.find(target);
    if (it == m_bfsTree.end()) return {};

    std::vector<GridPoint> path = { target };
    GridPoint cur = target;
    while (true) {
        auto pIt = m_bfsTree.find(cur);
        if (pIt == m_bfsTree.end()) break;
        cur = pIt->second;
        path.push_back(cur);
    }
    std::reverse(path.begin(), path.end());
    return path;
}

void Atlas2PluginImpl::DrawNodePath(
    ImDrawList* dl, const std::vector<GridPoint>& path,
    const std::unordered_map<GridPoint, ImVec2, GridPointHash>& centers,
    ImU32 color, float thickness) const {
    std::optional<ImVec2> prev;
    for (const auto& g : path) {
        auto it = centers.find(g);
        if (it == centers.end()) { prev.reset(); continue; }
        if (prev) dl->AddLine(*prev, it->second, color, thickness);
        prev = it->second;
    }
    for (const auto& g : path) {
        auto it = centers.find(g);
        if (it != centers.end()) dl->AddCircleFilled(it->second, thickness * 0.9f, color);
    }
}

void Atlas2PluginImpl::DrawContentBadges(
    ImDrawList* dl, const std::vector<ContentInfo>& infos,
    float centerX, float& nextY, float rowGap, float uiScale) const {
    if (infos.empty()) return;
    float fixedH = 18.f * uiScale;
    float pad = 6.f * uiScale;
    const float fontSize = ImGui::GetFontSize() * uiScale;

    std::vector<float> widths;
    float totalW = 0.f;
    for (const auto& info : infos) {
        std::string ab = info.Abbrev.empty() ? (info.Label.empty() ? "?" : info.Label.substr(0, 1)) : info.Abbrev;
        float w = (std::max)(fixedH, ImGui::CalcTextSize(ab.c_str()).x * uiScale + pad);
        widths.push_back(w);
        totalW += w;
    }

    ImVec2 basePos{ centerX - totalW * 0.5f, nextY };
    for (size_t i = 0; i < infos.size(); ++i) {
        const auto& info = infos[i];
        std::string ab = info.Abbrev.empty() ? (info.Label.empty() ? "?" : info.Label.substr(0, 1)) : info.Abbrev;
        ImVec2 boxSize{ widths[i], fixedH };
        dl->AddRectFilled(basePos, { basePos.x + boxSize.x, basePos.y + boxSize.y }, Vec4ToImU32(info.BackgroundColor));
        ImVec2 ts = { ImGui::CalcTextSize(ab.c_str()).x * uiScale, fontSize };
        ImVec2 tp{ basePos.x + (boxSize.x - ts.x) * 0.5f, basePos.y + (boxSize.y - ts.y) * 0.5f };
        dl->AddText(nullptr, fontSize, tp, Vec4ToImU32(info.FontColor), ab.c_str());
        basePos.x += boxSize.x;
    }
    nextY += fixedH + rowGap;
}

void Atlas2PluginImpl::DrawContentIcons(
    ImDrawList* dl, const std::vector<std::string>& icons,
    float centerX, float labelTopY, float uiScale) {
    auto* dev = static_cast<ID3D11Device*>(ctx()->D3DDevice);
    if (!dev || icons.empty()) return;

    struct DrawItem { ImTextureID tex; float w; };
    std::vector<DrawItem> items;
    float h = (std::max)(8.f, m_settings.ContentIconSize * uiScale);

    for (const auto& name : icons) {
        TextureEntry te;
        if (m_textures.GetOrLoad(dev, DirectoryPath() / "icons" / (name + ".png"), te)) {
            float w = h * static_cast<float>(te.Width) / (std::max)(1, te.Height);
            items.push_back({ reinterpret_cast<ImTextureID>(te.Srv), w });
        }
    }
    if (items.empty()) return;

    float gap = 4.f * uiScale;
    float totalW = gap * (items.size() - 1);
    for (const auto& it : items) totalW += it.w;

    float x = centerX - totalW * 0.5f;
    float y = labelTopY - h - (4.f * uiScale);
    for (const auto& it : items) {
        dl->AddImage(it.tex, { x, y }, { x + it.w, y + h });
        x += it.w + gap;
    }
}

void Atlas2PluginImpl::DrawUI() {
    auto snap = ctx()->Game.GetSnapshot();
    if (snap.State != PluginSDK::GameState::InGame || !snap.GameWindowForeground) return;

    if (!ctx()->Game.IsInGame()) return;
    uintptr_t panel = ctx()->Atlas.GetPanel();
    if (!panel || !ctx()->Ui.IsVisible(panel)) {
        m_cacheFrameCounter = 9999;
        return;
    }

    if (ctx()->ImGuiContext)
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));

    /*

    uintptr_t panel = ctx()->Atlas.GetPanel();
    if (!panel || !ctx()->Ui.IsVisible(panel)) {
        m_cacheFrameCounter = 9999;
        return;
    }
    */
    float px = 0.f, py = 0.f, pw = 0.f, ph = 0.f;
    if (!ctx()->Ui.ComputeScreenRect(panel, px, py, pw, ph) || pw < 200.f || ph < 200.f) {
        m_cacheFrameCounter = 9999;
        return;
    }

    if (++m_cacheFrameCounter >= 45 || m_nodeCache.empty()) {
        RefreshNodeCache();
        m_cacheFrameCounter = 0;
    }
    if (m_nodeCache.empty()) return;

    auto sz = ctx()->Game.GetScreenSize();
    float resScale = (std::min)(sz.Width / (std::max)(1.f, m_settings.BaseWidth),
        sz.Height / (std::max)(1.f, m_settings.BaseHeight));
    float uiScale = std::clamp(m_settings.ScaleMultiplier * resScale, 0.5f, 4.0f);

    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));
    ImGui::SetNextWindowSize(ImVec2(sz.Width, sz.Height));
    constexpr ImGuiWindowFlags kCanvasFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (ImGui::Begin("##Atlas2OverlayCanvas", nullptr, kCanvasFlags)) {
        DrawAtlasOverlay(ImGui::GetWindowDrawList(), uiScale);
    }
    ImGui::End();

}



void Atlas2PluginImpl::DrawAtlasOverlay(ImDrawList* dl, float uiScale) {
    std::unordered_map<GridPoint, ImVec2, GridPointHash> centers;
    centers.reserve(256);
    ImVec2 mouse = ImGui::GetMousePos();
    auto screenSz = ctx()->Game.GetScreenSize();
    m_ritualHoverGrid.reset();

    static ImVec2 prevAnchorScreen{ 0.f, 0.f };
    static GridPoint prevAnchorGrid{ 0, 0 };
    static bool hasPrevAnchor = false;
    bool inspectKey = (GetAsyncKeyState(VK_F9) & 1) != 0;

    std::vector<uintptr_t> addrs;
    std::vector<size_t> nodeIndices;
    addrs.reserve(m_nodeCache.size());
    nodeIndices.reserve(m_nodeCache.size());

    for (size_t i = 0; i < m_nodeCache.size(); ++i) {
        if (m_nodeCache[i].Address) {
            addrs.push_back(m_nodeCache[i].Address);
            nodeIndices.push_back(i);
        }
    }

    auto rects = ctx()->Ui.ComputeScreenRects(addrs);

    // Проверка резкого перелёта камеры к персонажу
    if (hasPrevAnchor) {
        for (size_t i = 0; i < rects.size(); ++i) {
            const auto& nd = m_nodeCache[nodeIndices[i]];
            if (nd.GridPosition == prevAnchorGrid) {
                const auto& r = rects[i];
                if (r.ok && r.w > 1.f) {
                    float dx = (r.x + r.w * 0.5f) - prevAnchorScreen.x;
                    float dy = (r.y + r.h * 0.5f) - prevAnchorScreen.y;
                    if (dx * dx + dy * dy > 180.f * 180.f) {
                        hasPrevAnchor = false;
                        return;
                    }
                }
                break;
            }
        }
    }

    hasPrevAnchor = false;
    for (size_t i = 0; i < rects.size(); ++i) {
        const auto& r = rects[i];
        if (!r.ok || r.w <= 1.f || r.h <= 1.f) continue;

        float sx = r.x + r.w * 0.5f;
        float sy = r.y + r.h * 0.5f;
        if (sx < -500.f || sx > screenSz.Width + 500.f ||
            sy < -500.f || sy > screenSz.Height + 500.f) continue;

        const auto& nd = m_nodeCache[nodeIndices[i]];
        centers[nd.GridPosition] = { sx, sy };

        if (!hasPrevAnchor && sx >= 0.f && sx <= screenSz.Width && sy >= 0.f && sy <= screenSz.Height) {
            prevAnchorGrid = nd.GridPosition;
            prevAnchorScreen = { sx, sy };
            hasPrevAnchor = true;
        }

        float distSq = (mouse.x - sx) * (mouse.x - sx) + (mouse.y - sy) * (mouse.y - sy);
        if (distSq <= 45.f * 45.f) {
            m_ritualHoverGrid = nd.GridPosition;

            static bool wasLmbDown = false;
            bool lmbDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
            bool ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrlDown && lmbDown && !wasLmbDown) {
                if (m_activeEditGroupIdx >= 0 && m_activeEditGroupIdx < static_cast<int>(m_settings.MapGroups.size())) {
                    auto& grp = m_settings.MapGroups[m_activeEditGroupIdx];
                    if (grp.BuiltInKey.empty() && !nd.MapName.empty()) {
                        auto it = std::find_if(grp.Maps.begin(), grp.Maps.end(), [&](const std::string& m) {
                            return EqualsIgnoreCase(m, nd.MapName);
                            });
                        if (it != grp.Maps.end()) grp.Maps.erase(it);
                        else grp.Maps.push_back(nd.MapName);
                        SaveSettings();
                    }
                }
            }
            wasLmbDown = lmbDown;


            if (inspectKey) {
                inspectKey = false;
                std::string dump = "F9 INSPECT: name=" + nd.MapName + " st=" + std::to_string((int)nd.State);
                for (uintptr_t ch : ctx()->Ui.GetChildren(nd.Address)) {
                    if (ctx()->Ui.GetControlName(ch) == "content_stack_layout") {
                        auto icons = ctx()->Ui.GetChildren(ch);
                        for (size_t ii = 0; ii < icons.size(); ++ii) {
                            for (int off = 0x140; off <= 0x380; off += 8) {
                                uintptr_t ptr = 0;
                                if (!ctx()->Memory.Read(icons[ii] + off, &ptr, 8) || ptr < 0x10000) continue;
                                auto ws = ctx()->Memory.ReadWString(ptr);
                                if (ws.size() > 4 && ws.size() < 160 && ws.find(L'/') != std::wstring::npos) {
                                    std::string s(ws.begin(), ws.end());
                                    dump += " | i" + std::to_string(ii) + "[0x" + std::to_string(off) + "]=" + s;
                                }
                            }
                        }
                    }
                }
                ctx()->Log.Info(dump.c_str());
            }

        }
    }
 
    if (centers.empty()) return;




    const float fontSize = ImGui::GetFontSize() * uiScale;


    std::string searchQ = NormalizeName(m_settings.SearchQuery);
    bool doSearch = !searchQ.empty();
    std::vector<std::string> searchTerms;


    if (doSearch) {
        std::stringstream ss(searchQ);
        std::string item;
        while (std::getline(ss, item, ',')) {
            std::string trimmed = NormalizeName(item);
            if (!trimmed.empty()) searchTerms.push_back(trimmed);
        }
    }


    std::unordered_set<GridPoint, GridPointHash> graphVisible;
    if (m_settings.ShowAtlasGraph && m_settings.FilterGraphWithMaps) {
        for (const auto& nd : m_nodeCache) {
            if (!centers.count(nd.GridPosition) || nd.MapName.empty()) continue;
            bool ok = !doSearch;
            for (const auto& t : searchTerms) if (ContainsIgnoreCase(nd.MapName, t)) { ok = true; break; }
            if (!ok) continue;
            int st = static_cast<int>(nd.State);
            bool comp = (st == 4) || ((nd.Flags & 0x10u) != 0 && nd.Marker != 0);
            bool acc = !comp && (st == 2 || st == 17);
            if ((m_settings.HideCompletedMaps && comp) || (m_settings.HideNotAccessibleMaps && !comp && !acc)) continue;
            graphVisible.insert(nd.GridPosition);
        }
    }


    if (m_settings.ShowAtlasGraph) {
        float th = (std::max)(1.f, uiScale * 2.5f);
        ImU32 graphCol = Vec4ToImU32(m_settings.AtlasGraphLineColor);
        ImVec2 off{ m_settings.AtlasGraphOffsetX * uiScale, m_settings.AtlasGraphOffsetY * uiScale };

        for (const auto& nd : m_nodeCache) {
            if (m_settings.FilterGraphWithMaps && !graphVisible.count(nd.GridPosition)) continue;
            auto itA = centers.find(nd.GridPosition);
            if (itA == centers.end()) continue;
            ImVec2 sa{ itA->second.x + off.x, itA->second.y + off.y };
            for (const auto& dst : nd.ConnectedGridPositions) {
                if (!(nd.GridPosition < dst)) continue;
                if (m_settings.FilterGraphWithMaps && !graphVisible.count(dst)) continue;
                auto itB = centers.find(dst);
                if (itB != centers.end())
                    dl->AddLine(sa, { itB->second.x + off.x, itB->second.y + off.y }, graphCol, th);
            }
        }
    }


    for (const auto& nd : m_nodeCache) {
        auto cIt = centers.find(nd.GridPosition);
        if (cIt == centers.end()) continue;
        if (nd.MapName.empty()) continue;

        bool matchesSearch = !doSearch;
        if (doSearch) {
            for (const auto& term : searchTerms) {
                if (ContainsIgnoreCase(nd.MapName, term)) { matchesSearch = true; break; }
                for (const auto& c : nd.ContentDisplay) {
                    if (ContainsIgnoreCase(c, term)) { matchesSearch = true; break; }
                }
                if (matchesSearch) break;
            }
        }
        if (!matchesSearch) continue;

        int st = static_cast<int>(nd.State);
        bool completed = (st == 4) || ((nd.Flags & 0x10u) != 0 && nd.Marker != 0);
        bool accessible = !completed && (st == 2 || st == 17);
        bool notAccessible = !completed && !accessible;




        const MapGroupSettings* matchedGroup = nullptr;
        for (const auto& grp : m_settings.MapGroups) {
            if (!grp.Enabled) continue;
            bool hit = false;
            if (grp.BuiltInKey == "search" && doSearch && matchesSearch) hit = true;
            else if (grp.BuiltInKey == "corrupted_nexus") {
                for (const auto& c : nd.ContentDisplay) if (ContainsIgnoreCase(c, "Corruption")) hit = true;
            }
            else if (grp.BuiltInKey == "grand_mirror") {
                for (const auto& c : nd.ContentDisplay) if (ContainsIgnoreCase(c, "Mirror")) hit = true;
            }
            for (const auto& m : grp.Maps) {
                if (EqualsIgnoreCase(m, nd.MapName)) hit = true;
            }
            if (hit) { matchedGroup = &grp; break; }
        }

        bool routeTarget = (matchedGroup && matchedGroup->DrawPath && !completed);
        if (m_settings.HideCompletedMaps && completed) continue;
        if (m_settings.HideNotAccessibleMaps && notAccessible && !routeTarget) continue;

        ImVec2 nodeCenter = cIt->second;

        if (routeTarget) {
            auto path = FindPathFromAccessible(nd.GridPosition);
            int hops = static_cast<int>(path.size()) - 1;
            if (!path.empty() && hops <= matchedGroup->MaxHops) {
                ImU32 col = Vec4ToImU32(MostColorfulColor(matchedGroup->FontColor, matchedGroup->BackgroundColor));
                float th = (std::max)(1.f, uiScale * m_settings.PathLineThickness);
                DrawNodePath(dl, path, centers, col, th);
            }
        }

        ImVec2 ts = { ImGui::CalcTextSize(nd.MapName.c_str()).x * uiScale, fontSize };
        ImVec2 drawPos{ nodeCenter.x - ts.x * 0.5f + m_settings.AnchorNudge.x,
                        nodeCenter.y - ts.y * 0.5f + m_settings.AnchorNudge.y };
        ImVec2 pad{ 5.f * uiScale, 2.f * uiScale };
        ImVec2 bgMin{ drawPos.x - pad.x, drawPos.y - pad.y };
        ImVec2 bgMax{ drawPos.x + ts.x + pad.x, drawPos.y + ts.y + pad.y };

        ImVec4 bgCol = matchedGroup ? matchedGroup->BackgroundColor : m_settings.DefaultBackgroundColor;
        ImVec4 fgCol = matchedGroup ? matchedGroup->FontColor : m_settings.DefaultFontColor;
        if (completed) bgCol.w *= 0.4f;

        float rounding = 3.f * uiScale;

        auto bIt = m_biomes.find(nd.BiomeId);
        if (m_settings.ShowBiomeBorder && bIt != m_biomes.end() && bIt->second.Show) {
            ImVec4 bc = bIt->second.BorderColor;
            if (completed) bc.w *= 0.4f;
            float bTh = (std::max)(1.f, uiScale * m_settings.BiomeBorderThickness);
            dl->AddRect(bgMin, bgMax, Vec4ToImU32(bc), rounding, ImDrawFlags_RoundCornersAll, bTh);
        }

        dl->AddRectFilled(bgMin, bgMax, Vec4ToImU32(bgCol), rounding);
        dl->AddText(nullptr, fontSize, drawPos, Vec4ToImU32(fgCol), nd.MapName.c_str());

    } // конец цикла по nodeCache


    uintptr_t panel = ctx()->Atlas.GetPanel();
    UpdateRitualLogic(panel, centers);

    if (!m_ritualPredictions.empty()) {
        ImU32 predCol = Vec4ToImU32({ 0.25f, 1.f, 0.35f, 1.f });
        for (const auto& [gp, txt] : m_ritualPredictions) {
            auto cIt = centers.find(gp);
            if (cIt == centers.end()) continue;
            ImVec2 ts = { ImGui::CalcTextSize(txt.c_str()).x * uiScale, fontSize };
            dl->AddText(nullptr, fontSize, { cIt->second.x - ts.x * 0.5f, cIt->second.y - ts.y - 18.f * uiScale }, predCol, txt.c_str());
        }
    }

    if (m_settings.ShowRitualPlanner) {
        DrawPlannerOverlay(dl, centers, uiScale);
    }


    if (m_settings.ShowRitualPlanner) {
        DrawPlannerWindow();
    }
}

void Atlas2PluginImpl::DrawSettings() {
    if (ctx()->ImGuiContext)
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));

    using namespace PluginUi;

    BeginCard("##search");
    Heading(nullptr, "Search & Routing", "Filter maps by name or content.");
    ImGui::InputTextWithHint("##searchQuery", "Map names separated by comma...", m_settings.SearchQuery, sizeof(m_settings.SearchQuery));
    ImGui::SameLine();
    if (SubtleButton("Clear")) m_settings.SearchQuery[0] = '\0';
    ImGui::SliderFloat("Path Thickness", &m_settings.PathLineThickness, 1.f, 8.f, "%.1f");
    EndCard();

    ImGui::Spacing();
    BeginCard("##display");
    Heading(nullptr, "Atlas Display", "Configure map labels, borders and graph.");
    Check("Hide Completed Maps", "hideComp", &m_settings.HideCompletedMaps);
    Check("Hide Not Accessible Maps", "hideAcc", &m_settings.HideNotAccessibleMaps);
    Check("Show Map Badges", "showBadges", &m_settings.ShowMapBadges);
    Check("Show Content", "showContent", &m_settings.ShowContent);
    Check("Show Content Icons", "showIcons", &m_settings.ShowContentIcons);
    ImGui::SliderFloat("Content Icon Size", &m_settings.ContentIconSize, 16.f, 64.f, "%.0f");
    Check("Show Biome Border", "showBiome", &m_settings.ShowBiomeBorder);
    ImGui::SliderFloat("Biome Border Thickness", &m_settings.BiomeBorderThickness, 1.f, 6.f, "%.1f");
    Check("Show Atlas Graph", "showGraph", &m_settings.ShowAtlasGraph);
    Check("Filter Graph With Hidden Maps", "filterGraph", &m_settings.FilterGraphWithMaps);
    EndCard();

    ImGui::Spacing();
    BeginCard("##ritual");
    Heading(nullptr, "Ritual Atlas Line", "Predict deterministic Rite modifiers and plan routes.");
    Check("Predict Ritual Mods", "predRitual", &m_settings.ShowRitualPrediction);
    Check("Head of the King Planner", "planRitual", &m_settings.ShowRitualPlanner);
    ImGui::SliderFloat("Planner Font Scale", &m_settings.RitualPlannerFontScale, 0.5f, 3.0f, "%.2f");
    EndCard();

    ImGui::Spacing();
    BeginCard("##layout");
    Heading(nullptr, "Layout Settings", "Adjust text offset and UI scale.");
    ImGui::SliderFloat2("Layout Nudge (px)", &m_settings.AnchorNudge.x, -60.f, 60.f, "%.1f");
    ImGui::SliderFloat("Scale Multiplier", &m_settings.ScaleMultiplier, 0.5f, 3.0f, "%.2f");
    EndCard();

    ImGui::Spacing();
    BeginCard("##biomes");
    Heading(nullptr, "Biome Borders & Colors", "Customize border color, alpha and visibility per biome.");
    if (SubtleButton("Reset Biome Colors")) {
        m_settings.BiomeOverrides.clear();
        LoadBiomeMap();
    }
    ImGui::Spacing();
    for (auto& [id, bio] : m_biomes) {
        ImGui::PushID(static_cast<int>(id));
        bool changed = false;
        if (ImGui::Checkbox("##show", &bio.Show)) {
            m_settings.BiomeOverrides[id].Show = bio.Show;
            changed = true;
        }
        ImGui::SameLine();
        if (Swatch("##col", bio.BorderColor)) {
            m_settings.BiomeOverrides[id].BorderColor = bio.BorderColor;
            changed = true;
        }
        ImGui::SameLine();
        std::string lbl = bio.Label.empty() ? ("Biome #" + std::to_string(id)) : (bio.Label + " (#" + std::to_string(id) + ")");
        ImGui::TextUnformatted(lbl.c_str());
        if (changed) SaveSettings();
        ImGui::PopID();
    }
    EndCard();

    ImGui::Spacing();
    BeginCard("##groups");
    Heading(nullptr, "Map Groups & Auto-Pathing", "Ctrl+Click on atlas map to toggle in active group.");

    if (SubtleButton("+ Add Custom Group")) {
        MapGroupSettings g;
        g.Name = "Custom Group " + std::to_string(m_settings.MapGroups.size() + 1);
        g.Enabled = true;
        g.DrawPath = true;
        g.MaxHops = 5;
        g.BackgroundColor = ImVec4(0.12f, 0.31f, 0.55f, 0.86f);
        g.FontColor = ImVec4(1.f, 1.f, 1.f, 1.f);
        m_settings.MapGroups.push_back(std::move(g));
        m_activeEditGroupIdx = static_cast<int>(m_settings.MapGroups.size()) - 1;
        SaveSettings();
    }
    ImGui::Spacing();

    int removeGroupIdx = -1;
    for (int gi = 0; gi < static_cast<int>(m_settings.MapGroups.size()); ++gi) {
        auto& grp = m_settings.MapGroups[gi];
        ImGui::PushID(gi);
        bool grpChanged = false;

        if (ImGui::Checkbox("##en", &grp.Enabled)) grpChanged = true;
        ImGui::SameLine();
        if (Swatch("##bg", grp.BackgroundColor)) grpChanged = true;
        ImGui::SameLine();
        if (Swatch("##fg", grp.FontColor)) grpChanged = true;
        ImGui::SameLine();

        bool isSelected = (m_activeEditGroupIdx == gi);
        std::string header = grp.Name + (isSelected ? " [Active]" : "");
        if (ImGui::Selectable(header.c_str(), isSelected, 0, ImVec2(200.f, 0.f)))
            m_activeEditGroupIdx = gi;

        ImGui::SameLine();
        if (ImGui::Checkbox("Path##path", &grp.DrawPath)) grpChanged = true;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(70.f);
        if (ImGui::SliderInt("Hops##hops", &grp.MaxHops, 1, 15)) grpChanged = true;

        if (grp.BuiltInKey.empty()) {
            ImGui::SameLine();
            if (SubtleButton("X##del")) removeGroupIdx = gi;
        }

        if (isSelected) {
            ImGui::Indent(16.f);
            if (grp.BuiltInKey.empty()) {
                ImGui::SetNextItemWidth(220.f);
                if (InputString("##gname", "Group Name", grp.Name)) grpChanged = true;
                std::string joined;
                for (size_t mi = 0; mi < grp.Maps.size(); ++mi) {
                    if (mi > 0) joined += ", ";
                    joined += grp.Maps[mi];
                }
                ImGui::SetNextItemWidth(-1.f);
                if (InputString("##gmaps", "Maps (comma-separated)", joined)) {
                    grp.Maps.clear();
                    std::stringstream ss(joined);
                    std::string tok;
                    while (std::getline(ss, tok, ',')) {
                        std::string tr = NormalizeName(tok);
                        if (!tr.empty()) grp.Maps.push_back(tr);
                    }
                    grpChanged = true;
                }
            }
            else {
                Hint("Built-in group (driven by Search bar or special atlas nodes).");
            }
            ImGui::Unindent(16.f);
        }


        if (grpChanged) SaveSettings();
        ImGui::PopID();
    }
    if (removeGroupIdx >= 0 && removeGroupIdx < static_cast<int>(m_settings.MapGroups.size())) {
        m_settings.MapGroups.erase(m_settings.MapGroups.begin() + removeGroupIdx);
        if (m_activeEditGroupIdx >= static_cast<int>(m_settings.MapGroups.size())) m_activeEditGroupIdx = 0;
        SaveSettings();
    }


    EndCard();


    ImGui::Spacing();
    BeginCard("##ritual_weights");
    Heading(nullptr, "Ritual Reward Weights (Head of the King)", "Higher score prioritizes chains containing matching foretold rewards.");
    static char newWeightName[64] = "";
    static int newWeightScore = 100;
    ImGui::SetNextItemWidth(180.f);
    ImGui::InputTextWithHint("##wname", "Reward keyword (e.g. Omen)", newWeightName, sizeof(newWeightName));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(135.f);
    ImGui::InputInt("##wscore", &newWeightScore, 10, 50);
    ImGui::SameLine();
    if (SubtleButton("Add##wadd") && newWeightName[0] != '\0') {
        m_settings.RitualRewardWeights[newWeightName] = newWeightScore;
        m_plannerChainsWeightsVersion = -1;
        newWeightName[0] = '\0';
        SaveSettings();
    }
    ImGui::Spacing();
    std::string removeWeightKey;
    int wi = 0;
    for (auto& [wKey, wVal] : m_settings.RitualRewardWeights) {
        ImGui::PushID(wi++);
        ImGui::TextUnformatted(wKey.c_str());
        ImGui::SameLine(200.f);
        ImGui::SetNextItemWidth(110.f);
        if (ImGui::InputInt("##sc", &wVal, 10, 50)) {
            m_plannerChainsWeightsVersion = -1;
            SaveSettings();
        }
        ImGui::SameLine();
        if (SubtleButton("X##wdel")) removeWeightKey = wKey;
        ImGui::PopID();
    }
    if (!removeWeightKey.empty()) {
        m_settings.RitualRewardWeights.erase(removeWeightKey);
        m_plannerChainsWeightsVersion = -1;
        SaveSettings();
    }
    EndCard();



}

#include "Atlas2Ritual.cpp"

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() {
    return new Atlas2PluginImpl();
}

extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* p) {
    delete p;
}

POEFIXER_PLUGIN_INFO(
    "Atlas2",
    "Atlas2 Overlay",
    "1.0.0",
    "Gordin / Ported",
    "Endgame Atlas overlay with BFS pathfinding, biome borders, content badges and Ritual mod predictor."
)
