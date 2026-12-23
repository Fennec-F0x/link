// PluginSDK.h — C++ wrapper for writing POEFixer plugins (SDK v6).
//
// Writing a plugin:
//   1. Subclass PluginSDK::Plugin, implement GetName() plus the hooks you need
//      (OnEnable / DrawUI / DrawSettings / SaveSettings).
//   2. Export a factory + deleter from your DLL:
//        extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin()            { return new MyPlugin(); }
//        extern "C" PLUGIN_API void               DestroyPlugin(Plugin* p)  { delete p; }
//      (PluginSDK_AttachHost is emitted for you when PLUGIN_EXPORTS is defined.)
//   2b. Describe the plugin ONCE, in one .cpp, after including imgui.h and this
//      header, at global scope, string literals only, one argument per line
//      (the publish tool reads it):
//        POEFIXER_PLUGIN_INFO(
//            "MyPlugin",                        // id = folder name = DLL name, [A-Za-z0-9_]
//            "My Plugin",                       // display name (UTF-8)
//            "1.0.0",                           // X.Y.Z: X 1-3 digits, Y and Z one digit
//            "Your Name",                       // author (UTF-8)
//            "One short sentence: what a player gets from it.")   // <= 200 bytes
//      It emits the PluginSDK_GetInfo export the host checks BEFORE CreatePlugin
//      (and fills ImGui's word-wrap tables in the plugin's own ImGui copy at load);
//      a DLL without it is refused as built for an older POE2Fixer. The plugin
//      itself may call PluginSDK_GetInfo() (e.g. to show its own version).
//      For a consistent settings look, see PluginUi.h (cards, label columns, tips).
//      For your texts in the program's language, see PluginI18n.h (lang/<code>.json, I18n::Tr).
//   3. Build as an x64 DLL with PLUGIN_EXPORTS defined; drop it in Plugins/<Name>/.
//
// Inside the plugin, reach the host through ctx(): ctx()->Game.GetSnapshot(),
// ctx()->Entities.Enumerate(...), etc. Returned values are per-call copies and
// their std::string fields are already materialized (safe to keep). To draw,
// set ImGui's context from ctx()->ImGuiContext at every entry point that draws:
// DrawUI and DrawSettings may run in two different contexts (see
// PluginSDK_BindImGui below).
#pragma once

#include "PluginAbi.h"
#include "PluginI18n.h"   // I18n::Tr / TrF / TrId: the plugin's texts follow the program language

#include <cstdint>
#include <string>
#include <vector>
#include <optional>
#include <functional>
#include <map>
#include <utility>
#include <filesystem>
#include <Windows.h>

// dllexport while building the plugin (define PLUGIN_EXPORTS), dllimport elsewhere.
#ifdef PLUGIN_EXPORTS
    #define PLUGIN_API __declspec(dllexport)
#else
    #define PLUGIN_API __declspec(dllimport)
#endif

// ---------------------------------------------------------------------------
// Plugin info (POEFIXER_PLUGIN_INFO) — see PluginInfoAbi in PluginAbi.h.
// ---------------------------------------------------------------------------
namespace PluginSDK::detail {

constexpr bool IsAsciiDigit(char c) { return c >= '0' && c <= '9'; }

// "X.Y.Z": X is 1-3 digits without a leading zero (0 itself is fine), Y and Z
// exactly one digit each; nothing before, after or between (no spaces, no
// suffix). The host's PluginVersion::Parse applies the same rule
// (tools/plugin_version_test checks both against one table).
constexpr bool IsValidPluginVersion(const char* s) {
    if (!s) return false;
    int i = 0;
    int majorDigits = 0;
    while (IsAsciiDigit(s[i])) { ++i; ++majorDigits; }
    if (majorDigits < 1 || majorDigits > 3) return false;
    if (majorDigits > 1 && s[0] == '0') return false;
    if (s[i] != '.' || !IsAsciiDigit(s[i + 1]) || s[i + 2] != '.') return false;
    if (!IsAsciiDigit(s[i + 3]) || s[i + 4] != '\0') return false;
    return true;
}

// id = folder name = DLL base name: 1-64 characters of [A-Za-z0-9_].
constexpr bool IsValidPluginId(const char* s) {
    if (!s || !s[0]) return false;
    int n = 0;
    for (; s[n]; ++n) {
        const char c = s[n];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || IsAsciiDigit(c) || c == '_';
        if (!ok || n >= 64) return false;
    }
    return true;
}

constexpr unsigned StringBytes(const char* s) {
    unsigned n = 0;
    while (s && s[n]) ++n;
    return n;
}

// Resolves IMGUI_VERSION_NUM inside POEFIXER_PLUGIN_INFO when imgui.h was NOT
// included before the macro, so the macro fails with a readable static_assert
// instead of an unknown identifier. Declared only while the ImGui macro is
// still undefined (otherwise the line itself would be macro-expanded).
namespace imgui_probe {
#ifndef IMGUI_VERSION_NUM
inline constexpr int IMGUI_VERSION_NUM = 0;
#endif
}

} // namespace PluginSDK::detail

// The plugin's info block, emitted by POEFIXER_PLUGIN_INFO. Declared here so
// plugin code can read its own info (PluginSDK_GetInfo()->version).
extern "C" PLUGIN_API const PluginInfoAbi* PluginSDK_GetInfo();

// Use exactly once per plugin, at global scope in one .cpp, after including
// imgui.h and PluginSDK.h. String literals only, one argument per line.
#define POEFIXER_PLUGIN_INFO(PLUGIN_ID, PLUGIN_NAME, PLUGIN_VERSION, PLUGIN_AUTHOR, PLUGIN_DESCRIPTION)    \
    static_assert(::PluginSDK::detail::IsValidPluginId("" PLUGIN_ID),                                     \
        "POEFIXER_PLUGIN_INFO: the id must be 1-64 characters of A-Z, a-z, 0-9 and _ "                   \
        "(it equals the plugin folder and DLL name)");                                                    \
    static_assert(::PluginSDK::detail::StringBytes("" PLUGIN_NAME) > 0,                                   \
        "POEFIXER_PLUGIN_INFO: the display name must not be empty");                                      \
    static_assert(::PluginSDK::detail::IsValidPluginVersion("" PLUGIN_VERSION),                           \
        "POEFIXER_PLUGIN_INFO: the version must be X.Y.Z (X 1-3 digits, Y and Z exactly one digit)");     \
    static_assert(::PluginSDK::detail::StringBytes("" PLUGIN_DESCRIPTION) <= 200,                         \
        "POEFIXER_PLUGIN_INFO: the description must be at most 200 bytes");                               \
    extern "C" PLUGIN_API const PluginInfoAbi* PluginSDK_GetInfo() {                                      \
        using namespace ::PluginSDK::detail::imgui_probe;                                                 \
        static_assert(IMGUI_VERSION_NUM > 0,                                                              \
            "POEFIXER_PLUGIN_INFO: include imgui.h before this macro (it records IMGUI_VERSION_NUM)");    \
        static const PluginInfoAbi info = {                                                               \
            static_cast<uint32_t>(sizeof(PluginInfoAbi)),                                                 \
            static_cast<uint32_t>(PLUGIN_INFO_ABI_VERSION),                                               \
            static_cast<int32_t>(PLUGIN_SDK_VERSION),                                                     \
            static_cast<int32_t>(IMGUI_VERSION_NUM),                                                      \
            "" PLUGIN_ID, "" PLUGIN_NAME, "" PLUGIN_VERSION, "" PLUGIN_AUTHOR, "" PLUGIN_DESCRIPTION };   \
        return &info;                                                                                     \
    }                                                                                                     \
    /* The host binds this plugin's ImGui before DrawUI / DrawSettings, which may run */                  \
    /* in two contexts (Separate menu window): ctx()->ImGuiContext and this DLL's own */                  \
    /* current context both follow (declaration and rules next to PluginSDK_AttachHost). */               \
    extern "C" PLUGIN_API void PluginSDK_BindImGui(::PluginSDK::Plugin* plugin, void* imguiContext) {    \
        ::PluginSDK::I18n::Detail::OnBind();                                                              \
        ::PluginSDK_SetImGuiContextField(plugin, imguiContext);                                           \
        if (imguiContext) ImGui::SetCurrentContext(static_cast<ImGuiContext*>(imguiContext));             \
    }                                                                                                     \
    /* ImGui 1.93 fills its word-wrap character tables only when a font atlas is */                       \
    /* built; the plugin's own ImGui copy draws with the host's atlas and never  */                       \
    /* builds one, so every wrapped text would break mid-word. Fill them once at */                       \
    /* DLL load (a pure static-table fill, no ImGui context needed). Same        */                       \
    /* signature as imgui_internal.h, so a plugin need not include it.           */                       \
    void ImTextInitClassifiers();                                                                         \
    namespace {                                                                                           \
    struct PoeFixerPluginTextClassifiers {                                                                \
        PoeFixerPluginTextClassifiers() { ::ImTextInitClassifiers(); }                                    \
    };                                                                                                    \
    const PoeFixerPluginTextClassifiers g_poefixerPluginTextClassifiers;                                  \
    }

namespace PluginSDK {

// Strongly-typed mirrors of the Psdk* ABI enums in PluginAbi.h.
enum class EntityType : int32_t {
    Unidentified      = PSDK_ENTITY_TYPE_UNIDENTIFIED,
    Chest             = PSDK_ENTITY_TYPE_CHEST,
    NPC               = PSDK_ENTITY_TYPE_NPC,
    Player            = PSDK_ENTITY_TYPE_PLAYER,
    Shrine            = PSDK_ENTITY_TYPE_SHRINE,
    Monster           = PSDK_ENTITY_TYPE_MONSTER,
    DeliriumBomb      = PSDK_ENTITY_TYPE_DELIRIUM_BOMB,
    DeliriumSpawner   = PSDK_ENTITY_TYPE_DELIRIUM_SPAWNER,
    OtherImportant    = PSDK_ENTITY_TYPE_OTHER_IMPORTANT,
    Item              = PSDK_ENTITY_TYPE_ITEM,
    Renderable        = PSDK_ENTITY_TYPE_RENDERABLE,
    AreaTransition    = PSDK_ENTITY_TYPE_AREA_TRANSITION,
    ExpeditionMarker  = PSDK_ENTITY_TYPE_EXPEDITION_MARKER,
    ExpeditionRemnant = PSDK_ENTITY_TYPE_EXPEDITION_REMNANT,
    AzmeriWisp        = PSDK_ENTITY_TYPE_AZMERI_WISP,
};

enum class EntitySubtype : int32_t {
    Unidentified        = PSDK_ENTITY_SUBTYPE_UNIDENTIFIED,
    None                = PSDK_ENTITY_SUBTYPE_NONE,
    PlayerSelf          = PSDK_ENTITY_SUBTYPE_PLAYER_SELF,
    PlayerOther         = PSDK_ENTITY_SUBTYPE_PLAYER_OTHER,
    ChestMagic          = PSDK_ENTITY_SUBTYPE_CHEST_MAGIC,
    ChestRare           = PSDK_ENTITY_SUBTYPE_CHEST_RARE,
    ExpeditionChest     = PSDK_ENTITY_SUBTYPE_EXPEDITION_CHEST,
    BreachChest         = PSDK_ENTITY_SUBTYPE_BREACH_CHEST,
    Strongbox           = PSDK_ENTITY_SUBTYPE_STRONGBOX,
    JewellerStrongbox   = PSDK_ENTITY_SUBTYPE_JEWELLER_STRONGBOX,
    ResearcherStrongbox = PSDK_ENTITY_SUBTYPE_RESEARCHER_STRONGBOX,
    LargeStrongbox      = PSDK_ENTITY_SUBTYPE_LARGE_STRONGBOX,
    OmenChest           = PSDK_ENTITY_SUBTYPE_OMEN_CHEST,
    SpecialNPC          = PSDK_ENTITY_SUBTYPE_SPECIAL_NPC,
    POIMonster          = PSDK_ENTITY_SUBTYPE_POI_MONSTER,
    PinnacleBoss        = PSDK_ENTITY_SUBTYPE_PINNACLE_BOSS,
    WorldItem           = PSDK_ENTITY_SUBTYPE_WORLD_ITEM,
    InventoryItem       = PSDK_ENTITY_SUBTYPE_INVENTORY_ITEM,
};

enum class EntityState : int32_t {
    None               = PSDK_ENTITY_STATE_NONE,
    Useless            = PSDK_ENTITY_STATE_USELESS,
    PlayerLeader       = PSDK_ENTITY_STATE_PLAYER_LEADER,
    MonsterFriendly    = PSDK_ENTITY_STATE_MONSTER_FRIENDLY,
    PinnacleBossHidden = PSDK_ENTITY_STATE_PINNACLE_BOSS_HIDDEN,
};

enum class NearbyZone : int32_t {
    None        = PSDK_NEARBY_NONE,
    InnerCircle = PSDK_NEARBY_INNER_CIRCLE,
    OuterCircle = PSDK_NEARBY_OUTER_CIRCLE,
    Far         = PSDK_NEARBY_FAR,
};

enum class GameState : int32_t {
    AreaLoading       = PSDK_GAME_STATE_AREA_LOADING,
    ChangePassword    = PSDK_GAME_STATE_CHANGE_PASSWORD,
    Credits           = PSDK_GAME_STATE_CREDITS,
    Escape            = PSDK_GAME_STATE_ESCAPE,
    InGame            = PSDK_GAME_STATE_IN_GAME,
    PreGame           = PSDK_GAME_STATE_PRE_GAME,
    Login             = PSDK_GAME_STATE_LOGIN,
    Waiting           = PSDK_GAME_STATE_WAITING,
    CreateCharacter   = PSDK_GAME_STATE_CREATE_CHARACTER,
    SelectCharacter   = PSDK_GAME_STATE_SELECT_CHARACTER,
    DeleteCharacter   = PSDK_GAME_STATE_DELETE_CHARACTER,
    Loading           = PSDK_GAME_STATE_LOADING,
    NotLoaded         = PSDK_GAME_STATE_NOT_LOADED,
    Unknown           = PSDK_GAME_STATE_UNKNOWN,
};

enum class EventKind : int32_t {
    AreaChange   = PSDK_EVENT_AREA_CHANGE,
    Frame        = PSDK_EVENT_FRAME,
    GameAttached = PSDK_EVENT_GAME_ATTACHED,
    GameDetached = PSDK_EVENT_GAME_DETACHED,
};

enum class ModKind : int32_t {
    Implicit  = PSDK_MOD_KIND_IMPLICIT,
    Explicit  = PSDK_MOD_KIND_EXPLICIT,
    Enchant   = PSDK_MOD_KIND_ENCHANT,
    Hellscape = PSDK_MOD_KIND_HELLSCAPE,
    Crucible  = PSDK_MOD_KIND_CRUCIBLE,
};

enum class StatSource : int32_t {
    Items = PSDK_STAT_SOURCE_ITEMS,
    Buffs = PSDK_STAT_SOURCE_BUFFS,
};

// Host services — instances live on Context; reach them via ctx() in a Plugin.
class GameService;
class EntitiesService;
class ComponentsService;
class InventoryService;
class UiService;
class RenderService;
class TerrainService;
class MemoryService;
class LogService;
class EventsService;
class OverlayService;
class FlasksService;
class PricesService;
class RuneshapeService;
class AtlasService;
class SekhemaService;
class Plugin;
struct Context;

// Copy a host-owned string/wstring (by address) into an owned value. The
// wrapper structs below call these for you, so their std::string fields are
// already resolved and safe to keep past the call.
inline std::string FetchString(uintptr_t addr, const HostAbi* abi) {
    if (!addr || !abi || !abi->memory.read_string) return {};
    size_t needed = abi->memory.read_string(addr, nullptr, 0);
    if (needed <= 1) return {};
    std::string s;
    s.resize(needed - 1);
    abi->memory.read_string(addr, s.data(), needed);
    return s;
}

inline std::wstring FetchWString(uintptr_t addr, const HostAbi* abi) {
    if (!addr || !abi || !abi->memory.read_wstring) return {};
    size_t needed = abi->memory.read_wstring(addr, nullptr, 0);
    if (needed <= 1) return {};
    std::wstring s;
    s.resize(needed - 1);
    abi->memory.read_wstring(addr, s.data(), needed);
    return s;
}

// Like FetchWString but narrows to std::string. Intended for ASCII-only internal
// identifiers (dat Ids/paths such as "ShockedGround" or "ground_fire_burn_white");
// any non-ASCII code unit becomes '?'. Use FetchWString when full Unicode matters.
inline std::string FetchWStringNarrow(uintptr_t addr, const HostAbi* abi) {
    std::wstring w = FetchWString(addr, abi);
    std::string s;
    s.reserve(w.size());
    for (wchar_t c : w) s.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    return s;
}

// ---------------------------------------------------------------------------
// Owned views of the ABI PODs. Each ::FromAbi() copies out of the host struct
// and resolves string addresses, so instances are self-contained and safe to
// store. Field meanings match the matching *Abi struct in PluginAbi.h.
// ---------------------------------------------------------------------------

struct Vital {
    int   Current = 0;
    int   Total = 0;
    int   ReservedFlat = 0;
    int   ReservedPercent = 0;
    float Regeneration = 0.f;
    bool  Valid = false;

    static Vital FromAbi(const VitalAbi& a) {
        Vital v;
        v.Current         = a.current;
        v.Total           = a.total;
        v.ReservedFlat    = a.reserved_flat;
        v.ReservedPercent = a.reserved_percent;
        v.Regeneration    = a.regeneration;
        v.Valid           = a.valid != 0;
        return v;
    }
};

struct Life {
    Vital     Health;
    Vital     Mana;
    Vital     EnergyShield;
    uintptr_t Address = 0;
    uintptr_t OwnerAddress = 0;
    bool      Valid = false;

    static Life FromAbi(const LifeAbi& a) {
        Life l;
        l.Health       = Vital::FromAbi(a.health);
        l.Mana         = Vital::FromAbi(a.mana);
        l.EnergyShield = Vital::FromAbi(a.energy_shield);
        l.Address      = a.address;
        l.OwnerAddress = a.owner_address;
        l.Valid        = a.valid != 0;
        return l;
    }
};

struct Render {
    float     WorldX = 0, WorldY = 0, WorldZ = 0;
    float     ModelBoundsX = 0, ModelBoundsY = 0, ModelBoundsZ = 0;
    float     TerrainHeight = 0;
    uintptr_t Address = 0;
    uintptr_t OwnerAddress = 0;
    bool      Valid = false;

    static Render FromAbi(const RenderAbi& a) {
        Render r;
        r.WorldX        = a.world_x;
        r.WorldY        = a.world_y;
        r.WorldZ        = a.world_z;
        r.ModelBoundsX  = a.model_bounds_x;
        r.ModelBoundsY  = a.model_bounds_y;
        r.ModelBoundsZ  = a.model_bounds_z;
        r.TerrainHeight = a.terrain_height;
        r.Address       = a.address;
        r.OwnerAddress  = a.owner_address;
        r.Valid         = a.valid != 0;
        return r;
    }
};

struct Positioned {
    int       Reaction = 0;
    bool      IsFriendly = false;
    uintptr_t Address = 0;
    uintptr_t OwnerAddress = 0;
    bool      Valid = false;

    static Positioned FromAbi(const PositionedAbi& a) {
        Positioned p;
        p.Reaction     = a.reaction;
        p.IsFriendly   = a.is_friendly != 0;
        p.Address      = a.address;
        p.OwnerAddress = a.owner_address;
        p.Valid        = a.valid != 0;
        return p;
    }
};

struct Targetable {
    bool IsTargetable = false;
    bool IsHighlightable = false;
    bool IsTargetedByPlayer = false;
    bool HiddenFromPlayer = false;
    bool MeetsQuestState = false;
    bool MeetsItemRequirements = false;
    bool Valid = false;

    static Targetable FromAbi(const TargetableAbi& a) {
        Targetable t;
        t.IsTargetable          = a.is_targetable != 0;
        t.IsHighlightable       = a.is_highlightable != 0;
        t.IsTargetedByPlayer    = a.is_targeted_by_player != 0;
        t.HiddenFromPlayer      = a.hidden_from_player != 0;
        t.MeetsQuestState       = a.meets_quest_state != 0;
        t.MeetsItemRequirements = a.meets_item_requirements != 0;
        t.Valid                 = a.valid != 0;
        return t;
    }
};

struct Chest {
    bool IsOpened = false;
    bool IsLabelVisible = false;
    bool Valid = false;

    static Chest FromAbi(const ChestAbi& a) {
        Chest c;
        c.IsOpened       = a.is_opened != 0;
        c.IsLabelVisible = a.is_label_visible != 0;
        c.Valid          = a.valid != 0;
        return c;
    }
};

struct Shrine {
    bool IsUsed = false;
    bool Valid = false;

    static Shrine FromAbi(const ShrineAbi& a) {
        Shrine s;
        s.IsUsed = a.is_used != 0;
        s.Valid  = a.valid != 0;
        return s;
    }
};

struct Stack {
    int  CurrentSize = 0;
    int  MaxSize = 0;
    bool Valid = false;

    static Stack FromAbi(const StackAbi& a) {
        Stack s;
        s.CurrentSize = a.current_size;
        s.MaxSize     = a.max_size;
        s.Valid       = a.valid != 0;
        return s;
    }
};

struct Charges {
    int  Current = 0;
    int  PerUseCharges = 0;
    bool Valid = false;

    static Charges FromAbi(const ChargesAbi& a) {
        Charges c;
        c.Current       = a.current;
        c.PerUseCharges = a.per_use_charges;
        c.Valid         = a.valid != 0;
        return c;
    }
};

struct Player {
    std::string Name;          // character name, UTF-8 (host 347+)
    uint32_t    Xp = 0;
    uint8_t     Level = 0;
    bool        Valid = false;

    static Player FromAbi(const PlayerAbi& a, const HostAbi* abi) {
        Player p;
        p.Xp    = a.xp;
        p.Level = a.level;
        p.Valid = a.valid != 0;
        p.Name  = FetchString(a.name_addr, abi);
        return p;
    }
};

struct Animated {
    std::string Path;
    uint32_t    Id = 0;
    bool        Valid = false;

    static Animated FromAbi(const AnimatedAbi& a, const HostAbi* abi) {
        Animated an;
        an.Id    = a.id;
        an.Valid = a.valid != 0;
        an.Path  = FetchString(a.path_addr, abi);
        return an;
    }
};

struct Transitionable {
    int16_t CurrentState = 0;
    bool    Valid = false;

    static Transitionable FromAbi(const TransitionableAbi& a) {
        Transitionable t;
        t.CurrentState = a.current_state;
        t.Valid        = a.valid != 0;
        return t;
    }
};

struct TriggerableBlockage {
    bool IsClosed = false;
    bool IsBlocked = false;
    bool Valid = false;

    static TriggerableBlockage FromAbi(const TriggerableBlockageAbi& a) {
        TriggerableBlockage t;
        t.IsClosed  = a.is_closed != 0;
        t.IsBlocked = a.is_blocked != 0;
        t.Valid     = a.valid != 0;
        return t;
    }
};

struct MinimapIcon {
    uintptr_t DatRowAddress = 0;
    bool      Valid = false;

    static MinimapIcon FromAbi(const MinimapIconAbi& a) {
        MinimapIcon m;
        m.DatRowAddress = a.dat_row_addr;
        m.Valid         = a.valid != 0;
        return m;
    }
};

struct StateMachine {
    int       StatesCount = 0;
    uintptr_t StatesPtr = 0;
    bool      Valid = false;

    static StateMachine FromAbi(const StateMachineAbi& a) {
        StateMachine s;
        s.StatesCount = a.states_count;
        s.StatesPtr   = a.states_ptr;
        s.Valid       = a.valid != 0;
        return s;
    }
};

struct Base {
    std::string BaseTypeName;   // localized display name, UTF-8 (host 347+; '?' per non-ASCII char before)
    uint8_t     Width = 0;
    uint8_t     Height = 0;
    bool        Valid = false;

    static Base FromAbi(const BaseAbi& a, const HostAbi* abi) {
        Base b;
        b.Width        = a.width;
        b.Height       = a.height;
        b.Valid        = a.valid != 0;
        b.BaseTypeName = FetchString(a.base_type_name_addr, abi);
        return b;
    }
};

struct Mods {
    bool IsIdentified = false;
    bool IsCorrupted = false;
    bool IsSplit = false;
    bool IsMirrored = false;
    bool IsRelic = false;
    bool IsSynthesised = false;
    int  Rarity = 0;
    int  ItemLevel = 0;
    int  RequiredLevel = 0;
    int  CraftedModCount = 0;
    bool Valid = false;

    static Mods FromAbi(const ModsAbi& a) {
        Mods m;
        m.IsIdentified    = a.is_identified != 0;
        m.IsCorrupted     = a.is_corrupted != 0;
        m.IsSplit         = a.is_split != 0;
        m.IsMirrored      = a.is_mirrored != 0;
        m.IsRelic         = a.is_relic != 0;
        m.IsSynthesised   = a.is_synthesised != 0;
        m.Rarity          = a.rarity;
        m.ItemLevel       = a.item_level;
        m.RequiredLevel   = a.required_level;
        m.CraftedModCount = a.crafted_mod_count;
        m.Valid           = a.valid != 0;
        return m;
    }
};

struct Stats {
    int  CurrentWeaponIndex = 0;
    bool IsShapeshifted = false;
    bool Valid = false;

    static Stats FromAbi(const StatsAbi& a) {
        Stats s;
        s.CurrentWeaponIndex = a.current_weapon_index;
        s.IsShapeshifted     = a.is_shapeshifted != 0;
        s.Valid              = a.valid != 0;
        return s;
    }
};

// Animation state only. For a unit's current action (casting/target cell) use
// ComponentsService::ReadActorAction instead.
struct Actor {
    std::string AnimationName;
    int         AnimationId = 0;
    bool        Valid = false;

    static Actor FromAbi(const ActorAbi& a, const HostAbi* abi) {
        Actor ac;
        ac.AnimationId   = a.animation_id;
        ac.Valid         = a.valid != 0;
        ac.AnimationName = FetchString(a.animation_name_addr, abi);
        return ac;
    }
};

// A unit's current action: the game's raw Flags bitmask (IsUsingAbility() tests
// bit 0x800, its place since PoE2 1.0; 0x400 is another flag there) plus the
// target grid cell. From ComponentsService::ReadActorAction.
struct ActorAction {
    int  Flags = 0;
    int  DestX = 0;
    int  DestY = 0;
    bool Valid = false;

    bool IsUsingAbility() const { return (Flags & 0x800) != 0; }

    static ActorAction FromAbi(const ActorActionAbi& a) {
        ActorAction r;
        r.Flags = a.flags;
        r.DestX = a.dest_x;
        r.DestY = a.dest_y;
        r.Valid = a.valid != 0;
        return r;
    }
};

// One waypoint (grid cell) of a movement route from ComponentsService::ReadPathfinding.
struct PathNode { int X = 0; int Y = 0; };

struct Npc {
    uintptr_t EntityOwnerAddress = 0;
    bool      Valid = false;

    static Npc FromAbi(const NpcAbi& a) {
        Npc n;
        n.EntityOwnerAddress = a.entity_owner_addr;
        n.Valid              = a.valid != 0;
        return n;
    }
};

struct DiesAfterTime {
    uintptr_t EntityOwnerAddress = 0;
    bool      Valid = false;

    static DiesAfterTime FromAbi(const DiesAfterTimeAbi& a) {
        DiesAfterTime d;
        d.EntityOwnerAddress = a.entity_owner_addr;
        d.Valid              = a.valid != 0;
        return d;
    }
};

struct Buff {
    std::string Name;
    float       TotalTime = 0;
    float       TimeLeft = 0;
    int16_t     Charges = 0;
    int16_t     FlaskSlot = 0;
    int16_t     Effectiveness = 0;
    uint32_t    SourceEntityId = 0;

    static Buff FromAbi(const BuffAbi& a, const HostAbi* abi) {
        Buff b;
        b.TotalTime      = a.total_time;
        b.TimeLeft       = a.time_left;
        b.Charges        = a.charges;
        b.FlaskSlot      = a.flask_slot;
        b.Effectiveness  = a.effectiveness;
        b.SourceEntityId = a.source_entity_id;
        b.Name           = FetchString(a.name_addr, abi);
        return b;
    }
};

struct Buffs {
    bool Valid = false;

    static Buffs FromAbi(const BuffsAbi& a) {
        Buffs b;
        b.Valid = a.valid != 0;
        return b;
    }
};

struct ActiveSkill {
    std::string Name;
    int  CurrentSize = 0;
    int  TotalUses = 0;
    int  UseStage = 0;
    int  CastType = 0;
    int  TotalCooldownMs = 0;
    bool CanBeUsed = false;

    int  MaxUses = 0;
    int  TotalActiveCooldowns = 0;
    uint32_t  EquipmentInfoPacked = 0;
    uintptr_t GrantedEffectsPerLevelAddr = 0;
    uintptr_t ActiveSkillsDatAddr = 0;
    uintptr_t GrantedEffectStatSetsPerLevelAddr = 0;
    uintptr_t SkillDetailsAddr = 0;

    // Visible-bar placement (host-decoded). SkillSlotIndex = 0-based bar slot, or
    // -1 when the skill is not a directly-socketed skill on the main bar. For each
    // slot i, the unique skill with IsOnSkillBar && SkillSlotIndex == i is the
    // icon drawn there (e.g. to overlay its DPS). 0 if the host predates this field.
    int  SkillSlotIndex = -1;
    bool IsOnSkillBar   = false;

    struct EquipmentInfo {
        uint32_t  GemNameHash = 0;
        int       InventorySlot = 0;
        int       LinkIndex = 0;
        int       SocketIndex = 0;
        int       UnknownFlag = 0;
        bool      CanBeOnPlayerItem = false;
    } Equipment;

    static ActiveSkill FromAbi(const ActiveSkillAbi& a, const HostAbi* abi) {
        ActiveSkill s;
        s.CurrentSize     = a.current_size;
        s.TotalUses       = a.total_uses;
        s.UseStage        = a.use_stage;
        s.CastType        = a.cast_type;
        s.TotalCooldownMs = a.total_cooldown_ms;
        s.CanBeUsed       = a.can_be_used != 0;
        s.Name            = FetchString(a.name_addr, abi);

        s.MaxUses                          = a.max_uses;
        s.TotalActiveCooldowns             = a.total_active_cooldowns;
        s.EquipmentInfoPacked              = a.equipment_info_packed;
        s.GrantedEffectsPerLevelAddr       = a.granted_effects_per_level_addr;
        s.ActiveSkillsDatAddr              = a.active_skills_dat_addr;
        s.GrantedEffectStatSetsPerLevelAddr = a.granted_effect_stat_sets_per_level_addr;
        s.SkillDetailsAddr                 = a.skill_details_addr;
        s.SkillSlotIndex                   = a.skill_slot_index;
        s.IsOnSkillBar                     = a.is_on_skill_bar != 0;

        uint32_t packed = a.equipment_info_packed;
        s.Equipment.GemNameHash   = packed >> 0x10;
        uint32_t low = packed & 0x0000FFFF;
        s.Equipment.InventorySlot = static_cast<int>((low & 0x7F) + 1);
        low >>= 7;
        s.Equipment.LinkIndex     = static_cast<int>(low & 0x07);
        low >>= 3;
        s.Equipment.SocketIndex   = static_cast<int>(low & 0x07);
        low >>= 3;
        s.Equipment.UnknownFlag   = static_cast<int>(low & 0x03);
        low >>= 2;
        s.Equipment.CanBeOnPlayerItem = low > 0;

        return s;
    }
};

struct Mod {
    std::string Name;          // the first stat key (an ASCII id, not display text)
    std::string StatKey;
    std::string AffixName;     // localized affix name ("of the Ox"), UTF-8 (host 347+)
    std::string Id;            // Mods.dat Id (disambiguates shared stat keys); "" if host predates this field
    uint32_t    Hash32 = 0;    // Mods.dat HASH32 catalog key
    int   GenerationType = 0;
    float Value0 = 0.f;
    float Value1 = 0.f;
    ModKind Kind = ModKind::Implicit;

    static Mod FromAbi(const ModAbi& a, ModKind kind, const HostAbi* abi) {
        Mod m;
        m.GenerationType = a.generation_type;
        m.Value0         = a.value0;
        m.Value1         = a.value1;
        m.Kind           = kind;
        m.Name           = FetchString(a.name_addr, abi);
        m.StatKey        = FetchString(a.stat_key_addr, abi);
        m.AffixName      = FetchString(a.affix_name_addr, abi);
        m.Id             = FetchString(a.id_addr, abi);
        m.Hash32         = a.hash32;
        return m;
    }
};

