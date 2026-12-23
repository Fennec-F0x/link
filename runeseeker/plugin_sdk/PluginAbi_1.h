// PluginAbi.h — POEFixer plugin ABI (pure C, v6).
//
// The stable binary contract between the host and plugin DLLs. Plugin authors
// normally use the C++ wrapper in PluginSDK.h and never touch this file; it is
// here for the wrapper and for non-C++ bindings.
//
// ABI rules (read before editing):
//   * POD only — no C++ types cross this boundary.
//   * Layout is frozen. To extend without breaking already-built plugins,
//     APPEND a field/function at the very END of HostAbi (a vtable the host
//     owns and the plugin only reads). The host advertises HostAbi::size_bytes
//     and plugins require the prefix they use; optional tail functions must
//     be size-checked before the function pointer is read.
//   * NEVER grow a struct the host fills into a plugin-allocated buffer
//     (anything passed as `T* out`, or embedded by value inside SnapshotAbi):
//     the host writes its own sizeof and overruns older plugins. Deliver new
//     such data through a new tail HostAbi function + its own standalone struct.
//   * uintptr_t "*_addr" fields are addresses in the GAME process; read them
//     with MemoryService. "name_addr"/"path_addr" style fields are host-owned
//     strings — pass to read_string/read_wstring; valid only for the duration
//     of the call/callback that produced them.

#ifndef POEFIXER_PLUGIN_ABI_H
#define POEFIXER_PLUGIN_ABI_H

#include <stdint.h>
#include <stddef.h>
#include <wchar.h>
#include <Windows.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef PLUGIN_SDK_VERSION
#undef PLUGIN_SDK_VERSION
#endif
// Bump only on a breaking (non-append) change; the host refuses a plugin whose
// version differs.
#define PLUGIN_SDK_VERSION 6

// Host-synthesized inventory id (NOT a game inventory id): the CURRENTLY OPEN
// Guild Stash tab. The guild tab inventory does not exist in the game's
// player-inventory list, so the host publishes it under this reserved id; the
// InventoryService name for it is "GuildStash1". Only the SELECTED guild tab is
// materialized by the game, so one id covers the whole guild stash — switching
// tabs republishes it with the new tab's grid/items, and closing the panel
// removes it from enumerate/get_all. Use this id (or the "GuildStash" name
// prefix) to tell guild storage apart from the player's own stash tabs.
// Data-level contract only — no ABI change (added 2026-08-23, SDK stays v6).
#define PSDK_INVENTORY_ID_GUILD_STASH 10002

// The other host-synthesized inventory ids (NOT game inventory ids), each with its
// InventoryService name. Data-level contract (SDK stays v6).
//   PSDK_INVENTORY_ID_RITUAL_SHOP: the open Ritual shop ("Favours" window), "RitualShop".
//   PSDK_INVENTORY_ID_NPC_SHOP: the open tab of an NPC shop (the "Buy or Sell" window),
//     "NpcShop". By id only (get / enumerate_items / read_inventory_snapshot / scan):
//     enumerate never lists it, as a Ctrl+click on a vendor's stock buys it.
//   PSDK_INVENTORY_ID_MERCHANT_TAB_FIRST + k, k < PSDK_INVENTORY_ID_MERCHANT_TAB_COUNT: the
//     player's own merchant-shop tabs (the hideout merchant's "Manage Shop" window), every one
//     named "MerchantTab"; k is not the tab's number on screen. Only in the player's own
//     hideout, only tabs the player has shown in that window since entering it, and only
//     while a plugin keeps scanning them (a tab whose last reading is more than 5 s old reads
//     as absent). By id only: enumerate never lists them, as a Ctrl+click takes a listed item
//     out of the shop.
#define PSDK_INVENTORY_ID_RITUAL_SHOP        10001
#define PSDK_INVENTORY_ID_NPC_SHOP           10003
#define PSDK_INVENTORY_ID_MERCHANT_TAB_FIRST 10100
#define PSDK_INVENTORY_ID_MERCHANT_TAB_COUNT 64

// Coarse entity classification (EntityInfoAbi::entity_type).
typedef enum {
    PSDK_ENTITY_TYPE_UNIDENTIFIED      = 0,
    PSDK_ENTITY_TYPE_CHEST             = 1,
    PSDK_ENTITY_TYPE_NPC               = 2,
    PSDK_ENTITY_TYPE_PLAYER            = 3,
    PSDK_ENTITY_TYPE_SHRINE            = 4,
    PSDK_ENTITY_TYPE_MONSTER           = 5,
    PSDK_ENTITY_TYPE_DELIRIUM_BOMB     = 6,
    PSDK_ENTITY_TYPE_DELIRIUM_SPAWNER  = 7,
    PSDK_ENTITY_TYPE_OTHER_IMPORTANT   = 8,
    PSDK_ENTITY_TYPE_ITEM              = 9,
    PSDK_ENTITY_TYPE_RENDERABLE        = 10,
    PSDK_ENTITY_TYPE_AREA_TRANSITION   = 11,
    PSDK_ENTITY_TYPE_EXPEDITION_MARKER = 12,
    PSDK_ENTITY_TYPE_EXPEDITION_REMNANT = 13,
    PSDK_ENTITY_TYPE_AZMERI_WISP       = 14,   /* 0.5.5 Azmeri wisp deposit (Flotsam / Wildwood) */
} PsdkEntityType;

// Finer entity classification (EntityInfoAbi::entity_subtype).
typedef enum {
    PSDK_ENTITY_SUBTYPE_UNIDENTIFIED         = 0,
    PSDK_ENTITY_SUBTYPE_NONE                 = 1,
    PSDK_ENTITY_SUBTYPE_PLAYER_SELF          = 2,
    PSDK_ENTITY_SUBTYPE_PLAYER_OTHER         = 3,
    PSDK_ENTITY_SUBTYPE_CHEST_MAGIC          = 4,
    PSDK_ENTITY_SUBTYPE_CHEST_RARE           = 5,
    PSDK_ENTITY_SUBTYPE_EXPEDITION_CHEST     = 6,
    PSDK_ENTITY_SUBTYPE_BREACH_CHEST         = 7,
    PSDK_ENTITY_SUBTYPE_STRONGBOX            = 8,
    PSDK_ENTITY_SUBTYPE_JEWELLER_STRONGBOX   = 9,
    PSDK_ENTITY_SUBTYPE_RESEARCHER_STRONGBOX = 10,
    PSDK_ENTITY_SUBTYPE_LARGE_STRONGBOX      = 11,
    PSDK_ENTITY_SUBTYPE_OMEN_CHEST           = 12,
    PSDK_ENTITY_SUBTYPE_SPECIAL_NPC          = 13,
    PSDK_ENTITY_SUBTYPE_POI_MONSTER          = 14,
    PSDK_ENTITY_SUBTYPE_PINNACLE_BOSS        = 15,
    PSDK_ENTITY_SUBTYPE_WORLD_ITEM           = 16,
    PSDK_ENTITY_SUBTYPE_INVENTORY_ITEM       = 17,
} PsdkEntitySubtype;

// Special-case entity flags (EntityInfoAbi::entity_state).
typedef enum {
    PSDK_ENTITY_STATE_NONE                 = 0,
    PSDK_ENTITY_STATE_USELESS              = 1,
    PSDK_ENTITY_STATE_PLAYER_LEADER        = 2,
    PSDK_ENTITY_STATE_MONSTER_FRIENDLY     = 3,
    PSDK_ENTITY_STATE_PINNACLE_BOSS_HIDDEN = 4,
} PsdkEntityState;

// Distance band from the player (EntityInfoAbi::zone).
typedef enum {
    PSDK_NEARBY_NONE         = 0,
    PSDK_NEARBY_INNER_CIRCLE = 1,
    PSDK_NEARBY_OUTER_CIRCLE = 2,
    PSDK_NEARBY_FAR          = 3,
} PsdkNearbyZone;

// Engine state (SnapshotAbi::game_state). In-game data is valid only in IN_GAME.
typedef enum {
    PSDK_GAME_STATE_AREA_LOADING        = 0,
    PSDK_GAME_STATE_CHANGE_PASSWORD     = 1,
    PSDK_GAME_STATE_CREDITS             = 2,
    PSDK_GAME_STATE_ESCAPE              = 3,
    PSDK_GAME_STATE_IN_GAME             = 4,
    PSDK_GAME_STATE_PRE_GAME            = 5,
    PSDK_GAME_STATE_LOGIN               = 6,
    PSDK_GAME_STATE_WAITING             = 7,
    PSDK_GAME_STATE_CREATE_CHARACTER    = 8,
    PSDK_GAME_STATE_SELECT_CHARACTER    = 9,
    PSDK_GAME_STATE_DELETE_CHARACTER    = 10,
    PSDK_GAME_STATE_LOADING             = 11,
    PSDK_GAME_STATE_NOT_LOADED          = 12,
    // PoE2 0.5.x grew a 13th engine state slot (host GameStateTypes::UnknownState).
    // Appended at the tail — NOT_LOADED stays 12 so already-compiled plugins keep
    // reading the not-loaded sentinel at its historical value (append-only ABI).
    PSDK_GAME_STATE_UNKNOWN             = 13,
} PsdkGameState;

// Event kinds for EventsService::subscribe.
typedef enum {
    PSDK_EVENT_AREA_CHANGE   = 0,
    PSDK_EVENT_FRAME         = 1,
    PSDK_EVENT_GAME_ATTACHED = 2,
    PSDK_EVENT_GAME_DETACHED = 3,
} PsdkEventKind;

// Mod list a ModAbi came from (passed to PsdkModVisitorFn).
typedef enum {
    PSDK_MOD_KIND_IMPLICIT  = 0,
    PSDK_MOD_KIND_EXPLICIT  = 1,
    PSDK_MOD_KIND_ENCHANT   = 2,
    PSDK_MOD_KIND_HELLSCAPE = 3,
    PSDK_MOD_KIND_CRUCIBLE  = 4,
} PsdkModKind;

// Origin of an enumerated stat (passed to PsdkStatVisitorFn).
typedef enum {
    PSDK_STAT_SOURCE_ITEMS = 0,
    PSDK_STAT_SOURCE_BUFFS = 1,
} PsdkStatSource;

// ---------------------------------------------------------------------------
// Component PODs. Each is filled by the matching ComponentsService::read_* from
// a component address (see ComponentAddressesAbi). valid==0 means the read
// failed or the entity lacks that component.
// ---------------------------------------------------------------------------

// A single resource pool (life/mana/ES).
typedef struct {
    int32_t valid;
    int32_t current;
    int32_t total;
    int32_t reserved_flat;
    int32_t reserved_percent;
    float   regeneration;
} VitalAbi;

typedef struct {
    int32_t valid;
    int32_t _pad;
    VitalAbi health;
    VitalAbi mana;
    VitalAbi energy_shield;
    uintptr_t address;
    uintptr_t owner_address;
} LifeAbi;

// World position + model bounds. terrain_height is rounded to 4 decimals.
typedef struct {
    int32_t valid;
    float   world_x, world_y, world_z;
    float   model_bounds_x, model_bounds_y, model_bounds_z;
    float   terrain_height;
    uintptr_t address;
    uintptr_t owner_address;
} RenderAbi;

// reaction: raw faction id; is_friendly is the derived convenience flag.
typedef struct {
    int32_t valid;
    int32_t reaction;
    int32_t is_friendly;
    uintptr_t address;
    uintptr_t owner_address;
} PositionedAbi;

typedef struct {
    int32_t valid;
    int32_t is_targetable;
    int32_t is_highlightable;
    int32_t is_targeted_by_player;
    int32_t hidden_from_player;
    int32_t meets_quest_state;
    int32_t meets_item_requirements;
} TargetableAbi;

typedef struct {
    int32_t valid;
    int32_t is_opened;
    int32_t is_label_visible;
} ChestAbi;

typedef struct {
    int32_t valid;
    int32_t is_used;
} ShrineAbi;

// Stackable count (current_size of max_size).
typedef struct {
    int32_t valid;
    int32_t current_size;
    int32_t max_size;
} StackAbi;

typedef struct {
    int32_t valid;
    int32_t current;
    int32_t per_use_charges;
} ChargesAbi;

// name_addr is a host-owned UTF-8 string (read_string): the character name.
typedef struct {
    int32_t  valid;
    uint32_t xp;
    uint8_t  level;
    uint8_t  _pad0[3];
    uint32_t _pad1;
    uintptr_t name_addr;
} PlayerAbi;

// path_addr is a host-owned string (read_string).
typedef struct {
    int32_t  valid;
    uint32_t id;
    uintptr_t path_addr;
} AnimatedAbi;

typedef struct {
    int32_t valid;
    int16_t current_state;
    int16_t _pad;
} TransitionableAbi;

typedef struct {
    int32_t valid;
    int32_t is_closed;
    int32_t is_blocked;
} TriggerableBlockageAbi;

// dat_row_addr -> the icon's MinimapIcons.dat row (read_string for its path).
typedef struct {
    int32_t valid;
    int32_t _pad;
    uintptr_t dat_row_addr;
} MinimapIconAbi;

typedef struct {
    int32_t valid;
    int32_t states_count;
    uintptr_t states_ptr;
} StateMachineAbi;

// width/height are the item's grid footprint; base_type_name_addr is a host-owned
// UTF-8 string (the localized display name; desktop 347+, '?'-narrowed before).
typedef struct {
    int32_t valid;
    uint8_t width;
    uint8_t height;
    uint8_t _pad[2];
    uintptr_t base_type_name_addr;
} BaseAbi;

// Item flags + rarity. Walk the mod text via enumerate_item_mods.
typedef struct {
    int32_t valid;
    int32_t is_identified;
    int32_t is_corrupted;
    int32_t is_split;
    int32_t is_mirrored;
    int32_t is_relic;
    int32_t is_synthesised;
    int32_t rarity;
    int32_t item_level;
    int32_t required_level;
    int32_t crafted_mod_count;
} ModsAbi;

// Per-entity item-mod summary (InventoryService::read_item_mods_summary).
typedef struct {
    int32_t rarity;
    int32_t item_level;
    int32_t required_level;
    int32_t crafted_mod_count;
    int32_t is_identified;
    int32_t is_corrupted;
    int32_t is_split;
    int32_t is_mirrored;
    int32_t is_relic;
    int32_t is_synthesised;
    int32_t valid;
} ItemModsSummaryAbi;

// Stat values are walked via enumerate_stats.
typedef struct {
    int32_t valid;
    int32_t current_weapon_index;
    int32_t is_shapeshifted;
} StatsAbi;

// Animation only. Current-action flags/target are delivered separately via
// read_actor_action (see ActorActionAbi) so this struct can stay frozen.
typedef struct {
    int32_t valid;
    int32_t animation_id;
    uintptr_t animation_name_addr;
} ActorAbi;

// A unit's movement route: grid waypoints, node_count valid entries.
// Filled by HostAbi::read_pathfinding (keyed by entity address).
typedef struct {
    int32_t valid;
    int32_t node_count;
    struct { int32_t x, y; } nodes[64];
} PathfindingAbi;

// A unit's current action: the game's raw flags bitmask (bit 0x800 = using an
// ability since PoE2 1.0, 0x400 before; 0x80 = moving) + target grid cell.
// Filled by HostAbi::read_actor_action from an Actor address.
typedef struct {
    int32_t valid;
    int32_t flags;
    int32_t dest_x;
    int32_t dest_y;
} ActorActionAbi;

// A ground effect (the "GroundEffect" component on a
// Metadata/Effects/Spells/ground_effects/VisibleServerGroundEffect entity).
// Filled by HostAbi::read_ground_effect from an ENTITY address — the host
// resolves the component and its groundeffects.datc64 row. Lets a plugin tell
// apart the many same-pathed ground effects (Shocked/Ignited/Caustic/...).
// The *_addr fields are GAME-process addresses of raw UTF-16 strings: resolve
// with MemoryService::read_wstring (FetchWString); 0 means that column is unset
// for this variant. The two *_row fields are raw dat-row pointers (valid for the
// session) for advanced cross-referencing.
typedef struct {
    int32_t   valid;
    float     radius;                  // world units (e.g. 190.0); 0 = unset by this variant
    uintptr_t type_id_addr;            // groundeffecttypes.Id — the stable key, e.g. "ShockedGround"
    uintptr_t end_effect_addr;         // end behaviour: "fadeout" / "close" / "end"
    uintptr_t buff_visual1_addr;       // buffvisuals.Id, e.g. "ground_fire_burn_white" (0 if unset)
    uintptr_t buff_visual2_addr;       // buffdefinitions.Name, e.g. "ground_tar_gold" (0 if unset)
    uintptr_t ao_file_addr;            // first .ao/.aoc visual path (0 if none)
    uintptr_t ground_effects_row;      // raw groundeffects.datc64 row pointer
    uintptr_t ground_effect_types_row; // raw groundeffecttypes.datc64 row pointer
} GroundEffectAbi;

// One monster modifier, read from an ObjectMagicProperties component
// (HostAbi::enumerate_monster_mods). Lets a plugin identify a monster's rolled
// mods the instant it spawns — before any related buff is applied. The three
// *_addr fields are host-owned strings (read via MemoryService / FetchString,
// valid only for the duration of the visitor call); metadata_addr is empty for
// non-monster mods. id/hashes map to the Mods.dat Id/HASH16/HASH32 columns.
typedef struct {
    uintptr_t id_addr;            // Mods.dat Id, e.g. "MonsterAbyssLightlessFaction1"
    uintptr_t display_name_addr;  // Mods.dat Name (display), e.g. "Abyssal"; localized UTF-8
    uintptr_t metadata_addr;      // Mods.dat MonsterMetadata, e.g. "Metadata/.../LightlessWells"
    uint32_t  hash32;             // Mods.dat HASH32, e.g. 0xBFDA2A36
    uint16_t  hash16;             // Mods.dat HASH16, e.g. 0x63D1
    int16_t   generation_type;    // 1=Prefix 2=Suffix 3=Implicit
} MonsterModAbi;

typedef int32_t (*PsdkMonsterModVisitorFn)(const MonsterModAbi* mod, void* userdata);

typedef struct {
    int32_t valid;
    int32_t _pad;
    uintptr_t entity_owner_addr;
} NpcAbi;

typedef struct {
    int32_t valid;
    int32_t _pad;
    uintptr_t entity_owner_addr;
} DiesAfterTimeAbi;

// Presence marker; walk the actual buffs via enumerate_buffs.
typedef struct {
    int32_t valid;
} BuffsAbi;

// One active/usable skill. Leading fields are v6 original; the trailing block
// (max_uses onward) is an append from 2026-05-23. name_addr is host-owned.
typedef struct {
    int32_t  current_size;
    int32_t  total_uses;
    int32_t  use_stage;
    int32_t  cast_type;
    int32_t  total_cooldown_ms;
    int32_t  can_be_used;
    uintptr_t name_addr;
    int32_t  max_uses;
    int32_t  total_active_cooldowns;
    uint32_t equipment_info_packed;
    int32_t  _pad;
    uintptr_t granted_effects_per_level_addr;
    uintptr_t active_skills_dat_addr;
    uintptr_t granted_effect_stat_sets_per_level_addr;
    uintptr_t skill_details_addr;
    // Skill-bar placement (append 2026-07-09; ActiveSkillAbi is visitor-delivered
    // via const*, so tail growth is safe for plugins built against the older
    // layout). skill_slot_index = 0-based position on the visible main skill bar,
    // or -1 when the skill is not a directly-socketed skill on that bar (a
    // command/linked sub-skill, support, ascendancy, or movement skill).
    // is_on_skill_bar = (skill_slot_index != -1). For each bar slot i, the unique
    // skill with is_on_skill_bar && skill_slot_index == i is the icon drawn there.
    // Decoded host-side from equipment_info_packed (see
    // game_client/components/SkillBarDecode.h).
    int32_t  skill_slot_index;
    int32_t  is_on_skill_bar;
} ActiveSkillAbi;

// One active buff/debuff (enumerate_buffs). name_addr is host-owned.
typedef struct {
    float    total_time;
    float    time_left;
    int16_t  charges;
    int16_t  flask_slot;
    int16_t  effectiveness;
    int16_t  _pad;
    uint32_t source_entity_id;
    uint32_t _pad1;
    uintptr_t name_addr;
} BuffAbi;

// Per-entity component addresses; 0 = entity does not have that component.
// Pass a non-zero field to the matching ComponentsService::read_* call.
// FROZEN LAYOUT: embedded by value in SnapshotAbi and filled into plugin
// buffers — do not add fields (see the ABI rules at the top of this file).
typedef struct {
    uintptr_t render, positioned, life, targetable;
    uintptr_t chest, shrine, player, npc;
    uintptr_t buffs;
    uintptr_t world_item, area_transition, minimap_icon;
    uintptr_t stats, actor, animated, base;
    uintptr_t charges, mods, stack, transitionable;
    uintptr_t state_machine, dies_after_time;
    uintptr_t triggerable_blockage, omp;
} ComponentAddressesAbi;

// One entity. grid_x/y are cell coords; world_* are render coords. The three
// *_addr fields are host-owned strings. address is the entity base (pass to
// read_pathfinding / read_actor_action and component reads via the comps table).
typedef struct {
    uint32_t  id;
    int32_t   _pad0;
    uintptr_t address;
    uintptr_t entity_details_address;
    uintptr_t render_component_address;
    int32_t   entity_type;
    int32_t   entity_subtype;
    int32_t   entity_state;
    int32_t   rarity;
    int32_t   reaction;
    int32_t   zone;
    float     grid_x, grid_y;
    float     terrain_height;
    float     world_x, world_y, world_z;
    float     model_bounds_z;
    int32_t   hp_current, hp_max;
    int32_t   es_current, es_max;
    int32_t   is_valid;
    int32_t   is_sleeping;
    int32_t   is_chest_opened;
    uintptr_t path_addr;
    uintptr_t player_name_addr;
    uintptr_t tgt_path_addr;
} EntityInfoAbi;

// Large/minimap transform for placing world points on the map.
typedef struct {
    float center_x, center_y;
    float size_x, size_y;
    float shift_x, shift_y;
    float default_shift_x, default_shift_y;
    float zoom;
    float scale;
    int32_t is_visible;
} MapDataAbi;

typedef struct {
    int32_t  current_hp, max_hp, hp_percent;
    int32_t  current_es, max_es, es_percent;
    int32_t  current_mp, max_mp, mp_percent;
    int32_t  is_town_or_hideout;
    int32_t  is_paused;
    int32_t  is_valid;
} VitalsAbi;

// One-shot world snapshot (GameService::get_snapshot). Entities, inventories
// and buffs are NOT inline here — enumerate them via their services. world_to_
// screen_matrix is row-major. FROZEN LAYOUT (filled into a plugin buffer).
typedef struct {
    int32_t game_state;
    int32_t current_area_level;
    int32_t is_town;
    int32_t is_hideout;
    int32_t is_paused;
    int32_t is_skill_tree_visible;
    int32_t is_attached;
    int32_t is_window_valid;
    int32_t game_window_foreground;
    int32_t screen_width;
    int32_t screen_height;
    float   world_to_grid_convertor;
    uint64_t last_update_time;
    uint64_t area_change_counter;
    DWORD   process_id;
    uint32_t _pad_dword;
    HWND    game_window;
    uintptr_t area_name_addr;
    uintptr_t area_hash_addr;
    EntityInfoAbi player;
    ComponentAddressesAbi player_components;
    MapDataAbi large_map;
    MapDataAbi mini_map;
    VitalsAbi  vitals;
    float world_to_screen_matrix[16];
} SnapshotAbi;

// One inventory cell (InventoryService::enumerate_items). slot_x/y are grid
// coords. screen_* is the on-screen rect for special tabs whose cells aren't a
// uniform grid; when screen_valid==0 use grid math (grid_screen + slot*cell).
// base_type_name_addr / unique_name_addr are host-owned UTF-8 strings in the game
// client's language (desktop 347+; older hosts '?'-narrowed non-ASCII);
// path_addr is the ASCII metadata path.
typedef struct {
    uintptr_t address;
    int32_t   slot_x;
    int32_t   slot_y;
    int32_t   width;
    int32_t   height;
    int32_t   stack_count;
    int32_t   rarity;
    int32_t   item_level;
    int32_t   required_level;
    int32_t   is_identified;
    int32_t   is_corrupted;
    int32_t   is_currency;
    int32_t   crafted_mod_count;
    uintptr_t path_addr;
    uintptr_t base_type_name_addr;
    uintptr_t unique_name_addr;
    float     screen_x;
    float     screen_y;
    float     screen_w;
    float     screen_h;
    int32_t   screen_valid;
} InventoryItemAbi;

// A belt flask slot (FlasksService). valid==0 for an empty slot. name_addr /
// base_type_addr are host-owned UTF-8 strings in the game client's language
// (desktop 347+); path_addr is the ASCII metadata path.
typedef struct {
    int32_t   valid;
    uintptr_t entity_address;
    int32_t   slot_index;
    int32_t   charges_current;
    int32_t   per_use_base;
    int32_t   per_use_effective;
    int32_t   usable;
    int32_t   active;
    int32_t   is_life;
    int32_t   is_mana;
    int32_t   slot_x;
    int32_t   slot_y;
    int32_t   mod_count;
    uintptr_t name_addr;
    uintptr_t base_type_addr;
    uintptr_t path_addr;
} FlaskAbi;

// A belt charm slot (FlasksService). valid==0 for an empty slot. Strings as in
// FlaskAbi (localized UTF-8 names, ASCII path).
typedef struct {
    int32_t   valid;
    uintptr_t entity_address;
    int32_t   slot_index;
    int32_t   charges_current;
    int32_t   per_use_base;
    int32_t   active;
    int32_t   slot_x;
    int32_t   slot_y;
    int32_t   mod_count;
    uintptr_t name_addr;
    uintptr_t base_type_addr;
    uintptr_t path_addr;
} CharmAbi;

// Inventory metadata (InventoryService::get). Items via enumerate_items.
typedef struct {
    int32_t   inventory_id;
    int32_t   total_boxes_x;
    int32_t   total_boxes_y;
    int32_t   server_request_counter;
    uintptr_t address;
    float     grid_screen_x, grid_screen_y;
    float     cell_size;
    int32_t   grid_valid;
} InventoryAbi;

// One mod (enumerate_item_mods). generation_type: 1=prefix 2=suffix 3=implicit.
// The *_addr fields are host-owned strings: name/stat_key/id are ASCII ids,
// affix_name is the localized affix name in UTF-8 (desktop 347+).
typedef struct {
    int32_t generation_type;
    float   value0;
    float   value1;
    uintptr_t name_addr;
    uintptr_t stat_key_addr;
    uintptr_t affix_name_addr;
    // --- APPEND-ONLY (mod identity; disambiguates mods that share a stat key and
    //     drives the radius-jewel wrapper). Passed by const ptr per visitor callback,
    //     so older plugins safely read only the prefix above. Maps to Mods.dat. ---
    uintptr_t id_addr;   // Mods.dat Id, e.g. "JewelRadiusCooldownSpeed"; 0 if unset
    uint32_t  hash32;    // Mods.dat HASH32 (primary catalog key)
} ModAbi;

// One UI element (UiService::read). string_id_addr is host-owned.
typedef struct {
    uintptr_t parent_addr;
    int32_t   child_count;
    float     relative_x, relative_y;
    float     position_mod_x, position_mod_y;
    float     unscaled_width, unscaled_height;
    float     local_scale_multiplier;
    uint32_t  flags;
    uint16_t  element_type;
    uint8_t   scale_index;
    int32_t   is_visible;
    int32_t   has_position_modifier;
    uintptr_t string_id_addr;
    int32_t   valid;
} UiElementAbi;

// Precomputed map transform (scale_x/y are cos/sin*scale) for grid->screen.
typedef struct {
    float center_x, center_y;
    float scale_x, scale_y;
    float player_grid_x, player_grid_y;
    int32_t is_visible;
} MapTransformAbi;

// A loaded terrain tile location (TerrainService::enumerate_tgt_locations).
typedef struct {
    int32_t tile_x;
    int32_t tile_y;
    float   x;
    float   y;
    uintptr_t path_addr;
} TgtLocationAbi;

// Owning view over a walkable-grid snapshot. The buffer is 4-bit packed, two
// cells per byte: row gy starts at gy * (width / 2), an even gx is the low
// nibble and an odd gx the high one, non-zero = walkable; `width` counts cells
// (two per byte), `height` rows. Call release(opaque) (the C++ wrapper does
// this for you) before the next snapshot/area change.
typedef struct {
    const uint8_t* data;
    int32_t width;
    int32_t height;
    void* opaque;
    void (*release)(void*);
} WalkableGridHandleAbi;

// Owning view over a height-grid snapshot (1 float/cell). See WalkableGrid.
typedef struct {
    const float* data;
    int32_t width;
    int32_t height;
    void* opaque;
    void (*release)(void*);
} HeightGridHandleAbi;

// Visitor callbacks. Return non-zero to continue iterating, 0 to stop early.
// The pointers/strings passed in are valid ONLY for the duration of the call.
typedef int32_t (*PsdkEntityVisitorFn)(const EntityInfoAbi* e,
                                         const ComponentAddressesAbi* comps,
                                         void* userdata);
typedef int32_t (*PsdkInventoryVisitorFn)(const InventoryAbi* inv, void* userdata);
typedef int32_t (*PsdkInventoryItemVisitorFn)(const InventoryItemAbi* item, void* userdata);
typedef int32_t (*PsdkModVisitorFn)(const ModAbi* mod, PsdkModKind mod_kind, void* userdata);

// One rendered area/map modifier line (HostAbi::enumerate_area_mods). `text` is
// a host-owned UTF-8 string valid only during the callback — copy it to keep it.
typedef int32_t (*PsdkAreaModVisitorFn)(uint32_t stat_row_index, int32_t value,
                                        const char* text, void* userdata);

// One area/map modifier line with its stat identity (HostAbi::enumerate_area_mods_ex).
// Both strings are host-owned and valid only during the callback — copy to keep.
// Frozen: new per-mod data comes through a new HostAbi tail function.
typedef struct {
    uint32_t    stat_row_index;  // runtime stat key = Stats.dat row index + 1 (the
                                 // numbering enumerate_skill_stats uses); moves when
                                 // a patch inserts Stats.dat rows
    int32_t     value;           // raw final stat value
    const char* text;            // rendered panel line, UTF-8
    const char* stat_id;         // Stats.dat Id ("map_item_drop_rarity_+%"), ASCII,
                                 // never NULL ("" if unknown); the string stays the
                                 // same across patches. Text and Id come from the
                                 // same row of the host's map-mod table
} AreaModAbi;
typedef int32_t (*PsdkAreaModExVisitorFn)(const AreaModAbi* mod, void* userdata);

// One generated room of the current area (HostAbi::enumerate_area_rooms): the
// AreaGraph rooms the host Radar matches its room targets (room_targets.json
// RoomPattern) against. `name` is host-owned and valid only during the callback.
// Frozen: new per-room data comes through a new HostAbi tail function.
typedef struct {
    const char* name;            // room resource path, UTF-8, e.g.
                                 // "Metadata/Terrain/Gallows/Act1/1_11/Rooms/Ritual_02.arm"
    int32_t     min_tile_x;      // tile bounds as the game stores them; one tile
    int32_t     min_tile_y;      // spans 23 grid cells, so the room covers grid
    int32_t     max_tile_x;      // min_tile * 23 .. max_tile * 23 on each axis
    int32_t     max_tile_y;      // (the rectangle the Radar's room picker draws)
    float       grid_x;          // room centre in grid cells, (min + max) / 2 * 23:
    float       grid_y;          // the Radar's room-target point before it snaps
                                 // to a walkable cell; may itself be unwalkable
    uint32_t    graph_index;     // which area graph / which room in it; with the
    uint32_t    room_index;      // name and bounds this identifies the room
} AreaRoomAbi;
typedef int32_t (*PsdkAreaRoomVisitorFn)(const AreaRoomAbi* room, void* userdata);

// ui_find_elements match kinds (HostAbi::ui_find_elements).
#define PSDK_UI_MATCH_CONTROL_NAME        0   // control name == text
#define PSDK_UI_MATCH_CONTROL_NAME_PREFIX 1   // control name starts with text
#define PSDK_UI_MATCH_STRING_ID           2   // localized StringId == text

// set_entity_scan_flags bits (HostAbi::set_entity_scan_flags), OR-combined.
#define PSDK_SCAN_INCLUDE_SLEEPING 0x1u   // also read the sleeping map and the decoration ids
#define PSDK_SCAN_STASH_OBJECTS    0x2u   // keep the stash-object list (implies INCLUDE_SLEEPING)

// Stash domains (StashObjectAbi::domain, enumerate_stash_tabs).
#define PSDK_STASH_DOMAIN_OWN   0   // the player's own stash (Metadata/MiscellaneousObjects/Stash...)
#define PSDK_STASH_DOMAIN_GUILD 1   // the guild stash (.../GuildStash...)

// Controller buttons (HostAbi::gamepad_pulse): the host's own controller codes,
// the same numbers AutoPot and Hotkeys store. The Guide button cannot be sent.
#define PSDK_GAMEPAD_A          0x1000
#define PSDK_GAMEPAD_B          0x1001
#define PSDK_GAMEPAD_X          0x1002
#define PSDK_GAMEPAD_Y          0x1003
#define PSDK_GAMEPAD_START      0x1004
#define PSDK_GAMEPAD_BACK       0x1005
#define PSDK_GAMEPAD_DPAD_UP    0x1006
#define PSDK_GAMEPAD_DPAD_DOWN  0x1007
#define PSDK_GAMEPAD_DPAD_LEFT  0x1008
#define PSDK_GAMEPAD_DPAD_RIGHT 0x1009
#define PSDK_GAMEPAD_LB         0x100A
#define PSDK_GAMEPAD_RB         0x100B
#define PSDK_GAMEPAD_LS         0x100C   // left stick click
#define PSDK_GAMEPAD_RS         0x100D   // right stick click
#define PSDK_GAMEPAD_LT         0x100E   // left trigger, fully pressed
#define PSDK_GAMEPAD_RT         0x100F   // right trigger, fully pressed

// gamepad_pulse flags. Unknown bits refuse the pulse (BAD_ARGUMENT).
#define PSDK_GAMEPAD_WITH_LT    0x1u     // hold the left trigger for the same time (LT + button)

