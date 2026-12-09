#define NOMINMAX

#include "../../../POEFixer/plugin_sdk/PluginSDK.h"
#include "../../../POEFixer/imgui/imgui.h"
//#include "../../../POEFixer/imgui/IconsFontAwesome6.h"
//#include "../../../POEFixer/plugin_sdk/PluginUi.h"
#include "lang_en.generated.h"
#include "MapTexture.h"
#include "Pathfinder.h"
//#include <functional>
#include "IconAtlas.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace {

using namespace PathRadar;

struct PathRadarSettings {
    bool DrawMapBorder = true;
    float MapBorderColor[4] = { 0.85f, 0.85f, 0.85f, 0.70f };
    bool ShowPaths = true;
    bool ShowStraightLine = false;
    bool ShowSmoothPath = true;
    bool ShowTgtLabels = true;
    bool HideReachedPaths = true;
    float ReachedDistance = 45.0f;
    float LineThickness = 2.0f;

    bool TrackTransitions = true;
    bool TrackBosses = true;
    bool TrackTgtBossArenas = true;
    bool TrackTgtStairs = true;
    bool TrackTgtImportant = true;

    bool ShowMechanicIcons = true;
    bool ShowMechanicPaths = true;
    float IconScaleMultiplier = 0.55f;

    bool MechBreach = true;
    bool MechRitual = true;
    bool MechDelirium = true;
    bool MechExpedition = true;
    bool MechAbyss = true;
    bool MechAzmeri = true;
    bool MechShrine = true;
    bool MechStrongbox = true;
    bool MechTemple = true;
    bool MechRunestone = true;
    bool MechSekhemas = true;

    bool ShowNormalMonsters = false;
    bool ShowMagicMonsters = false;
    bool ShowRareMonsters = true;
    float MonsterRadarRadius = 150.0f;
    float MonsterIconScale = 1.0f;

    bool IsCategoryEnabled(MechanicCategory cat) const {
        switch (cat) {
        case MechanicCategory::Breach: return MechBreach;
        case MechanicCategory::Ritual: return MechRitual;
        case MechanicCategory::Delirium: return MechDelirium;
        case MechanicCategory::Expedition: return MechExpedition;
        case MechanicCategory::Abyss: return MechAbyss;
        case MechanicCategory::Azmeri: return MechAzmeri;
        case MechanicCategory::Shrine: return MechShrine;
        case MechanicCategory::Strongbox: return MechStrongbox;
        case MechanicCategory::Temple: return MechTemple;
        case MechanicCategory::Runestone: return MechRunestone;
        case MechanicCategory::Sekhemas: return MechSekhemas;
        case MechanicCategory::TgtMarker: return true;
        default: return false;
        }
    }


    uint32_t GetBorderColorU32() const {
        const auto r = static_cast<uint32_t>(std::clamp(MapBorderColor[0], 0.0f, 1.0f) * 255.0f);
        const auto g = static_cast<uint32_t>(std::clamp(MapBorderColor[1], 0.0f, 1.0f) * 255.0f);
        const auto b = static_cast<uint32_t>(std::clamp(MapBorderColor[2], 0.0f, 1.0f) * 255.0f);
        const auto a = static_cast<uint32_t>(std::clamp(MapBorderColor[3], 0.0f, 1.0f) * 255.0f);
        return IM_COL32(r, g, b, a);
    }

    void Save(const std::filesystem::path& dir) const {
        const std::filesystem::path p = dir / "config" / "settings.json";
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        std::ofstream out(p, std::ios::binary);
        if (!out.is_open()) return;

        out << "{\n";
        out << "  \"DrawMapBorder\": " << (DrawMapBorder ? "true" : "false") << ",\n";
        out << "  \"MapBorderColor\": ["
            << MapBorderColor[0] << ", " << MapBorderColor[1] << ", "
            << MapBorderColor[2] << ", " << MapBorderColor[3] << "],\n";
        out << "  \"ShowPaths\": " << (ShowPaths ? "true" : "false") << ",\n";
        out << "  \"ShowStraightLine\": " << (ShowStraightLine ? "true" : "false") << ",\n";
        out << "  \"ShowSmoothPath\": " << (ShowSmoothPath ? "true" : "false") << ",\n";
        out << "  \"ShowTgtLabels\": " << (ShowTgtLabels ? "true" : "false") << ",\n";
        out << "  \"HideReachedPaths\": " << (HideReachedPaths ? "true" : "false") << ",\n";
        out << "  \"ReachedDistance\": " << ReachedDistance << ",\n";
        out << "  \"LineThickness\": " << LineThickness << ",\n";
        out << "  \"TrackTransitions\": " << (TrackTransitions ? "true" : "false") << ",\n";
        out << "  \"TrackBosses\": " << (TrackBosses ? "true" : "false") << ",\n";
        out << "  \"TrackTgtBossArenas\": " << (TrackTgtBossArenas ? "true" : "false") << ",\n";
        out << "  \"TrackTgtStairs\": " << (TrackTgtStairs ? "true" : "false") << ",\n";
        out << "  \"TrackTgtImportant\": " << (TrackTgtImportant ? "true" : "false") << ",\n";
        out << "  \"ShowMechanicIcons\": " << (ShowMechanicIcons ? "true" : "false") << ",\n";
        out << "  \"ShowMechanicPaths\": " << (ShowMechanicPaths ? "true" : "false") << ",\n";
        out << "  \"IconScaleMultiplier\": " << IconScaleMultiplier << ",\n";
        out << "  \"MechBreach\": " << (MechBreach ? "true" : "false") << ",\n";
        out << "  \"MechDelirium\": " << (MechDelirium ? "true" : "false") << ",\n";
        out << "  \"MechExpedition\": " << (MechExpedition ? "true" : "false") << ",\n";
        out << "  \"MechRitual\": " << (MechRitual ? "true" : "false") << ",\n";
        out << "  \"MechAbyss\": " << (MechAbyss ? "true" : "false") << ",\n";
        out << "  \"MechAzmeri\": " << (MechAzmeri ? "true" : "false") << ",\n";
        out << "  \"MechShrine\": " << (MechShrine ? "true" : "false") << ",\n";
        out << "  \"MechStrongbox\": " << (MechStrongbox ? "true" : "false") << ",\n";
        out << "  \"MechTemple\": " << (MechTemple ? "true" : "false") << ",\n";
        out << "  \"MechRunestone\": " << (MechRunestone ? "true" : "false") << ",\n";
        out << "  \"MechSekhemas\": " << (MechSekhemas ? "true" : "false") << ",\n";
        out << "  \"ShowNormalMonsters\": " << (ShowNormalMonsters ? "true" : "false") << ",\n";
        out << "  \"ShowMagicMonsters\": " << (ShowMagicMonsters ? "true" : "false") << ",\n";
        out << "  \"ShowRareMonsters\": " << (ShowRareMonsters ? "true" : "false") << ",\n";
        out << "  \"MonsterRadarRadius\": " << MonsterRadarRadius << ",\n";
        out << "  \"MonsterIconScale\": " << MonsterIconScale << "\n";
        out << "}\n";
    }

    void Load(const std::filesystem::path& dir) {
        const std::filesystem::path p = dir / "config" / "settings.json";
        std::ifstream in(p, std::ios::binary);
        if (!in.is_open()) return;

        std::stringstream ss;
        ss << in.rdbuf();
        const std::string txt = ss.str();

        auto readBool = [&](const char* key, bool& dst) {
            const std::string pat = std::string("\"") + key + "\"";
            const size_t pos = txt.find(pat);
            if (pos == std::string::npos) return;
            const size_t colon = txt.find(':', pos + pat.size());
            if (colon == std::string::npos) return;
            const size_t tPos = txt.find("true", colon);
            const size_t fPos = txt.find("false", colon);
            if (tPos != std::string::npos && (fPos == std::string::npos || tPos < fPos)) dst = true;
            else if (fPos != std::string::npos) dst = false;
        };

        auto readFloat = [&](const char* key, float& dst) {
            const std::string pat = std::string("\"") + key + "\"";
            const size_t pos = txt.find(pat);
            if (pos == std::string::npos) return;
            const size_t colon = txt.find(':', pos + pat.size());
            if (colon == std::string::npos) return;
            char* endPtr = nullptr;
            const float val = std::strtof(txt.c_str() + colon + 1, &endPtr);
            if (endPtr != txt.c_str() + colon + 1) dst = val;
        };

        readBool("DrawMapBorder", DrawMapBorder);
        readBool("ShowPaths", ShowPaths);
        readBool("ShowStraightLine", ShowStraightLine);
        readBool("ShowSmoothPath", ShowSmoothPath);
        readBool("ShowTgtLabels", ShowTgtLabels);
        readBool("HideReachedPaths", HideReachedPaths);
        readFloat("ReachedDistance", ReachedDistance);
        readFloat("LineThickness", LineThickness);
        readBool("TrackTransitions", TrackTransitions);
        readBool("TrackBosses", TrackBosses);
        readBool("TrackTgtBossArenas", TrackTgtBossArenas);
        readBool("TrackTgtStairs", TrackTgtStairs);
        readBool("TrackTgtImportant", TrackTgtImportant);
        readBool("ShowMechanicIcons", ShowMechanicIcons);
        readBool("ShowMechanicPaths", ShowMechanicPaths);
        readFloat("IconScaleMultiplier", IconScaleMultiplier);
        readBool("MechBreach", MechBreach);
        readBool("MechRitual", MechRitual);
        readBool("MechDelirium", MechDelirium);
        readBool("MechExpedition", MechExpedition);
        readBool("MechAbyss", MechAbyss);
        readBool("MechAzmeri", MechAzmeri);
        readBool("MechShrine", MechShrine);
        readBool("MechStrongbox", MechStrongbox);
        readBool("MechTemple", MechTemple);
        readBool("MechRunestone", MechRunestone);
        readBool("MechSekhemas", MechSekhemas);
        readBool("ShowNormalMonsters", ShowNormalMonsters);
        readBool("ShowMagicMonsters", ShowMagicMonsters);
        readBool("ShowRareMonsters", ShowRareMonsters);
        readFloat("MonsterRadarRadius", MonsterRadarRadius);
        readFloat("MonsterIconScale", MonsterIconScale);

        const size_t colPos = txt.find("\"MapBorderColor\"");
        if (colPos != std::string::npos) {
            const size_t br = txt.find('[', colPos);
            if (br != std::string::npos) {
                float c[4]{};
                if (std::sscanf(txt.c_str() + br + 1, " %f , %f , %f , %f", &c[0], &c[1], &c[2], &c[3]) == 4) {
                    for (int i = 0; i < 4; ++i) MapBorderColor[i] = c[i];
                }
            }
        }
    }
};

struct TgtDatabase {
    std::unordered_map<std::string, std::string> bossArenas;
    std::unordered_map<std::string, std::string> stairs;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> important;

    static std::string ReadFileUtf8(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) return {};
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    static bool ParseStringToken(const std::string& src, size_t& pos, std::string& out) {
        while (pos < src.size() && src[pos] != '"') {
            ++pos;
        }
        if (pos >= src.size()) return false;
        ++pos; // skip opening quote
        out.clear();
        while (pos < src.size()) {
            const char c = src[pos++];
            if (c == '\\' && pos < src.size()) {
                out.push_back(src[pos++]);
                continue;
            }
            if (c == '"') {
                return true;
            }
            out.push_back(c);
        }
        return false;
    }

    static void ParseFlatMap(const std::string& src, size_t start, size_t end,
                             std::unordered_map<std::string, std::string>& outMap) {
        size_t pos = start;
        while (pos < end) {
            std::string key;
            if (!ParseStringToken(src, pos, key) || pos > end) break;
            const size_t colon = src.find(':', pos);
            if (colon == std::string::npos || colon >= end) break;
            pos = colon + 1;
            std::string val;
            if (!ParseStringToken(src, pos, val) || pos > end) break;
            outMap[std::move(key)] = std::move(val);
        }
    }

    static void ParseNestedMap(
        const std::string& src,
        std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& outMap) {
        size_t pos = src.find('{');
        if (pos == std::string::npos) return;
        ++pos;

        while (pos < src.size()) {
            std::string areaKey;
            if (!ParseStringToken(src, pos, areaKey)) break;
            const size_t colon = src.find(':', pos);
            if (colon == std::string::npos) break;
            const size_t openBrace = src.find('{', colon);
            if (openBrace == std::string::npos) break;
            const size_t closeBrace = src.find('}', openBrace + 1);
            if (closeBrace == std::string::npos) break;

            ParseFlatMap(src, openBrace + 1, closeBrace, outMap[areaKey]);
            pos = closeBrace + 1;
        }
    }

    void LoadAll(const std::filesystem::path& dir) {
        bossArenas.clear();
        stairs.clear();
        important.clear();

        if (const std::string bossTxt = ReadFileUtf8(dir / "boss_arena_tgt_files.txt"); !bossTxt.empty()) {
            ParseFlatMap(bossTxt, 0, bossTxt.size(), bossArenas);
        }
        if (const std::string stairsTxt = ReadFileUtf8(dir / "stairs_tgt_files.txt"); !stairsTxt.empty()) {
            ParseFlatMap(stairsTxt, 0, stairsTxt.size(), stairs);
        }
        if (const std::string impTxt = ReadFileUtf8(dir / "important_tgt_files.txt"); !impTxt.empty()) {
            ParseNestedMap(impTxt, important);
        }
    }
};

struct PathTarget {
    std::string key;
    std::string label;
    GridPos pos{};
    float height = 0.0f;
    ImU32 color = IM_COL32(0, 220, 255, 220);
    bool isTgt = false;
    bool drawPath = true;
    const AtlasIcon* icon = nullptr;
};

class PathRadarPlugin : public PluginSDK::Plugin {
public:
    const char* GetName() const override { return "PathRadar"; }

    void OnEnable(bool) override {
        if (!HostCompatible()) {
            ctx()->Log.Error("PathRadar: Host ABI mismatch");
            return;
        }
        if (ctx()->ImGuiContext) {
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        }
        m_settings.Load(DirectoryPath());
        m_tgtDb.LoadAll(DirectoryPath());
        m_atlas.InitDefaults();
        if (ctx()->D3DDevice) {
            m_atlas.LoadFromFile(
                static_cast<ID3D11Device*>(ctx()->D3DDevice),
                DirectoryPath() / "icons.png");
        }
    }

    void OnDisable() override {
        WaitForWorker();
        m_mapTexture.Release();
        m_lastHeightPtr = nullptr;
        m_lastWorldToGrid = 0.0f;
        m_atlas.Release();
        m_walkGrid = {};
        m_heightGrid = {};
        m_pathCache.clear();
        m_reachedByArea.clear();
    }

    void SaveSettings() override {
        m_settings.Save(DirectoryPath());
    }

private:

    std::vector<PathTarget> m_cachedTgtTargets;
    bool m_tgtCachedForArea = false;

    bool m_mapBuiltWithTransform = false;
    const float* m_lastHeightPtr = nullptr;
    float m_lastWorldToGrid = 0.0f;


    void WaitForWorker() {
        if (m_workerThread.joinable()) {
            m_workerThread.join();
        }
        m_workerRunning.store(false);
    }

    float FastGetHeight(float gx, float gy) const {
        if (!m_heightGrid.Valid() || !m_heightGrid.Data()) return 0.0f;
        const int x = static_cast<int>(std::lround(gx));
        const int y = static_cast<int>(std::lround(gy));
        if (x < 0 || x >= m_heightGrid.Width() || y < 0 || y >= m_heightGrid.Height()) return 0.0f;
        return m_heightGrid.Data()[static_cast<size_t>(y) * m_heightGrid.Width() + x];
    }


    static bool IsDoorEntity(const PluginSDK::Entity& e) {
        return e.Components.HasTriggerableBlockage();
    }


    static bool MatchWildcard(const std::string& pattern, const std::string& str) {
        size_t p = 0, s = 0, star = std::string::npos, match = 0;
        while (s < str.size()) {
            if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == str[s])) {
                ++p;
                ++s;
            } else if (p < pattern.size() && pattern[p] == '*') {
                star = p++;
                match = s;
            } else if (star != std::string::npos) {
                p = star + 1;
                s = ++match;
            } else {
                return false;
            }
        }
        while (p < pattern.size() && pattern[p] == '*') ++p;
        return p == pattern.size();
    }

    void RebuildStaticTgtCache(const std::string& areaId) {
        m_cachedTgtTargets.clear();

        static constexpr ImU32 kPalette[] = {
            IM_COL32(0, 220, 255, 220),
            IM_COL32(255, 200, 0, 220),
            IM_COL32(255, 105, 180, 220),
            IM_COL32(0, 255, 127, 220),
            IM_COL32(255, 99, 71, 220),
            IM_COL32(123, 104, 238, 220),
        };
        size_t colorIdx = 0;
        std::unordered_map<std::string, int> tgtCounters;

        ctx()->Terrain.EnumerateTgtLocations([&](const PluginSDK::TgtLocation& loc) {
            std::string label;
            bool matched = false;
            const AtlasIcon* tgtIcon = nullptr;

            if (m_settings.ShowMechanicIcons) {
                if (const AtlasIcon* special = m_atlas.ClassifySpecialTgt(loc.Path);
                    special && special->show && m_settings.IsCategoryEnabled(special->category)) {
                    tgtIcon = special;
                    label = special->name;
                    matched = true;
                }
            }
            if (!matched && m_settings.TrackTgtBossArenas) {
                if (auto it = m_tgtDb.bossArenas.find(loc.Path); it != m_tgtDb.bossArenas.end()) {
                    label = it->second;
                    tgtIcon = m_atlas.Find("boss_arena");
                    matched = true;
                }
            }
            if (!matched && m_settings.TrackTgtStairs) {
                if (auto it = m_tgtDb.stairs.find(loc.Path); it != m_tgtDb.stairs.end()) {
                    label = it->second;
                    tgtIcon = m_atlas.Find("stairs");
                    matched = true;
                }
            }
            if (!matched && m_settings.TrackTgtImportant && !areaId.empty()) {
                for (const auto& [areaPattern, dict] : m_tgtDb.important) {
                    if (areaPattern == areaId || areaPattern == "common" ||
                        MatchWildcard(areaPattern, areaId)) {
                        if (auto it = dict.find(loc.Path); it != dict.end()) {
                            label = it->second;
                            matched = true;
                            break;
                        }
                    }
                }
            }

            if (matched) {
                const int idx = tgtCounters[loc.Path]++;
                PathTarget t;
                t.key = "tgt|" + loc.Path + "|" + std::to_string(idx);
                t.label = std::move(label);
                t.pos = { loc.X, loc.Y };
                t.height = FastGetHeight(loc.X, loc.Y);
                t.color = (tgtIcon && tgtIcon->showPath) ? tgtIcon->pathColor : kPalette[colorIdx++ % std::size(kPalette)];
                t.isTgt = true;
                t.icon = tgtIcon;
                t.drawPath = tgtIcon ? (m_settings.ShowMechanicPaths && tgtIcon->showPath) : true;
                m_cachedTgtTargets.push_back(std::move(t));
            }
            return true;
            });

        m_tgtCachedForArea = true;
    }

    std::vector<PathTarget> CollectTargets(
        const PluginSDK::Snapshot& snap,
        const std::string& areaId,
        DoorOverrideSet& outDoors) {
        std::vector<PathTarget> targets;
        outDoors.clear();

        static constexpr ImU32 kPalette[] = {
            IM_COL32(0, 220, 255, 220),   // cyan
            IM_COL32(255, 200, 0, 220),   // gold
            IM_COL32(255, 105, 180, 220), // hot pink
            IM_COL32(0, 255, 127, 220),   // spring green
            IM_COL32(255, 99, 71, 220),   // tomato
            IM_COL32(123, 104, 238, 220), // slate blue
        };
        size_t colorIdx = 0;

        for (const auto& e : snap.Entities) {
            if (e.Id == snap.Player.Id || e.Path.empty()) continue;
            if (static_cast<int>(e.EntityType) == 9) continue; // WorldItem

            if (IsDoorEntity(e)) {
                MarkDoorArea(outDoors, static_cast<int>(std::lround(e.GridPositionX)),
                    static_cast<int>(std::lround(e.GridPositionY)), 2);
                continue;
            }

            if (m_settings.TrackTransitions && !e.IsSleeping &&
                e.EntityType == PluginSDK::EntityType::AreaTransition) {
                PathTarget t;
                t.key = "ent_trans|" + std::to_string(e.Id);
                t.label = "Exit";
                t.pos = { e.GridPositionX, e.GridPositionY };
                t.height = e.TerrainHeight;
                t.color = IM_COL32(0, 255, 127, 230);
                targets.push_back(std::move(t));
            }
            else if (m_settings.TrackBosses &&
                (!e.IsSleeping || snap.CurrentAreaLevel >= 65) &&
                e.EntityType == PluginSDK::EntityType::Monster &&
                e.CurrentHP > 0 &&
                e.EntityState != PluginSDK::EntityState::MonsterFriendly &&
                e.EntityState != PluginSDK::EntityState::Useless &&
                e.Path.find(L"Daemon") == std::wstring::npos &&
                (e.Rarity == 3 ||
                    e.EntityState == PluginSDK::EntityState::PinnacleBossHidden)) {

                PathTarget t;
                t.key = "ent_boss|" + std::to_string(e.Id);
                t.label = "Boss";
                t.pos = { e.GridPositionX, e.GridPositionY };
                t.height = e.TerrainHeight;
                t.color = IM_COL32(255, 75, 75, 235);
                targets.push_back(std::move(t));
            }
            else if (m_settings.ShowMechanicIcons) {
                if (const AtlasIcon* ic = m_atlas.ClassifyEntity(e);
                    ic && ic->show && m_settings.IsCategoryEnabled(ic->category)) {
                    if (ic->category == MechanicCategory::TgtMarker && !m_settings.TrackBosses) {
                        continue;
                    }
                    PathTarget t;
                    t.key = "mech|" + std::to_string(e.Id);
                    t.label = (ic->category == MechanicCategory::TgtMarker) ? "Boss Arena" : "";
                    t.pos = { e.GridPositionX, e.GridPositionY };
                    t.height = e.TerrainHeight;
                    t.color = ic->pathColor;
                    t.icon = ic;
                    t.drawPath = m_settings.ShowMechanicPaths && ic->showPath;
                    targets.push_back(std::move(t));
                }
            }
        }

        //}


        if (!m_tgtCachedForArea) {
            RebuildStaticTgtCache(areaId);
        }
        targets.insert(targets.end(), m_cachedTgtTargets.begin(), m_cachedTgtTargets.end());
        return targets;



        // Collect TGT locations (Boss Arenas, Stairs, Important campaign/map POIs)
        std::unordered_map<std::string, int> tgtCounters;
        ctx()->Terrain.EnumerateTgtLocations([&](const PluginSDK::TgtLocation& loc) {
            std::string label;
            bool matched = false;


            if (m_settings.TrackTgtBossArenas) {
                if (auto it = m_tgtDb.bossArenas.find(loc.Path); it != m_tgtDb.bossArenas.end()) {
                    label = it->second;
                    matched = true;
                }
            }
            if (!matched && m_settings.TrackTgtStairs) {
                if (auto it = m_tgtDb.stairs.find(loc.Path); it != m_tgtDb.stairs.end()) {
                    label = it->second;
                    matched = true;
                }
            }
            if (!matched && m_settings.TrackTgtImportant && !areaId.empty()) {
                for (const auto& [areaPattern, dict] : m_tgtDb.important) {
                    if (areaPattern == areaId || areaPattern == "common" ||
                        MatchWildcard(areaPattern, areaId)) {
                        if (auto it = dict.find(loc.Path); it != dict.end()) {
                            label = it->second;
                            matched = true;
                            break;
                        }
                    }
                }
            }

            if (matched) {
                const int idx = tgtCounters[loc.Path]++;
                PathTarget t;
                t.key = "tgt|" + loc.Path + "|" + std::to_string(idx);
                t.label = std::move(label);
                t.pos = { loc.X, loc.Y };
                t.height = FastGetHeight(loc.X, loc.Y);
                t.color = kPalette[colorIdx++ % std::size(kPalette)];
                t.isTgt = true;
                targets.push_back(std::move(t));
            }
            return true;
        });

        return targets;
    }

    void TriggerAsyncPathfind(
        const GridPos& playerPos,
        const std::vector<PathTarget>& targets,
        const DoorOverrideSet& doors,
        bool forceFull) {
			if (m_workerRunning.load() || !m_walkGrid.Valid()) {
    return;
}

        if (m_workerThread.joinable()) {
            m_workerThread.join();
        }

        WalkGridView view{};
        view.data = m_walkGrid.Data();
        view.sizeBytes = m_walkGrid.SizeBytes();
        view.width = m_walkGrid.Width();
        view.height = m_walkGrid.Height();
        view.bytesPerRow = view.width / 2;

        std::unordered_map<std::string, std::vector<GridPos>> prevCopy;
        {
            std::lock_guard<std::mutex> lock(m_cacheMutex);
            prevCopy = m_pathCache;
        }

        //Обрыв линий после достижения точек интереса
        //const int segments = 0;
        const int segments = forceFull ? 0 : 4;
        m_workerRunning.store(true);

        m_workerThread = std::thread([this, view, playerPos, targets, doors, prevCopy = std::move(prevCopy), segments]() {
            std::unordered_map<std::string, std::vector<GridPos>> nextCache;
            for (const auto& t : targets) {
                if (!t.drawPath) continue;
                const std::vector<GridPos>* prevPtr = nullptr;
                if (auto it = prevCopy.find(t.key); it != prevCopy.end() && !it->second.empty()) {
                    prevPtr = &it->second;
                }
                auto computed = Pathfinder::ComputePath(view, playerPos, t.pos, &doors, prevPtr, segments);
                if (!computed.empty()) {
                    nextCache[t.key] = std::move(computed);
                }
            }
            {
                std::lock_guard<std::mutex> lock(m_cacheMutex);
                m_pathCache = std::move(nextCache);
            }
            m_workerRunning.store(false);
        });
    }

public:
    void DrawUI() override {
        if (ctx()->ImGuiContext) {
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        }

        const PluginSDK::Snapshot snap = ctx()->Game.GetSnapshot();
        if (snap.State != PluginSDK::GameState::InGame) {
            return;
        }

        if (!m_atlas.IsLoaded() && ctx()->D3DDevice) {
            m_atlas.LoadFromFile(
                static_cast<ID3D11Device*>(ctx()->D3DDevice),
                DirectoryPath() / "icons.png");
        }


        const std::string areaId = ctx()->Game.GetAreaId();
        if (snap.CurrentAreaHash != m_lastAreaHash || areaId != m_lastAreaId) {
            WaitForWorker();
            m_lastAreaHash = snap.CurrentAreaHash;
            m_lastAreaId = areaId;
            m_lastHeightPtr = nullptr;
            m_mapBuiltWithTransform = false;
            m_lastWorldToGrid = 0.0f;
            m_mapTexture.Release();
            m_walkGrid = {};
            m_heightGrid = {};
            m_cachedTgtTargets.clear();
            m_tgtCachedForArea = false;
            m_lastPathfindPos = { -9999.0f, -9999.0f };
            m_lastTargetCount = 0;
            m_nextRecomputeMs = 0;
            m_nextFullRecomputeMs = 0;

            {
                std::lock_guard<std::mutex> lock(m_cacheMutex);
                m_pathCache.clear();
            }
        }

        if (snap.IsTown || snap.IsHideout) {
            return;
        }


        auto curWalk = ctx()->Terrain.GetWalkableGrid();
        auto curHeight = ctx()->Terrain.GetHeightGrid();
        if (!curWalk.Valid()) {
            m_mapTexture.Release();
            m_walkGrid = {};
            return;
        }

        const bool hasTransform = snap.LargeMap.IsVisible && (snap.LargeMap.Zoom > 0.001f);
        const bool gridChanged = (curWalk.Data() != m_walkGrid.Data()) ||
            (curHeight.Data() != m_lastHeightPtr) ||
            (std::abs(snap.WorldToGridConvertor - m_lastWorldToGrid) > 0.001f) ||
            (m_settings.DrawMapBorder && !m_mapBuiltWithTransform && hasTransform);

        if (gridChanged) {
            WaitForWorker();
            m_walkGrid = std::move(curWalk);
            m_heightGrid = std::move(curHeight);
            m_lastHeightPtr = m_heightGrid.Data();
            m_lastWorldToGrid = snap.WorldToGridConvertor;
            m_tgtCachedForArea = false;
            m_cachedTgtTargets.clear();
            if (m_settings.DrawMapBorder && ctx()->D3DDevice) {
                float hScaleX = 0.0f;
                float hScaleY = 0.0f;
                float sx0 = 0.0f, sy0 = 0.0f;
                float sxX = 0.0f, syX = 0.0f;
                float sxY = 0.0f, syY = 0.0f;
                float sxZ = 0.0f, syZ = 0.0f;

                if (ctx()->Render.GridToLargeMap(0.0f, 0.0f, 0.0f, sx0, sy0) &&
                    ctx()->Render.GridToLargeMap(1.0f, 0.0f, 0.0f, sxX, syX) &&
                    ctx()->Render.GridToLargeMap(0.0f, 1.0f, 0.0f, sxY, syY) &&
                    ctx()->Render.GridToLargeMap(0.0f, 0.0f, 100.0f, sxZ, syZ)) {
                    const float ax = sxX - sx0;
                    const float ay = syX - sy0;
                    const float bx = sxY - sx0;
                    const float by = syY - sy0;
                    const float dzx = sxZ - sx0;
                    const float dzy = syZ - sy0;
                    const float det = ax * by - ay * bx;
                    if (std::abs(det) > 1e-6f) {
                        hScaleX = ((dzx * by - dzy * bx) / det) / 200.0f;
                        hScaleY = ((ax * dzy - ay * dzx) / det) / 200.0f;
                    }
                }

                m_mapTexture.Build(
                    static_cast<ID3D11Device*>(ctx()->D3DDevice),
                    m_walkGrid,
                    m_heightGrid,
                    hScaleX,
                    hScaleY,
                    m_settings.GetBorderColorU32());
                m_mapBuiltWithTransform = hasTransform;
            }
            else {
                m_mapTexture.Release();
            }
        }




        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();


        if (!snap.LargeMap.IsVisible ||
            !snap.GameWindowForeground ||
            snap.IsSkillTreeVisible ||
            snap.IsPaused ||
         // m_isPanelBlocking ||
            ctx()->Game.IsMenuVisible()) {
            return;
        }




        ImDrawList* dl = ImGui::GetBackgroundDrawList();

        // 1. Draw single DirectX 11 border texture on the large map
        if (m_settings.DrawMapBorder && m_mapTexture.GetSRV()) {
            const float w = static_cast<float>(m_mapTexture.Width());
            const float h = static_cast<float>(m_mapTexture.Height());
            float x1, y1, x2, y2, x3, y3, x4, y4;
            if (ctx()->Render.GridToLargeMap(0.0f, 0.0f, 0.0f, x1, y1) &&
                ctx()->Render.GridToLargeMap(w, 0.0f, 0.0f, x2, y2) &&
                ctx()->Render.GridToLargeMap(w, h, 0.0f, x3, y3) &&
                ctx()->Render.GridToLargeMap(0.0f, h, 0.0f, x4, y4)) {
                dl->AddImageQuad(
                    reinterpret_cast<ImTextureID>(m_mapTexture.GetSRV()),
                    ImVec2(x1, y1), ImVec2(x2, y2), ImVec2(x3, y3), ImVec2(x4, y4));
            }
        }

        //if (!m_settings.ShowPaths) {
        //    return;
        //}

        DoorOverrideSet doors;
        std::vector<PathTarget> allTargets = CollectTargets(snap, areaId, doors);

        auto& reachedSet = m_reachedByArea[snap.CurrentAreaHash];
        const GridPos playerPos{ snap.Player.GridPositionX, snap.Player.GridPositionY };
        const float reachSq = m_settings.ReachedDistance * m_settings.ReachedDistance;

        std::vector<PathTarget> activeTargets;
        activeTargets.reserve(allTargets.size());
        for (auto& t : allTargets) {
            const float dx = t.pos.x - playerPos.x;
            const float dy = t.pos.y - playerPos.y;
            if (m_settings.HideReachedPaths && (dx * dx + dy * dy) <= reachSq) {
                reachedSet.insert(t.key);
            }
            if (m_settings.HideReachedPaths && reachedSet.find(t.key) != reachedSet.end()) {
                continue;
            }
            activeTargets.push_back(std::move(t));
        }

        /*
        bool forceFull = nowMs >= m_nextFullRecomputeMs;
        if (forceFull) {
            m_nextFullRecomputeMs = nowMs + 2500;
        }
        if (forceFull || nowMs >= m_nextRecomputeMs) {
            m_nextRecomputeMs = nowMs + 350;
            TriggerAsyncPathfind(playerPos, activeTargets, doors, forceFull);
        }
        */
        if (!activeTargets.empty()) {
            const float movedDx = playerPos.x - m_lastPathfindPos.x;
            const float movedDy = playerPos.y - m_lastPathfindPos.y;
            const float movedDistSq = (movedDx * movedDx) + (movedDy * movedDy);
            const bool targetsChanged = (activeTargets.size() != m_lastTargetCount);

            if (movedDistSq >= 16.0f || targetsChanged) { // Пересчёт только при сдвиге >= 4 клеток
                const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                bool forceFull = targetsChanged || (nowMs >= m_nextFullRecomputeMs);
                if (forceFull) {
                    m_nextFullRecomputeMs = nowMs + 2500;
                }
                if (forceFull || nowMs >= m_nextRecomputeMs) {
                    m_nextRecomputeMs = nowMs + 350;
                    m_lastPathfindPos = playerPos;
                    m_lastTargetCount = activeTargets.size();
                    TriggerAsyncPathfind(playerPos, activeTargets, doors, forceFull);
                }
            }

            float playerSx = 0.0f, playerSy = 0.0f;
            const bool hasPlayerScreen = ctx()->Render.GridToLargeMap(
                playerPos.x, playerPos.y, snap.Player.TerrainHeight, playerSx, playerSy);

            WalkGridView view{ m_walkGrid.Data(), m_walkGrid.SizeBytes(),
                               m_walkGrid.Width(), m_walkGrid.Height(), m_walkGrid.Width() / 2 };

            std::unordered_map<std::string, std::vector<GridPos>> cacheCopy;
            {
                std::lock_guard<std::mutex> lock(m_cacheMutex);
                cacheCopy = m_pathCache;
            }

            for (const auto& t : activeTargets) {
                float targetSx = 0.0f, targetSy = 0.0f;
                if (!ctx()->Render.GridToLargeMap(t.pos.x, t.pos.y, t.height, targetSx, targetSy)) {
                    continue;
                }

                // Отрисовка иконки из атласа icons.png
                if (m_settings.ShowMechanicIcons && t.icon && m_atlas.IsLoaded()) {
                    const float halfSize = t.icon->scale * m_settings.IconScaleMultiplier * 0.5f;
                    if (halfSize > 0.5f) {
                        dl->AddImage(
                            reinterpret_cast<ImTextureID>(m_atlas.GetSRV()),
                            ImVec2(targetSx - halfSize, targetSy - halfSize),
                            ImVec2(targetSx + halfSize, targetSy + halfSize),
                            t.icon->uv0,
                            t.icon->uv1);
                    }
                }

                if (m_settings.ShowTgtLabels && !t.label.empty()) {
                    const float offsetX = (t.icon && m_settings.ShowMechanicIcons)
                        ? (t.icon->scale * m_settings.IconScaleMultiplier * 0.5f + 4.0f)
                        : 6.0f;
                    const ImVec2 txtPos(targetSx + offsetX, targetSy - 6.0f);
                    dl->AddText(ImVec2(txtPos.x + 1.0f, txtPos.y + 1.0f), IM_COL32(0, 0, 0, 220), t.label.c_str());
                    dl->AddText(txtPos, t.color, t.label.c_str());
                }

                if (!m_settings.ShowPaths || !t.drawPath) {
                    continue;
                }

                if (m_settings.ShowStraightLine && hasPlayerScreen) {
                    const bool clear = Pathfinder::CheckLineClear(view, playerPos, t.pos, &doors);
                    const ImU32 lineCol = clear ? IM_COL32(0, 255, 0, 220) : IM_COL32(255, 60, 60, 220);
                    dl->AddLine(ImVec2(playerSx, playerSy), ImVec2(targetSx, targetSy), lineCol, m_settings.LineThickness);
                }

                if (m_settings.ShowSmoothPath) {
                    auto it = cacheCopy.find(t.key);
                    if (it != cacheCopy.end() && it->second.size() > 1) {
                        ImVec2 prevPt(playerSx, playerSy);
                        bool prevValid = hasPlayerScreen;
                        for (size_t i = 1; i < it->second.size(); ++i) {
                            const GridPos& gp = it->second[i];
                            const float z = FastGetHeight(gp.x, gp.y);
                            float sx = 0.0f, sy = 0.0f;
                            if (ctx()->Render.GridToLargeMap(gp.x, gp.y, z, sx, sy)) {
                                if (prevValid) {
                                    dl->AddLine(prevPt, ImVec2(sx, sy), t.color, m_settings.LineThickness + 1.0f);
                                }
                                prevPt = ImVec2(sx, sy);
                                prevValid = true;
                            }
                            else {
                                prevValid = false;
                            }
                        }
                    }
                }
            }
        }

// Отрисовка обычных, магических и редких монстров в заданном радиусе
        if ((m_settings.ShowNormalMonsters || m_settings.ShowMagicMonsters || m_settings.ShowRareMonsters) &&
            m_atlas.IsLoaded()) {
            const AtlasIcon* icNorm = m_settings.ShowNormalMonsters ? m_atlas.Find("mon_normal") : nullptr;
            const AtlasIcon* icMagic = m_settings.ShowMagicMonsters ? m_atlas.Find("mon_magic") : nullptr;
            const AtlasIcon* icRare = m_settings.ShowRareMonsters ? m_atlas.Find("mon_rare") : nullptr;
            const float maxRadSq = m_settings.MonsterRadarRadius * m_settings.MonsterRadarRadius;
            const ImTextureID texId = reinterpret_cast<ImTextureID>(m_atlas.GetSRV());

            for (const auto& e : snap.Entities) {
                if (e.EntityType != PluginSDK::EntityType::Monster || e.IsSleeping || e.CurrentHP <= 0) continue;
                if (e.EntityState == PluginSDK::EntityState::MonsterFriendly ||
                    e.EntityState == PluginSDK::EntityState::Useless) continue;
                if (e.Rarity > 2) continue;

                const AtlasIcon* ic = (e.Rarity == 0) ? icNorm : (e.Rarity == 1 ? icMagic : icRare);
                if (!ic) continue;

                const float dx = e.GridPositionX - playerPos.x;
                const float dy = e.GridPositionY - playerPos.y;
                if ((dx * dx + dy * dy) > maxRadSq) continue;

                float sx = 0.0f, sy = 0.0f;
                if (ctx()->Render.GridToLargeMap(e.GridPositionX, e.GridPositionY, e.TerrainHeight, sx, sy)) {
                    const float half = ic->scale * m_settings.IconScaleMultiplier * m_settings.MonsterIconScale * 0.5f;
                    dl->AddImage(texId, ImVec2(sx - half, sy - half), ImVec2(sx + half, sy + half), ic->uv0, ic->uv1);
                }
            }
        }
    } 


/*
    void DrawSettings() override {
        if (ctx()->ImGuiContext) {
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        }

        using namespace PluginUi;
        using namespace PluginSDK;

        BeginCard("##map_card");
		//nullptr => ICON_FA_MAP
        Heading(nullptr, I18n::Tr("sec_map"), I18n::Tr("sec_map_help"));
        if (Check(I18n::Tr("chk_draw_map"), "drawMap", &m_settings.DrawMapBorder, I18n::Tr("tip_draw_map"))) {
            m_walkGrid = {};
        }
        ImGui::BeginDisabled(!m_settings.DrawMapBorder);
        if (ImGui::ColorEdit4(I18n::Tr("col_map_border"), m_settings.MapBorderColor, ImGuiColorEditFlags_NoInputs)) {
            m_walkGrid = {};
        }
        ImGui::EndDisabled();
        EndCard();

        ImGui::Spacing();

        BeginCard("##paths_card");
		//nullptr => ICON_FA_ROUTE
        Heading(nullptr, I18n::Tr("sec_paths"), I18n::Tr("sec_paths_help"));
        Check(I18n::Tr("chk_show_paths"), "showPaths", &m_settings.ShowPaths);
        ImGui::BeginDisabled(!m_settings.ShowPaths);
        Check(I18n::Tr("chk_straight_line"), "straightLine", &m_settings.ShowStraightLine);
        Check(I18n::Tr("chk_smooth_path"), "smoothPath", &m_settings.ShowSmoothPath);
        Check(I18n::Tr("chk_tgt_labels"), "tgtLabels", &m_settings.ShowTgtLabels);
        Check(I18n::Tr("chk_hide_reached"), "hideReached", &m_settings.HideReachedPaths);
		        const LabelColumn col({ I18n::Tr("sld_reached_dist"), I18n::Tr("sld_line_thick") });
        col.Row(I18n::Tr("sld_reached_dist"));
        ImGui::SliderFloat("##reachDist", &m_settings.ReachedDistance, 10.0f, 150.0f, "%.0f");
        col.Row(I18n::Tr("sld_line_thick"));
        ImGui::SliderFloat("##lineThick", &m_settings.LineThickness, 1.0f, 6.0f, "%.1f");
        ImGui::EndDisabled();
        EndCard();

        ImGui::Spacing();

        BeginCard("##targets_card");
		//nullptr => ICON_FA_CROSSHAIRS
        Heading(nullptr, I18n::Tr("sec_targets"));
        Check(I18n::Tr("chk_track_transitions"), "trkTrans", &m_settings.TrackTransitions);
        Check(I18n::Tr("chk_track_bosses"), "trkBoss", &m_settings.TrackBosses);
        Check(I18n::Tr("chk_track_tgt_boss"), "trkTgtBoss", &m_settings.TrackTgtBossArenas);
        Check(I18n::Tr("chk_track_tgt_stairs"), "trkTgtStairs", &m_settings.TrackTgtStairs);
        Check(I18n::Tr("chk_track_tgt_important"), "trkTgtImp", &m_settings.TrackTgtImportant);
        if (ImGui::Button(I18n::TrId("btn_reload_tgt"))) {
            m_tgtDb.LoadAll(DirectoryPath());
        }
        EndCard();
    }
*/

    void DrawSettings() override {
        if (ctx()->ImGuiContext) {
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        }

        using namespace PluginSDK;

        if (ImGui::CollapsingHeader(I18n::TrId("sec_map"), ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Checkbox(I18n::TrId("chk_draw_map"), &m_settings.DrawMapBorder)) {
                m_walkGrid = {};
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", I18n::Tr("tip_draw_map"));
            }

            ImGui::BeginDisabled(!m_settings.DrawMapBorder);
            if (ImGui::ColorEdit4(I18n::TrId("col_map_border"), m_settings.MapBorderColor, ImGuiColorEditFlags_NoInputs)) {
                m_walkGrid = {};
            }
            ImGui::EndDisabled();
        }

        ImGui::Spacing();

        if (ImGui::CollapsingHeader(I18n::TrId("sec_paths"), ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Checkbox(I18n::TrId("chk_show_paths"), &m_settings.ShowPaths);
            ImGui::BeginDisabled(!m_settings.ShowPaths);
            ImGui::Checkbox(I18n::TrId("chk_straight_line"), &m_settings.ShowStraightLine);
            ImGui::Checkbox(I18n::TrId("chk_smooth_path"), &m_settings.ShowSmoothPath);
            ImGui::Checkbox(I18n::TrId("chk_tgt_labels"), &m_settings.ShowTgtLabels);
            ImGui::Checkbox(I18n::TrId("chk_hide_reached"), &m_settings.HideReachedPaths);
            ImGui::SliderFloat(I18n::TrId("sld_reached_dist"), &m_settings.ReachedDistance, 10.0f, 150.0f, "%.0f");
            ImGui::SliderFloat(I18n::TrId("sld_line_thick"), &m_settings.LineThickness, 1.0f, 6.0f, "%.1f");
            ImGui::EndDisabled();
        }

        ImGui::Spacing();

        if (ImGui::CollapsingHeader(I18n::TrId("sec_targets"), ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Checkbox(I18n::TrId("chk_track_transitions"), &m_settings.TrackTransitions);
            ImGui::Checkbox(I18n::TrId("chk_track_bosses"), &m_settings.TrackBosses);
            ImGui::Checkbox(I18n::TrId("chk_track_tgt_boss"), &m_settings.TrackTgtBossArenas);
            ImGui::Checkbox(I18n::TrId("chk_track_tgt_stairs"), &m_settings.TrackTgtStairs);
            ImGui::Checkbox(I18n::TrId("chk_track_tgt_important"), &m_settings.TrackTgtImportant);
            if (ImGui::Button(I18n::TrId("btn_reload_tgt"))) {
                m_tgtDb.LoadAll(DirectoryPath());
            }
        }

        ImGui::Spacing();

        if (ImGui::CollapsingHeader("League & Mechanic Icons##sec_mech", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Checkbox("Show mechanic icons##showMech", &m_settings.ShowMechanicIcons);
            ImGui::BeginDisabled(!m_settings.ShowMechanicIcons);
            ImGui::Checkbox("Draw paths to key mechanics##mechPaths", &m_settings.ShowMechanicPaths);
            ImGui::SliderFloat("Icon scale##iconScale", &m_settings.IconScaleMultiplier, 0.2f, 1.5f, "%.2f");

            ImGui::Columns(2, "mech_cols", false);
            ImGui::Checkbox("Breach##mBreach", &m_settings.MechBreach); ImGui::NextColumn();
            ImGui::Checkbox("Ritual##mRitual", &m_settings.MechRitual); ImGui::NextColumn();
            ImGui::Checkbox("Delirium##mDeli", &m_settings.MechDelirium); ImGui::NextColumn();
            ImGui::Checkbox("Expedition##mExp", &m_settings.MechExpedition); ImGui::NextColumn();
            ImGui::Checkbox("Abyss##mAbyss", &m_settings.MechAbyss); ImGui::NextColumn();
            ImGui::Checkbox("Azmeri Spirits##mAzmeri", &m_settings.MechAzmeri); ImGui::NextColumn();
            ImGui::Checkbox("Shrines##mShrine", &m_settings.MechShrine); ImGui::NextColumn();
            ImGui::Checkbox("Strongboxes##mSb", &m_settings.MechStrongbox); ImGui::NextColumn();
            if (ImGui::Checkbox("Vaal Ruins##mTemple", &m_settings.MechTemple)) m_tgtCachedForArea = false;
            ImGui::NextColumn();
            if (ImGui::Checkbox("Runestones##mRune", &m_settings.MechRunestone)) m_tgtCachedForArea = false;
            ImGui::NextColumn();
            ImGui::Checkbox("Sekhemas Water##mSekh", &m_settings.MechSekhemas);
            ImGui::Columns(1);
            ImGui::Separator();
            ImGui::Checkbox("Normal Monsters##mNorm", &m_settings.ShowNormalMonsters); ImGui::SameLine();
            ImGui::Checkbox("Magic Monsters##mMagic", &m_settings.ShowMagicMonsters); ImGui::SameLine();
            ImGui::Checkbox("Rare Monsters##mRare", &m_settings.ShowRareMonsters);
            ImGui::SliderFloat("Monster radius##mRad", &m_settings.MonsterRadarRadius, 40.0f, 300.0f, "%.0f");
            ImGui::SliderFloat("Monster icon scale##mScale", &m_settings.MonsterIconScale, 0.2f, 2.5f, "%.2f");
            ImGui::EndDisabled();
        }


/*
        static std::string debugUiDump;
        if (ImGui::Button("Scan Visible UI")) {
            debugUiDump.clear();
            std::function<void(uintptr_t, int)> scan = [&](uintptr_t node, int depth) {
                if (!node || depth > 3 || !ctx()->Ui.IsVisible(node)) return;
                const std::string id = ctx()->Ui.GetStringId(node);
                if (!id.empty()) {
                    debugUiDump += id + "\n";
                }
                for (const auto child : ctx()->Ui.GetChildren(node)) {
                    scan(child, depth + 1);
                }
                };
            scan(ctx()->Ui.GetGameUiRoot(), 0);
        }
        if (!debugUiDump.empty()) {
            ImGui::InputTextMultiline("##uidump", debugUiDump.data(), debugUiDump.size() + 1,
                ImVec2(-1.0f, 120.0f), ImGuiInputTextFlags_ReadOnly);
        }
*/


    }



    PathRadarSettings m_settings;
    TgtDatabase m_tgtDb;
    MapTexture m_mapTexture;
    PluginSDK::WalkableGridHandle m_walkGrid;
    PluginSDK::HeightGridHandle m_heightGrid;
    std::string m_lastAreaHash;
    std::string m_lastAreaId;
    std::unordered_map<std::string, std::unordered_set<std::string>> m_reachedByArea;

    std::unordered_map<std::string, std::vector<GridPos>> m_pathCache;
    std::mutex m_cacheMutex;
    std::thread m_workerThread;
    std::atomic<bool> m_workerRunning{ false };
    int64_t m_nextRecomputeMs = 0;
    GridPos m_lastPathfindPos{ -9999.0f, -9999.0f };
    size_t m_lastTargetCount = 0;
    int64_t m_nextFullRecomputeMs = 0;
    IconAtlas m_atlas;
};

} // namespace

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() {
    return new PathRadarPlugin();
}

extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* p) {
    delete p;
}

POEFIXER_PLUGIN_INFO(
    "PathRadar",
    "Path Radar",
    "1.2.1",
    "Custom",
    "Draws terrain border texture and A* paths to exits, stairs, and bosses."
)

