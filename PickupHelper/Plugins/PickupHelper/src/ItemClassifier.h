#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace PickupHelper {


    class ItemClassifier {
    public:
        static inline const std::vector<std::string> CuratedCategories = {
            "Currency", "Gems", "Waystones", "Tablets", "SoulCores",
            "Djinn Barya (Trial of Sekhemas)", "Ultimatum (Chaos Trials)", "Breach",
            "Expedition", "Armours", "Weapons", "Rings", "Amulets", "Belts", "Flasks",
            "Jewels", "Quivers"
        };

        static std::string CategoryOf(std::string_view path) {
            constexpr std::string_view prefix = "Metadata/Items/";
            if (!path.starts_with(prefix)) return {};
            auto rest = path.substr(prefix.size());
            auto slash = rest.find('/');
            std::string seg(slash != std::string_view::npos ? rest.substr(0, slash) : rest);

            if (seg == "TowerAugment") return "Tablets";
            if (seg == "Brequel") return "Breach";
            if (seg == "Ultimatum") return "Ultimatum (Chaos Trials)";
            if (seg == "Sanctum") return "Djinn Barya (Trial of Sekhemas)";
            return seg;
        }

    };

} // namespace PickupHelper
