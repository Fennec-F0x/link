#pragma once
#include <iterator>

inline constexpr PluginSDK::I18n::Entry kPluginLangEn[] = {
    { "btn_reload_tgt", "Reload TGT files" },
    { "chk_draw_map", "Draw map border texture" },
    { "chk_hide_reached", "Hide reached targets" },
    { "chk_show_paths", "Enable pathfinding" },
    { "chk_smooth_path", "Show smoothed A* path" },
    { "chk_straight_line", "Show direct line-of-sight arrow" },
    { "chk_tgt_labels", "Show TGT text labels" },
    { "chk_track_bosses", "Unique & pinnacle bosses" },
    { "chk_track_tgt_boss", "Boss arenas (TGT)" },
    { "chk_track_tgt_important", "Important campaign/map POIs (TGT)" },
    { "chk_track_tgt_stairs", "Stairs (TGT)" },
    { "chk_track_transitions", "Area transitions (exits)" },
    { "col_map_border", "Border color" },
    { "sec_map", "Walkable Map" },
    { "sec_map_help", "Renders the terrain border texture projected onto the large map." },
    { "sec_paths", "Pathfinding (Exits & Bosses)" },
    { "sec_paths_help", "Finds and draws smoothed A* paths to exits, stairs, boss arenas, and unique bosses." },
    { "sec_targets", "Target Sources" },
    { "sld_line_thick", "Line thickness" },
    { "sld_reached_dist", "Reached distance (grid)" },
    { "tip_draw_map", "Draws terrain walls and borders as a single DirectX 11 texture." },
};

inline const PluginSDK::I18n::EmbeddedEnglish g_pluginLangEn{
    kPluginLangEn,
    std::size(kPluginLangEn)
};
