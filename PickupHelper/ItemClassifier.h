#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace PickupHelper {

    // Содержит логику регистронезависимого хеширования, сравнения и класс ItemClassifier 
    // для определения категорий предметов по путям вида Metadata/Items/... с маппингом псевдонимов.
    class ItemClassifier {
    public:
        static inline const std::vector<std::string> CuratedCategories = {
            "Currency", "Gems", "Waystones", "Tablets", "SoulCores",
            "Djinn Barya (Trial of Sekhemas)", "Ultimatum (Chaos Trials)", "Breach",
            "Expedition", "Armours", "Weapons", "Rings", "Amulets", "Belts", "Flasks",
            "Jewels", "Quivers"
        };

        static std::string CategoryOf(std::string_view path);
    };

} // namespace PickupHelper
