#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>

namespace PickupHelper {

    struct CaseInsensitiveLess {
        bool operator()(const std::string& a, const std::string& b) const {
            return std::lexicographical_compare(
                a.begin(), a.end(), b.begin(), b.end(),
                [](unsigned char c1, unsigned char c2) {
                    return std::tolower(c1) < std::tolower(c2);
                });
        }
    };

        // ... поля настроек клавиш, дистанции, задержек и категорий предметов ...
        struct PickupHelperSettings {
            bool RequireHoldKey = true;
            int PickupHoldKey = 0x74; // VK_F5
            int AddHoveredKey = 0x2D; // VK_INSERT
            bool BlockWhenLargePanelOpen = true;
            int MaxPickupDistance = 50;
            int ScansPerSecond = 30;


            int MinPickupDelayMs = 5;
            int MaxPickupDelayMs = 150;
            int ClickCooldownMs = 120;
            int SameItemCooldownMs = 600;

            bool PickupNormal = false;
            bool PickupMagic = false;
            bool PickupRare = false;
            bool PickupUnique = false;
            bool ShowDebugWindow = false;

            std::set<std::string, CaseInsensitiveLess> EnabledCategories = {
    "Currency", "Gems", "Tablets", "Waystones", "SoulCores",
    "Djinn Barya (Trial of Sekhemas)", "Ultimatum (Chaos Trials)",
    "Breach", "Jewels"
            };
            std::set<std::string, CaseInsensitiveLess> KnownCategories;
            std::map<std::string, std::string, CaseInsensitiveLess> Whitelist;

            static std::string Escape(const std::string& s) {
                std::string out;
                for (char c : s) {
                    if (c == '"' || c == '\\') out += '\\';
                    out += c;
                }
                return out;
            }

            void Save(const std::filesystem::path& dir) const {
                std::filesystem::path p = dir / "config" / "settings.json";
                std::error_code ec;
                std::filesystem::create_directories(p.parent_path(), ec);
                std::ofstream f(p);
                if (!f.is_open()) return;

                f << "{\n"
                    << "  \"RequireHoldKey\": " << (RequireHoldKey ? "true" : "false") << ",\n"
                    << "  \"PickupHoldKey\": " << PickupHoldKey << ",\n"
                    << "  \"AddHoveredKey\": " << AddHoveredKey << ",\n"
                    << "  \"BlockWhenLargePanelOpen\": " << (BlockWhenLargePanelOpen ? "true" : "false") << ",\n"
                    << "  \"MaxPickupDistance\": " << MaxPickupDistance << ",\n"
                    << "  \"MinPickupDelayMs\": " << MinPickupDelayMs << ",\n"
                    << "  \"MaxPickupDelayMs\": " << MaxPickupDelayMs << ",\n"
                    << "  \"ClickCooldownMs\": " << ClickCooldownMs << ",\n"
                    << "  \"SameItemCooldownMs\": " << SameItemCooldownMs << ",\n"
                    << "  \"PickupNormal\": " << (PickupNormal ? "true" : "false") << ",\n"
                    << "  \"PickupMagic\": " << (PickupMagic ? "true" : "false") << ",\n"
                    << "  \"PickupRare\": " << (PickupRare ? "true" : "false") << ",\n"
                    << "  \"PickupUnique\": " << (PickupUnique ? "true" : "false") << ",\n"
                    << "  \"ScansPerSecond\": " << ScansPerSecond << ",\n"
                    << "  \"ShowDebugWindow\": " << (ShowDebugWindow ? "true" : "false") << ",\n";
                auto writeSet = [&](const char* key, const auto& items, bool comma) {
                    f << "  \"" << key << "\": [";
                    bool first = true;
                    for (const auto& item : items) {
                        if (!first) f << ", ";
                        f << "\"" << Escape(item) << "\"";
                        first = false;
                    }
                    f << "]" << (comma ? ",\n" : "\n");
                    };

                writeSet("EnabledCategories", EnabledCategories, true);
                writeSet("KnownCategories", KnownCategories, true);

                f << "  \"Whitelist\": {\n";
                bool first = true;
                for (const auto& [k, v] : Whitelist) {
                    if (!first) f << ",\n";
                    f << "    \"" << Escape(k) << "\": \"" << Escape(v) << "\"";
                    first = false;
                }
                f << "\n  }\n}\n";
            }


            void Load(const std::filesystem::path& dir) {
                std::ifstream f(dir / "config" / "settings.json");
                if (!f.is_open()) return;
                std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

                auto getBool = [&](const std::string& k, bool& out) {
                    auto p = s.find("\"" + k + "\":");
                    if (p == std::string::npos) return;
                    auto v = s.find_first_not_of(" \t\r\n:", p + k.size() + 2);
                    if (v != std::string::npos) out = (s.compare(v, 4, "true") == 0);
                    };
                auto getInt = [&](const std::string& k, int& out) {
                    auto p = s.find("\"" + k + "\":");
                    if (p == std::string::npos) return;
                    auto v = s.find_first_not_of(" \t\r\n:", p + k.size() + 2);
                    if (v != std::string::npos) out = std::stoi(s.substr(v));
                    };


                getBool("RequireHoldKey", RequireHoldKey);
                getInt("PickupHoldKey", PickupHoldKey);
                getInt("AddHoveredKey", AddHoveredKey);
                getBool("BlockWhenLargePanelOpen", BlockWhenLargePanelOpen);
                getInt("MaxPickupDistance", MaxPickupDistance);
                getInt("MinPickupDelayMs", MinPickupDelayMs);
                getInt("MaxPickupDelayMs", MaxPickupDelayMs);
                getInt("ClickCooldownMs", ClickCooldownMs);
                getInt("SameItemCooldownMs", SameItemCooldownMs);
                getBool("PickupNormal", PickupNormal);
                getBool("PickupMagic", PickupMagic);
                getBool("PickupRare", PickupRare);
                getBool("PickupUnique", PickupUnique);
                getBool("ShowDebugWindow", ShowDebugWindow);
                getInt("ScansPerSecond", ScansPerSecond);

                auto readJsonStr = [&](size_t& pos, size_t limit, std::string& out) -> bool {
                    auto q1 = s.find('"', pos);
                    if (q1 == std::string::npos || q1 >= limit) return false;
                    out.clear();
                    for (size_t j = q1 + 1; j < limit; ++j) {
                        if (s[j] == '\\' && j + 1 < limit) { out += s[++j]; continue; }
                        if (s[j] == '"') { pos = j + 1; return true; }
                        out += s[j];
                    }
                    return false;
                    };


                auto parseSet = [&](const std::string& key, auto& outSet, bool clearFirst) {
                    auto p = s.find("\"" + key + "\":");
                    if (p == std::string::npos) return;
                    auto b1 = s.find('[', p), b2 = s.find(']', b1);
                    if (b1 == std::string::npos || b2 == std::string::npos) return;
                    if (clearFirst) outSet.clear();
                    for (size_t i = b1 + 1; i < b2; ) {
                        auto q1 = s.find('"', i); if (q1 == std::string::npos || q1 >= b2) break;
                        auto q2 = s.find('"', q1 + 1); if (q2 == std::string::npos || q2 >= b2) break;
                        outSet.insert(s.substr(q1 + 1, q2 - q1 - 1));
                        i = q2 + 1;
                    }
                    };
                parseSet("EnabledCategories", EnabledCategories, true);
                parseSet("KnownCategories", KnownCategories, false);

                auto wp = s.find("\"Whitelist\":");
                if (wp != std::string::npos) {
                    auto b1 = s.find('{', wp), b2 = s.find('}', b1);
                    for (size_t i = b1 + 1; b1 != std::string::npos && b2 != std::string::npos && i < b2; ) {
                        auto k1 = s.find('"', i); if (k1 == std::string::npos || k1 >= b2) break;
                        auto k2 = s.find('"', k1 + 1); if (k2 == std::string::npos || k2 >= b2) break;
                        auto v1 = s.find('"', k2 + 1); if (v1 == std::string::npos || v1 >= b2) break;
                        auto v2 = s.find('"', v1 + 1); if (v2 == std::string::npos || v2 >= b2) break;
                        Whitelist[s.substr(k1 + 1, k2 - k1 - 1)] = s.substr(v1 + 1, v2 - v1 - 1);
                        i = v2 + 1;
                    }
                }

            }
};

} // namespace PickupHelper
