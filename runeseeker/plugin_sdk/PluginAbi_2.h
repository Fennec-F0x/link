// gamepad_pulse results.
#define PSDK_GAMEPAD_PULSE_ADMITTED         1   // the press is on its way to the game
#define PSDK_GAMEPAD_PULSE_REFUSED          0   // not now: nothing pressed, retry later. With status
                                                // READY: the button's repeat gap, or readiness is being
                                                // refreshed; else the status says why
#define PSDK_GAMEPAD_PULSE_BAD_ARGUMENT    -1   // unknown button (or Guide) or unknown flag bits
#define PSDK_GAMEPAD_PULSE_NOT_REQUESTED   -2   // this plugin holds no gamepad_request_output
#define PSDK_GAMEPAD_PULSE_HOST_AUTOMATION -3   // host automation drives the game's input
                                                // (get_host_automation_active): nothing stays pressed
#define PSDK_GAMEPAD_PULSE_NOT_ENABLED     -4   // the token is not an enabled plugin

// Controller output status (GamepadStatusAbi::status).
#define PSDK_GAMEPAD_STATUS_IDLE                   0   // no producer asks for controller output
#define PSDK_GAMEPAD_STATUS_WAITING_FOR_GAME       1   // not attached, not in game, or no game data
#define PSDK_GAMEPAD_STATUS_NO_CONTROLLER          2   // the game has no controller selected
#define PSDK_GAMEPAD_STATUS_KEYBOARD_MODE          3   // the game is in mouse / keyboard mode
#define PSDK_GAMEPAD_STATUS_READY                  4   // pulses reach the game's controller now
#define PSDK_GAMEPAD_STATUS_UNSUPPORTED_BUILD      5   // this game build is not verified for it
#define PSDK_GAMEPAD_STATUS_BUSY                   6   // another POEFixer owns the game's output
#define PSDK_GAMEPAD_STATUS_ERROR                  7   // controller output failed (it recovers)
#define PSDK_GAMEPAD_STATUS_UNSUPPORTED_CONTROLLER 8   // the selected controller is not XInput
#define PSDK_GAMEPAD_STATUS_FOREIGN_HOOK           9   // another tool modifies controller input
#define PSDK_GAMEPAD_STATUS_INCOMPATIBLE_BRIDGE   10   // an old controller bridge: restart the game
#define PSDK_GAMEPAD_STATUS_NOT_IN_FRONT          11   // ready, but another window is in front (POEFixer's
                                                       // own menu window too): presses are refused

// Installed game-data groups (HostAbi::get_game_data_revision, desktop 371).
#define PSDK_GAMEDATA_GROUP_RADAR_ICONS 1   // the radar icon atlas (Resources/radar/icons.png)
#define PSDK_GAMEDATA_GROUP_DAT_SCHEMA  2   // the .dat schema (Resources/dat-schema/schema.min.json)

// An item's listing state (ItemListingAbi::flags), OR-combined.
#define PSDK_LISTING_HAS_NOTE      0x01u   // the item carries a note (an empty note counts as none)
#define PSDK_LISTING_HAS_PRICE     0x02u   // the note holds a price: amount and currency are set
#define PSDK_LISTING_LOCKED        0x04u   // the game shows the padlock; lock_until_unix estimates its end
#define PSDK_LISTING_EDIT_GRACE    0x08u   // the short grace after a price change, before the lock begins
#define PSDK_LISTING_SECURED       0x10u   // the game marks the listing as secured by a buyer
                                           // (the item tooltip's line)
#define PSDK_LISTING_CANNOT_REMOVE 0x20u   // the game marks the listing as one the seller cannot
                                           // take out now

// The note's leading word (ItemListingAbi::price_kind), compared case-insensitively.
#define PSDK_LISTING_PRICE_NONE  0   // no note, or a note that starts with another word
#define PSDK_LISTING_PRICE_BO    1   // "~b/o"   buyout
#define PSDK_LISTING_PRICE_PRICE 2   // "~price"
#define PSDK_LISTING_PRICE_ABO   3   // "~a/b/o"
#define PSDK_LISTING_PRICE_EABO  4   // "=a/b/o"
#define PSDK_LISTING_PRICE_SKIP  5   // "~skip"  never priced: HAS_PRICE is never set with it

// One stash object of the current area (HostAbi::enumerate_stash_objects), from
// the host's stash-object list: every entity whose path names a stash of either
// domain, those the entity list drops (invalid flag) included. `path` is
// host-owned and valid only during the callback. Frozen: new per-object data
// comes through a new HostAbi tail function.
typedef struct StashObjectAbi {
    uint32_t    entity_id;
    int32_t     domain;          // PSDK_STASH_DOMAIN_OWN / _GUILD
    int32_t     rank;            // 2 = the domain's unskinned object (Stash / GuildStash),
                                 // 1 = another stash of the domain (a skin, an affinity or
                                 // a pet stash); objects arrive rank 2 first
    float       world_x, world_y, world_z;
    float       grid_x, grid_y;  // world / world-to-grid ratio
    uintptr_t   entity_address;  // game entity base (0 when unknown)
    const char* path;            // ASCII metadata path, e.g.
                                 // "Metadata/MiscellaneousObjects/StashSkins/FairgravesGuildStash"
} StashObjectAbi;
typedef int32_t (*PsdkStashObjectVisitorFn)(const StashObjectAbi* obj, void* userdata);

// One skill an item grants (HostAbi::enumerate_item_granted_skills): a skill gem the
// item carries, such as the skill an amulet rolled or the one a staff or a sceptre
// grants. `path` and `name` are host-owned and valid only during the callback.
// Frozen: new per-skill data comes through a new HostAbi tail function.
typedef struct GrantedSkillAbi {
    uintptr_t   gem_entity;      // the gem's entity; changes whenever the game re-sends the item
    int32_t     index;           // position in the item's list (0-based)
    int32_t     level;           // the gem's level (1-40); -1 when unreadable
    const char* path;            // ASCII metadata path of the gem; compare case-insensitively
    const char* name;            // the gem's name in the game's language (usually the skill's
                                 // name), UTF-8
} GrantedSkillAbi;               // 32 bytes
typedef int32_t (*PsdkGrantedSkillVisitorFn)(const GrantedSkillAbi* skill, void* userdata);

// One offer of the Well of Souls window (HostAbi::enumerate_unveil_options): a modifier the game
// offers, after Reveal, for the item in the well's slot. Unlike the frozen visitor structs above,
// this one may grow at its end: the host sets size_bytes to the sizeof of its own UnveilOptionAbi,
// and a reader trusts a field only when the field lies wholly within size_bytes (a plugin built
// against a newer SDK than the host's treats the fields past it as absent). `id` and `affix_name`
// are host-owned and valid only during the callback.
typedef struct UnveilOptionAbi {
    uint32_t    size_bytes;        // sizeof(UnveilOptionAbi) as the host was built
    int32_t     index;             // the game's option number, 0-based, in display order
    int32_t     selected;          // 1 = the offer the player clicked (Confirm not pressed yet)
    int32_t     generation_type;   // 1 prefix, 2 suffix or 3 (Mods.dat GenerationType 3); a mod of
                                   // any other type makes the whole call -1
    int32_t     level;             // Mods.dat Level of the row
    uint32_t    hash32;            // Mods.dat HASH32
    int32_t     tier;              // 1 = best for the slot item's class (the number the game's
                                   // advanced tooltip shows); 0 = no tier known
    int32_t     tier_count;        // tiers of this mod for that class; 0 when tier is 0
    int32_t     value_count;       // entries used in values (0-8)
    int32_t     values[8];         // the rolled raw stat values in the mod's stat order (as
                                   // InventoryService::ReadItemMods gives an item's mods)
    uintptr_t   item_entity;       // the item in the slot (the inventory named "Unveiling1");
                                   // 0 when unreadable
    const char* id;                // Mods.dat Id, ASCII
    const char* affix_name;        // the affix name in the game's language, UTF-8
} UnveilOptionAbi;                 // 96 bytes
typedef int32_t (*PsdkUnveilOptionVisitorFn)(const UnveilOptionAbi* option, void* userdata);

// One tab of an open stash panel (HostAbi::enumerate_stash_tabs), or the
// control that opens the tab list (its list_toggle out parameter). `name` is
// host-owned and valid only during the callback (the toggle's is a static "").
// Frozen: the toggle form is filled into a plugin-owned buffer.
typedef struct StashTabAbi {
    int32_t     index;           // position in the tab list (0-based); -1 for the toggle
    int32_t     is_active;       // 1 the selected tab, 0 not, -1 the host cannot tell
    int32_t     on_screen;       // 1 when x/y/w/h is a visible, clickable on-screen rect
    float       x, y, w, h;      // client pixels, like UiService::compute_screen_rect;
                                 // filled whenever the host could compute it (also
                                 // with on_screen 0), else all 0
    const char* name;            // UTF-8 user tab name
} StashTabAbi;
typedef int32_t (*PsdkStashTabVisitorFn)(const StashTabAbi* tab, void* userdata);
typedef int32_t (*PsdkBuffVisitorFn)(const BuffAbi* buff, void* userdata);
typedef int32_t (*PsdkActiveSkillVisitorFn)(const ActiveSkillAbi* s, void* userdata);
typedef int32_t (*PsdkStatVisitorFn)(int32_t key, int32_t value, PsdkStatSource source_kind, void* userdata);
// Per-skill evaluated stat visitor (enumerate_skill_stats). set_index groups
// pairs into the stat sets the skill was evaluated with (0-based, in emission
// order); stat_id = Stats.dat ROW INDEX + 1 (the game's runtime stat key —
// same +1 bias as atlas content tokens), ascending within one set.
typedef int32_t (*PsdkSkillStatVisitorFn)(int32_t set_index, int32_t stat_id, int32_t value, void* userdata);
typedef int32_t (*PsdkTgtVisitorFn)(const TgtLocationAbi* loc, void* userdata);
typedef int32_t (*PsdkFlaskVisitorFn)(const FlaskAbi* item, void* userdata);
typedef int32_t (*PsdkCharmVisitorFn)(const CharmAbi* item, void* userdata);
typedef int32_t (*PsdkUiChildVisitorFn)(uintptr_t child_addr, int32_t index, void* userdata);
typedef void    (*PsdkEventCallbackFn)(void* userdata);

// ---------------------------------------------------------------------------
// Service vtables. Every call is SEH-guarded host-side: a bad read returns 0 /
// valid==0 rather than crashing. Grouped into HostAbi below.
// ---------------------------------------------------------------------------

// Top-level game/world state and the per-frame snapshot.
typedef struct {
    void  (*get_snapshot)(SnapshotAbi* out);
    int32_t (*get_state)(void);
    int32_t (*is_attached)(void);
    int32_t (*is_in_game)(void);
    int32_t (*is_foreground)(void);
    int32_t (*is_menu_visible)(void);
    int32_t (*is_overlay_mode)(void);
    DWORD (*get_process_id)(void);
    HWND  (*get_game_window)(void);
    void  (*get_screen_size)(float* out_w, float* out_h);
} GameServiceAbi;

// Enumerate / look up entities. watch() keeps an entity's component map fresh
// for cross-frame reads. out_* params are filled into caller-owned buffers.
typedef struct {
    void    (*enumerate)(PsdkEntityVisitorFn cb, void* userdata);
    int32_t (*find_by_id)(uint32_t id, EntityInfoAbi* out_e,
                            ComponentAddressesAbi* out_c);
    void    (*get_player)(EntityInfoAbi* out_e, ComponentAddressesAbi* out_c);
    void    (*watch)(uint32_t id);
    void    (*unwatch)(uint32_t id);
    int32_t (*is_watched)(uint32_t id);
    int32_t (*get_watched_components)(uint32_t id,
                                        ComponentAddressesAbi* out);
} EntitiesServiceAbi;

// Read a component from its address (from ComponentAddressesAbi), or walk the
// list-valued components (buffs/skills/stats/mods) via the enumerate_* calls.
typedef struct {
    int32_t (*read_life)(uintptr_t addr, LifeAbi* out);
    int32_t (*read_render)(uintptr_t addr, RenderAbi* out);
    int32_t (*read_positioned)(uintptr_t addr, PositionedAbi* out);
    int32_t (*read_targetable)(uintptr_t addr, TargetableAbi* out);
    int32_t (*read_chest)(uintptr_t addr, ChestAbi* out);
    int32_t (*read_shrine)(uintptr_t addr, ShrineAbi* out);
    int32_t (*read_stack)(uintptr_t addr, StackAbi* out);
    int32_t (*read_charges)(uintptr_t addr, ChargesAbi* out);
    int32_t (*read_player)(uintptr_t addr, PlayerAbi* out);
    int32_t (*read_animated)(uintptr_t addr, AnimatedAbi* out);
    int32_t (*read_transitionable)(uintptr_t addr, TransitionableAbi* out);
    int32_t (*read_triggerable_blockage)(uintptr_t addr, TriggerableBlockageAbi* out);
    int32_t (*read_minimap_icon)(uintptr_t addr, MinimapIconAbi* out);
    int32_t (*read_state_machine)(uintptr_t addr, StateMachineAbi* out);
    int32_t (*read_base)(uintptr_t addr, BaseAbi* out);
    int32_t (*read_mods)(uintptr_t addr, ModsAbi* out);
    int32_t (*read_stats)(uintptr_t addr, StatsAbi* out);
    int32_t (*read_buffs)(uintptr_t addr, BuffsAbi* out);
    int32_t (*read_actor)(uintptr_t addr, ActorAbi* out);
    int32_t (*read_npc)(uintptr_t addr, NpcAbi* out);
    int32_t (*read_dies_after_time)(uintptr_t addr, DiesAfterTimeAbi* out);

    void (*enumerate_buffs)(uintptr_t buffs_addr, PsdkBuffVisitorFn cb, void* ud);
    void (*enumerate_active_skills)(uintptr_t actor_addr,
                                       PsdkActiveSkillVisitorFn cb, void* ud);
    void (*enumerate_stats)(uintptr_t stats_addr, PsdkStatVisitorFn cb, void* ud);
    void (*enumerate_item_mods)(uintptr_t mods_addr, PsdkModVisitorFn cb, void* ud);
} ComponentsServiceAbi;

// Inventories and item details. scan() requests a (cheap, async) refresh; the
// read_item_* string getters use the query-then-fill convention: call with
// buf=NULL to get the required size, then again with a sized buffer.
typedef struct {
    void    (*scan)(int32_t inventory_id);
    int32_t (*get)(int32_t inventory_id, InventoryAbi* out);
    void    (*enumerate)(PsdkInventoryVisitorFn cb, void* ud);
    void    (*enumerate_items)(int32_t inventory_id,
                                  PsdkInventoryItemVisitorFn cb, void* ud);
    const char* (*get_name)(int32_t inventory_id);
    int32_t (*read_item_rarity)(uintptr_t entity_addr);
    int32_t (*read_item_stack_count)(uintptr_t entity_addr);
    size_t  (*read_item_base_type_name)(uintptr_t entity_addr,
                                          char* buf, size_t bufsize);
    size_t  (*read_item_unique_name)(uintptr_t entity_addr,
                                       char* buf, size_t bufsize);
    size_t  (*read_item_path)(uintptr_t entity_addr,
                                char* buf, size_t bufsize);
    int32_t (*read_item_mods_summary)(uintptr_t entity_addr,
                                        ItemModsSummaryAbi* out);
    void    (*enumerate_item_mods_by_entity)(uintptr_t entity_addr,
                                               PsdkModVisitorFn cb, void* ud);
} InventoryServiceAbi;

// One UI element's screen rect; ok==0 means the element could not be projected.
typedef struct { float x, y, w, h; int32_t ok; } PsdkScreenRectAbi;

// Walk the game's UI tree. follow_path indexes child-by-child from a root;
// the string getters use the query-then-fill convention (buf=NULL for size).
// get_string_id and get_text return the element's localized display text as
// UTF-8 bytes; they do not return the locale-independent control name.
typedef struct {
    int32_t (*read)(uintptr_t addr, UiElementAbi* out);
    void    (*enumerate_children)(uintptr_t addr, PsdkUiChildVisitorFn cb,
                                     void* ud);
    uintptr_t (*get_child_at)(uintptr_t addr, int32_t index);
    uintptr_t (*follow_path)(uintptr_t root, const int32_t* indices,
                                int32_t count);
    int32_t (*is_visible)(uintptr_t addr);
    size_t  (*get_string_id)(uintptr_t addr, char* buf, size_t bufsize);
    size_t  (*get_text)(uintptr_t addr, char* buf, size_t bufsize);
    int32_t (*compute_screen_rect)(uintptr_t addr, float* x, float* y,
                                       float* w, float* h);
    uintptr_t (*get_game_ui_root)(void);
    uintptr_t (*get_ui_root)(void);
    int32_t (*get_cull_value)(void);
    // string_id is UTF-8 and is compared with each direct child's StringId as
    // UTF-8 - the form get_string_id / get_text return (desktop 347+; older hosts
    // compared a '?'-narrowed StringId, so a non-ASCII id never matched).
    uintptr_t (*find_panel_by_string_id)(uintptr_t parent, const char* string_id);
} UiServiceAbi;

// Project coordinates to screen. All return 0 if the point is off-screen / the
// relevant map isn't visible.
typedef struct {
    int32_t (*world_to_screen)(float wx, float wy, float wz,
                                  float* sx, float* sy);
    int32_t (*grid_to_large_map)(float gx, float gy, float world_z,
                                    float* sx, float* sy);
    int32_t (*grid_to_mini_map)(float gx, float gy, float world_z,
                                   float* sx, float* sy);
    void    (*get_large_map_transform)(MapTransformAbi* out);
    void    (*get_mini_map_transform)(MapTransformAbi* out);
} RenderServiceAbi;

// Terrain queries. The grid handles own a snapshot — release before re-pinning.
typedef struct {
    void  (*get_walkable_grid)(WalkableGridHandleAbi* out);
    void  (*get_height_grid)(HeightGridHandleAbi* out);
    // One grid cell of the packed walkable grid (1 = walkable). Hosts that
    // predate enumerate_area_rooms read the wrong byte; on those, decode
    // get_walkable_grid instead.
    int32_t (*is_walkable)(int32_t gx, int32_t gy);
    float (*get_terrain_height)(int32_t gx, int32_t gy);
    float (*get_world_to_grid_convertor)(void);
    void  (*enumerate_tgt_locations)(PsdkTgtVisitorFn cb, void* ud);
} TerrainServiceAbi;

// Raw game-memory reads. The string getters use the query-then-fill convention
// (buf=NULL for required size). read_std_vector: pass element_size and the
// in/out count (in = buffer capacity, out = elements available).
typedef struct {
    int32_t (*read)(uintptr_t addr, void* buf, size_t size);
    size_t  (*read_string)(uintptr_t addr, char* buf, size_t bufsize);
    size_t  (*read_wstring)(uintptr_t addr, wchar_t* buf, size_t bufsize);
    size_t  (*read_std_wstring)(uintptr_t container_addr,
                                  wchar_t* buf, size_t bufsize);
    int32_t (*read_std_vector)(uintptr_t container_addr, int32_t element_size,
                                   void* out_buf, int32_t* in_out_count);
    uintptr_t (*get_base_address)(void);
    uintptr_t (*get_module_size)(void);
    uintptr_t (*get_pattern_address)(const char* pattern_name);
} MemoryServiceAbi;

// level is "info" / "warn" / "error".
typedef struct {
    void (*log)(const char* level, const char* message);
} LogServiceAbi;

// Subscribe to host events; keep the token to unsubscribe (also auto-cleared
// on unload). The callback runs on the host thread that raised the event.
typedef struct {
    uint64_t (*subscribe)(PsdkEventKind event_kind, PsdkEventCallbackFn cb,
                              void* userdata);
    void     (*unsubscribe)(uint64_t token);
} EventsServiceAbi;

// Per-plugin overlay requests. plugin_token is any stable per-plugin pointer
// (e.g. `this`); the host auto-clears a plugin's requests on unload.
typedef struct {
    void (*set_include_sleeping_entities)(void* plugin_token, int32_t enable);
    void (*set_wants_overlay_input)(void* plugin_token, int32_t enable);
} OverlayServiceAbi;

// Convenience access to the utility belt (life/mana flasks + charms). Empty
// slots come back with valid==0. Slot counts are 2 flasks / 3 charms today.
typedef struct {
    int32_t (*get_flask)(int32_t slot, FlaskAbi* out);
    int32_t (*get_charm)(int32_t slot, CharmAbi* out);
    void (*enumerate_flasks)(PsdkFlaskVisitorFn cb, void* userdata);
    void (*enumerate_charms)(PsdkCharmVisitorFn cb, void* userdata);
    int32_t (*flask_slot_count)(void);
    int32_t (*charm_slot_count)(void);
} FlasksServiceAbi;

// Item prices from the host PriceService (poe.ninja by default, poe2scout as the
// alternative — Settings → Prices). lookup_price returns 1
// when the name resolved; out fields are in chaos / divine / exalted units.
typedef struct { int32_t found; float chaos; float divine; float exalt; char category[32]; } PriceResultAbi;
typedef struct { int32_t loaded; int32_t total_items; float divine_in_chaos;
                 float exalted_in_chaos; int32_t cats_ok, cats_pending, cats_failed; } PriceStatusAbi;
typedef struct {
    int32_t (*lookup_price)(const char* name, PriceResultAbi* out);
    void    (*get_rates)(float* divine_in_chaos, float* exalted_in_chaos);
    void    (*get_status)(PriceStatusAbi* out);
} PricesServiceAbi;

// Runeshape devices (Expedition2Encounter) resolved by RuneshapeResolver.
// One reward slot per recipe; reward_count / best_index live in RuneshapeAbi
// so the visitor can pre-allocate. enumerate_rewards passes rewards for the
// matching entity_id — call after enumerate_runeshapes per item.
typedef struct {
    char    name[48];
    int32_t count;
    float   unit_chaos;
    float   total_chaos;
    int32_t priced;
    // --- APPEND-ONLY (rune propagation, 0.5.4). Passed by const ptr per visitor
    //     callback, so older plugins safely read only the prefix above. ---
    char    propagating_runes[64];  // rune(s) at this recipe's propagating slot(s); "" if none
    int32_t propagating_count;      // number of propagating runes for this reward
    int32_t propagating_has_rare;   // 1 if any propagating rune is rare (idx 23-32)
    // --- APPEND-ONLY (rune weights) ---
    int32_t combo_weight;           // sum of user per-rune weights over this recipe's slots
    int32_t recipe_size;            // number of rune slots in this recipe
} RuneshapeRewardAbi;

typedef struct {
    uint64_t entity_id;
    uint32_t color;
    int32_t  is_unique;
    int32_t  hole_count;
    char     anchor_name[32];
    int32_t  reward_count;
    int32_t  best_index;
    // --- APPEND-ONLY (rune propagation, 0.5.4) ---
    int32_t  propagating_slots[4];   // raw propagating slot indices; unused entries = -1
    int32_t  propagating_slot_count; // number of valid entries in propagating_slots (0..4)
    // --- APPEND-ONLY (rune weights) ---
    int32_t  combo_weight;           // best recipe-combination weight at this station
    // --- APPEND-ONLY (anchor rune identity) ---
    int32_t  anchor_rune_idx;        // Expedition2Runes row of the anchor rune; -1 = anchor-less unique
    int32_t  anchor_pos;             // anchor slot position (0-based, < hole_count)
    // --- APPEND-ONLY (completion state) ---
    int32_t  completed;              // 1 = collected or broken/unavailable (host hides it on the radar)
    // --- APPEND-ONLY (best recipe composition) ---
    int32_t  best_rune_count;        // valid entries in best_runes (0 = unknown, show anchor only)
    int32_t  best_runes[12];         // per-slot rune idx of the best-priced recipe; -1 = empty slot
} RuneshapeAbi;

typedef int32_t (*PsdkRuneshapeVisitorFn)(const RuneshapeAbi*, void*);
typedef int32_t (*PsdkRuneshapeRewardVisitorFn)(const RuneshapeRewardAbi*, void*);

typedef struct {
    void (*enumerate_runeshapes)(PsdkRuneshapeVisitorFn cb, void* ud);
    void (*enumerate_rewards)(uint64_t entity_id, PsdkRuneshapeRewardVisitorFn cb, void* ud);
} RuneshapeServiceAbi;

// ---- Atlas service ----------------------------------------------------------
// Live endgame-atlas panel data (nodes / per-anchor adjacency / selection
// vectors / Rite line seed / eligibility weights), read host-side through the
// GameLibrary atlas offsets — the same single source the built-in Atlas
// overlay uses — so atlas plugins (ForetoldRewards) need no raw memory reads.
// Every call resolves the panel fresh (mouse UI path, controller hint
// fallback) and yields nothing when the panel is absent.

// Per-node detail mask for enumerate_nodes. BASIC costs ONE bulk read for the
// whole node vector; RECORD/UISTATE add one small read per node and NAME a
// multi-hop string walk per node — request only what the call site needs.
typedef enum {
    PSDK_ATLAS_NODE_BASIC   = 0,        // grid + ui_addr + extra_addr only
    PSDK_ATLAS_NODE_RECORD  = 1 << 0,   // + marker / flags (ExtraPtr record)
    PSDK_ATLAS_NODE_UISTATE = 1 << 1,   // + biome / map_state (node UI element)
    PSDK_ATLAS_NODE_NAME    = 1 << 2,   // + name (WorldAreas row walk — expensive)
    PSDK_ATLAS_NODE_ALL     = 0x7,
} PsdkAtlasNodeDetail;

typedef struct {
    int32_t   grid_x;           // AtlasNodes grid coords — stable per map (node
    int32_t   grid_y;           //   ADDRESSES churn every frame; grids do not)
    uintptr_t ui_addr;          // node UI widget (screen-rect target); may be 0
    uintptr_t extra_addr;       // per-node data record (marker/flags home); may be 0
    uint32_t  marker;           // RECORD: Rite line-map type. 0 = not a line map /
                                //   entry not yet loaded; 0x47B = line map with NO
                                //   foretold reward; other non-zero = reward map
    uint32_t  flags;            // RECORD: bit0 = AccessibleNow, bit1 = Completed
    int32_t   biome;            // UISTATE: EndGameMapBiomes _rid (9 = Breach Stronghold)
    int32_t   map_state;        // UISTATE: low 2 bits; bit1 = completed ("Map Attempted")
    char      name[64];         // NAME: UTF-8 display name; "" when unresolved
} AtlasNodeAbi;

// One per-anchor adjacency entry (the Rite "conn table"). Slot ORDER is
// preserved and meaningful: the reward fn's neighbour rank derives from it.
typedef struct {
    int32_t key_x, key_y;       // anchor map grid
    int32_t neighbor_count;     // valid entries below (0..5); unused slots dropped
    int32_t neighbor_x[5];
    int32_t neighbor_y[5];
} AtlasConnAbi;

typedef struct { int32_t x, y; } AtlasGridAbi;                 // one selection-vector grid
typedef struct { int32_t key; int32_t value; } AtlasWeightAbi; // one RAW weight row (keys repeat — dedup-sum client-side)

typedef int32_t (*PsdkAtlasNodeVisitorFn)(const AtlasNodeAbi*, void*);
typedef int32_t (*PsdkAtlasConnVisitorFn)(const AtlasConnAbi*, void*);
typedef int32_t (*PsdkAtlasGridVisitorFn)(const AtlasGridAbi*, void*);
typedef int32_t (*PsdkAtlasWeightVisitorFn)(const AtlasWeightAbi*, void*);

typedef struct {
    // --- FROZEN (2026-07-07): `HostAbi::sekhema` was appended after
    //     `HostAbi::atlas`, so appending here would shift it. Extend via new
    //     HostAbi tail functions instead. ---
    // Atlas panel address (0 = panel absent / not in game). Also usable as the
    // panel-change signal: stable while the panel object lives.
    uintptr_t (*get_panel)(void);
    // Visit every atlas node. detail = PsdkAtlasNodeDetail bit mask.
    void (*enumerate_nodes)(int32_t detail, PsdkAtlasNodeVisitorFn cb, void* ud);
    // Visit the per-anchor adjacency table (Rite line connectivity; viewport-
    // dependent — it grows/shrinks with the loaded atlas region).
    void (*enumerate_connections)(PsdkAtlasConnVisitorFn cb, void* ud);
    // Visit a selection vector: which = 0 -> A (revealed Rite-line "purple"
    // maps), which = 1 -> B (selected anchors, in pick order).
    void (*get_selection)(int32_t which, PsdkAtlasGridVisitorFn cb, void* ud);
    // Rite reward-selection seed (non-zero only while a Rite line is active on
    // the open atlas). Returns 1 + writes *out when the panel resolved, else 0.
    int32_t (*get_line_seed)(uint32_t* out);
    // Visit the raw eligibility-weight rows (panel -> server data -> gold data
    // -> weights vector). The path-cap stat id is key 26379 (0.5.4).
    void (*enumerate_weights)(PsdkAtlasWeightVisitorFn cb, void* ud);
    // Resolve one node's display name (ui_addr = AtlasNodeAbi::ui_addr) into a
    // UTF-8 buffer — the cheap lazy alternative to PSDK_ATLAS_NODE_NAME.
    // Returns the length written (excl. NUL), or 0 when unresolved.
    int32_t (*get_node_name)(uintptr_t ui_addr, char* out, int32_t out_size);
} AtlasServiceAbi;

// ---- Sekhema service --------------------------------------------------------
// Trial of the Sekhemas floor-map data (FloorData room graph / choices /
// content FK rows) plus the StateMachine flag reads trial objects need, read
// host-side through the GameLibrary SekhemaTrial / DatTable / StateMachine
// offsets — so trial plugins (SekhemaHelper) carry no raw memory offsets.
// The graph calls take the trial panel UI address explicitly: plugins keep
// their own panel discovery (UI paths / BFS probing via probe_floor), or use
// get_panel for the host's direct child-index resolution. The fail-closed
// bounds live host-side: layers/rooms accepted in [1,64]/[0,64], connections
// capped at 16, content entries at 512.

// Floor header: dynamic per-run state (one get_floor call) + the per-layer
// room counts of the static graph. layer_count trusts room_counts/choices up
// to 64 entries.
typedef struct {
    int32_t   valid;            // 1 = FloorData resolved (layer_count in [1, 64])
    int32_t   layer_count;
    uintptr_t floor_data;       // resolved FloorData base (change/diagnostic signal)
    int32_t   room_counts[64];  // rooms per layer
    uint8_t   choices[64];      // per-layer chosen room index; 0xFF = none
    uint8_t   counter;          // raw counter byte; (counter & 7) = choices made
    uint8_t   _pad[7];
} SekhemaFloorAbi;

// One room of the static floor graph (immutable for a whole floor).
typedef struct {
    int32_t layer;              // 0-based layer index
    int32_t index;              // room index within its layer
    int32_t connection_count;   // valid entries below (0..16)
    uint8_t connections[16];    // room indices in the NEXT layer
} SekhemaRoomAbi;

// One resolved content FK pair. Both strings are resolved unconditionally;
// dispatch on table_path and read only the field meaningful for that table
// (SanctumRooms -> row_id, SanctumPersistentEffects -> row_name) — the other
// may hold noise where the row layout differs. All strings UTF-8, truncated.
typedef struct {
    uintptr_t row_addr;         // DAT row object (identity/change signal)
    uintptr_t table_addr;       // DAT table object
    char      table_path[128];  // in-memory .dat table path ("" unreadable)
    char      row_id[96];       // the row's Id string (e.g. "Caverns_Arena_03")
    char      row_name[160];    // the row's display name (localized)
} SekhemaContentFkAbi;

// One content entry: which (layer, room) it decorates + its FK pairs. The
// target bytes are delivered as read — bounds-check against the graph before
// joining (entries can reference hidden/out-of-range rooms).
typedef struct {
    int32_t layer;
    int32_t room_index;
    int32_t fk_count;           // valid entries in fks (0..3), compacted
    int32_t _pad;
    SekhemaContentFkAbi fks[3];
} SekhemaContentAbi;

typedef int32_t (*PsdkSekhemaRoomVisitorFn)(const SekhemaRoomAbi*, void*);
typedef int32_t (*PsdkSekhemaContentVisitorFn)(const SekhemaContentAbi*, void*);

typedef struct {
    // --- APPEND ONLY: add new functions at the END, never reorder. Valid only
    //     while `HostAbi::sekhema` stays the LAST HostAbi member; after that the
    //     struct is frozen — extend via new HostAbi tail functions instead. ---
    // Host-resolved trial panel (the trial panel under GameUI, gated on a
    // non-null floor-object pointer). 0 = absent / controller mode / not in game.
    uintptr_t (*get_panel)(void);
    // Cheap probe (~6 reads): does ui_addr resolve a FloorData whose layer
    // vector counts in [1, 64]? Returns the layer count, 0 = not a trial floor.
    // Intended as the per-node pre-filter for plugin-side panel BFS.
    int32_t (*probe_floor)(uintptr_t ui_addr);
    // Floor header (see SekhemaFloorAbi). Returns 1 + fills *out when a
    // FloorData resolves from panel_addr (with the panel-parent fallback),
    // else 0 with *out zeroed.
    int32_t (*get_floor)(uintptr_t panel_addr, SekhemaFloorAbi* out);
    // Visit every room of the static floor graph in (layer, index) order.
    void (*enumerate_rooms)(uintptr_t panel_addr, PsdkSekhemaRoomVisitorFn cb, void* ud);
    // Visit every content entry (FK rows resolved to id/name strings).
    void (*enumerate_content)(uintptr_t panel_addr, PsdkSekhemaContentVisitorFn cb, void* ud);
    // StateMachine used/collected/closed flag (first byte past the component
    // header; crystals/levers/portals/chest-likes). Returns 1 + writes *out_used
    // (0 active / 1 used) when state_machine_addr != 0 and the host is attached.
    int32_t (*get_room_used_flag)(uintptr_t state_machine_addr, int32_t* out_used);
    // One shared-state VALUE from a StateMachine's values vector (8 bytes per
    // define_shared_state entry, define order — door open/activate states).
    // Returns 1 + writes *out_value; 0 when the vector is empty/oversized (>64)
    // or index is out of range.
    int32_t (*get_state_machine_value)(uintptr_t state_machine_addr, int32_t index,
                                       uint64_t* out_value);
    // A UI element's StringId StdWString as UTF-8 — the field trial-HUD leaves
    // render their numbers into (NOT the get_text field). Returns the length
    // written (excl. NUL), or 0 when empty/unreadable.
    int32_t (*get_ui_string_id)(uintptr_t ui_addr, char* out, int32_t out_size);
} SekhemaServiceAbi;

// An informational window drawn through the host (HostAbi::info_window_begin,
// desktop 366+): a counter, a list, a timer. The host gives it a gear menu (Lock
// window; Game overlay mode, off = the window leaves the game and can be placed
// anywhere on the screens; Reset position; Close when io_open is given) and
// remembers its place per mode in its own store, keyed by the plugin's info id and
// window_id, so the plugin stores no position for it. Standalone struct: the host
// reads only what size_bytes covers; fields are only ever appended.
typedef struct InfoWindowDescAbi {
    uint32_t    size_bytes;        // sizeof(InfoWindowDescAbi) as the plugin was built
    const char* window_id;         // stable per plugin: 1-48 characters of [A-Za-z0-9_.-]
    const char* title;             // UTF-8 title bar text; NULL or "" = none (flags decide
                                   // whether there is a title bar: ImGuiWindowFlags_NoTitleBar)
    int32_t     imgui_flags;       // ImGuiWindowFlags of the in-game window (click-through etc.)
    float       default_x;         // in-game default position (overlay pixels)
    float       default_y;
    float       default_w;         // resizable windows: default size; 0 = ImGui's
    float       default_h;
    float       legacy_x;          // the plugin's own saved in-game position from before:
    float       legacy_y;          //   seeds the host's store once; both exactly -1 = none
    int32_t     legacy_collapsed;  // -1 none, 0 / 1
} InfoWindowDescAbi;

// What info_window_begin started (filled up to the plugin's size_bytes).
typedef struct InfoWindowFrameAbi {
    uint32_t size_bytes;           // sizeof(InfoWindowFrameAbi) as the plugin was built
    int32_t  visible;              // 1: draw the contents (0 while collapsed)
    int32_t  detached;             // 1: drawn outside the game (Game overlay mode off)
    int32_t  interactive;          // 1: the window takes the mouse this frame
} InfoWindowFrameAbi;

// Controller output as one plugin sees it (HostAbi::gamepad_get_status, desktop
// 366+). Standalone struct: the host fills only what size_bytes covers; fields are
// only ever appended.
typedef struct GamepadStatusAbi {
    uint32_t size_bytes;           // sizeof(GamepadStatusAbi) as the plugin was built
    int32_t  status;               // PSDK_GAMEPAD_STATUS_*: the host's controller output
    int32_t  port;                 // XInput user index (0-3) while READY / NOT_IN_FRONT;
                                   //   -1 for native controllers or unavailable output. Use status for readiness.
    int32_t  controller_ui;        // 1: the game shows its controller UI, 0: its mouse /
                                   //   keyboard UI, -1: unknown (not in game)
    int32_t  requested;            // 1: this plugin holds a gamepad_request_output
} GamepadStatusAbi;

// One item's shop listing: its note, the price in it and the lock
// state. Standalone struct owned by the plugin: the host fills only what size_bytes
// covers (at least through flags), writes the number of bytes it filled back into
// size_bytes, and leaves bytes it does not know untouched; fields are only ever
// appended.
typedef struct ItemListingAbi {
    uint32_t size_bytes;           // sizeof(ItemListingAbi) as the plugin was built
    uint32_t flags;                // PSDK_LISTING_*
    int64_t  lock_until_unix;      // when the lock ends, unix seconds; 0 = none. An estimate:
                                   //   the server lifts the lock, sometimes earlier
    double   amount;               // the price (> 0, not always whole); valid with HAS_PRICE
    int32_t  price_kind;           // PSDK_LISTING_PRICE_*: the note's leading word
    int32_t  note_bytes;           // full UTF-8 length of the note, without the NUL
    char     currency[32];         // the currency code as the note wrote it, ASCII, e.g.
                                   //   "divine"; "" without HAS_PRICE
} ItemListingAbi;                  // 64 bytes

// The root table handed to every plugin. version must equal PLUGIN_SDK_VERSION;
// trust a field only when size_bytes covers it. Everything below d3d_device is
// an APPEND-ONLY tail — add new host functions here, never in the middle.
typedef struct HostAbi {
    uint32_t              version;
    uint32_t              size_bytes;
    GameServiceAbi        game;
    EntitiesServiceAbi    entities;
    ComponentsServiceAbi  components;
    InventoryServiceAbi   inventory;
    UiServiceAbi          ui;
    RenderServiceAbi      render;
    TerrainServiceAbi     terrain;
    MemoryServiceAbi      memory;
    LogServiceAbi         log;
    EventsServiceAbi      events;
    void*                 imgui_context;   // ImGuiContext* — set before drawing
    void*                 d3d_device;      // ID3D11Device* — for texture upload

    // --- append-only tail ---
    // Resolve a WorldItem container into its inner item entity (both buffers).
    int32_t (*get_world_item_inner)(uintptr_t container_addr,
                                    EntityInfoAbi* out_e,
                                    ComponentAddressesAbi* out_c);

    OverlayServiceAbi overlay;
    FlasksServiceAbi flasks;

    // Movement route by ENTITY address (host resolves the Pathfinding comp).
    int32_t (*read_pathfinding)(uintptr_t entity_addr, PathfindingAbi* out);

    // Current action (flags + target cell) from an Actor component address.
    int32_t (*read_actor_action)(uintptr_t actor_addr, ActorActionAbi* out);

    // Enumerate a monster's rolled mods from its ObjectMagicProperties
    // component address (ComponentAddressesAbi::omp). Detects monster modifiers
    // at spawn, before any related buff. Append-only tail (2026-06-07).
    void (*enumerate_monster_mods)(uintptr_t omp_addr,
                                   PsdkMonsterModVisitorFn cb, void* ud);

    // Batch-project N UI elements to screen rects in one ABI hop (shared-
    // ancestor memo). MUST live on the HostAbi tail, NOT inside UiServiceAbi:
    // services are embedded by value, so growing a mid-struct service shifts
    // every field after it and breaks already-compiled plugins. Append-only
    // tail (moved off UiServiceAbi 2026-06-16 to restore that ABI compat).
    int32_t (*compute_screen_rects)(const uintptr_t* addrs, int32_t count,
                                    PsdkScreenRectAbi* out);

    // Enumerate buffs AGGREGATED by name: duplicate-named status effects
    // (e.g. each Chayula breach charge is its own StatusEffect instance)
    // collapse into ONE entry whose `charges` = the first instance's raw
    // charges + 1 per additional instance — matching the in-game charge-stack
    // icon and the host Debug "Chg" column (mirrors GameData::Buffs::
    // StatusEffects()). The plain ComponentsService enumerate_buffs returns the
    // raw per-instance list, so single-instance buffs (power/frenzy charges that
    // already carry their count) read identically either way; only multi-
    // instance stacks differ. Append-only tail (2026-06-16).
    void (*enumerate_buffs_aggregated)(uintptr_t buffs_addr,
                                       PsdkBuffVisitorFn cb, void* ud);

    // Item prices from the host PriceService. Append-only tail (2026-06-17).
    PricesServiceAbi prices;

    // Runeshape devices (Expedition2Encounter) with per-entity rewards.
    // Append-only tail (2026-06-17).
    RuneshapeServiceAbi runeshape;

    // Resolve an item name to its host-cached icon PNG path (absolute UTF-8) in a
    // PLUGIN-OWNED buffer. Returns 1 + writes a NUL-terminated path when an icon is
    // cached, else 0. Append-only tail (2026-06-18). NEVER add this to PriceResultAbi
    // (that struct is filled into a plugin buffer — growing it overruns old plugins).
    int32_t (*lookup_price_icon)(const char* name, char* out_path, int32_t out_path_size);

    // Character gold counter — the amount shown on the in-game inventory gold
    // display. Returns the current gold, or 0 when not in game / unavailable.
    // Sourced from the host's ServerData snapshot. Append-only tail (2026-06-24).
    int32_t (*get_gold)(void);

    // Format a stat key + value(s) into in-game-style text using the host's .csd
    // stat-description set (the same formatting the Debug panel uses). Writes a
    // NUL-terminated UTF-8 string into `out` (truncated to out_size); returns the
    // length written (excl. NUL), or 0 if unavailable. Append-only tail
    // (2026-06-24, after get_gold).
    int32_t (*format_stat_description)(const char* stat_key, float v0, float v1,
                                       char* out, int32_t out_size);

    // Read an inventory item's base defensive values into out4 = {armour,
    // evasion, energy_shield, ward}. Returns 1 if the item has an Armour
    // component (out4 always written, zeroed when absent), else 0. Append-only
    // tail (2026-06-24).
    int32_t (*read_item_base_stats)(uintptr_t entity_addr, int32_t* out4);

    // Read an item's aggregated stats (StatsFromMods) as flat {id,value} pairs
    // into out_pairs (capacity 2*max_pairs ints). Returns the TOTAL pair count
    // (may exceed max_pairs; only max_pairs are written). Append-only tail
    // (2026-06-24).
    int32_t (*read_item_aggregated_stats)(uintptr_t entity_addr, int32_t* out_pairs,
                                          int32_t max_pairs);

    // Read a ground effect from an ENTITY address: the host resolves the
    // "GroundEffect" component (not in ComponentAddressesAbi, so it takes the
    // entity address like read_pathfinding) and its groundeffects.datc64 row,
    // exposing the type Id / radius / visuals so a plugin can distinguish the
    // many same-pathed VisibleServerGroundEffect entities. Append-only tail
    // (2026-06-25).
    int32_t (*read_ground_effect)(uintptr_t entity_addr, GroundEffectAbi* out);

    // Whether the host Radar -> RuneShape "Show weights on map" toggle is ON.
    // Overlay plugins gate their rune-weight chips on it so weight display
    // follows the one host-side switch. Returns 0/1. Append-only tail
    // (2026-07-03).
    int32_t (*get_runeshape_weights_shown)(void);

    // Raw WorldArea id of the current zone (e.g. "Sanctum_1",
    // "Sanctum_2_Foyer_1"). Carries the Trial-of-the-Sekhemas FLOOR number even
    // when room content is hidden on the map (relic "The Burden of Leadership"),
    // where the localized display name and the numeric hash do not. Writes a
    // NUL-terminated UTF-8 string into `out` (truncated to out_size); returns the
    // length written (excl. NUL), or 0 if unavailable. Append-only tail
    // (2026-07-06).
    int32_t (*get_area_id)(char* out, int32_t out_size);

    // Genesis-tree (Hiveblood) resource counter. Host walks the pattern-anchored
    // chain (GameOffsets::Objects::Hiveblood). Returns 1 + writes *out on success,
    // 0 when not in game / chain broken. Append-only tail (2026-07-07).
    int32_t (*get_hiveblood)(int32_t* out);

    // Live endgame-atlas panel data (nodes / adjacency / selection / line seed /
    // weights / node names), read host-side via the GameLibrary atlas offsets.
    // Embedded by-value: FROZEN since `sekhema` was appended after it —
    // extensions must land as new HostAbi tail functions (the UiServiceAbi /
    // compute_screen_rects lesson). Append-only tail (2026-07-07, after
    // get_hiveblood).
    AtlasServiceAbi atlas;

    // Trial of the Sekhemas floor-map data (room graph / choices / content FK
    // rows) + StateMachine flag reads, read host-side via the GameLibrary
    // SekhemaTrial offsets. Embedded by-value: FROZEN since
    // enumerate_skill_stats was appended after it — extensions must land as
    // new HostAbi tail functions. Append-only tail (2026-07-07, after atlas).
    SekhemaServiceAbi sekhema;

    // Evaluated per-skill stat sets. skill_details_addr is the
    // ActiveSkillAbi::skill_details_addr of a skill enumerated THIS frame
    // (addresses go stale across frames/area changes; a stale address safely
    // yields no visits). Emits sorted {stat_id, value} pairs grouped by
    // set_index. Set 0 is the skill's CURRENT-CONTEXT stat set — present on
    // every skill, persistent, and the source of the in-game skills-panel DPS
    // line; subsequent sets are the per-part stat sets (summon/command skills
    // keep their minion stats there). stat_id = Stats.dat row index + 1;
    // values are raw int32, many x100 fixed-point (runtime ids on PoE2 1.0:
    // 690 aps*100, 691 dps*100, 694 cps*100, 1964/1965 avg dmg*100, 693 base
    // cast time ms, 2062 show-average-instead-of-dps flag; the ids move with
    // the game's Stats table, match them by Stats.dat Id). The DPS family is computed for
    // displayed contexts; alt contexts (infusion tabs, weapon swap) are
    // transient — absence means "not evaluated", not zero. Works for ANY
    // actor's skills, including minions. Append-only tail (2026-07-09).
    void (*enumerate_skill_stats)(uintptr_t skill_details_addr,
                                  PsdkSkillStatVisitorFn cb, void* userdata);

    // Area/map modifiers — the rendered area-info panel lines (map mods). Host
    // reads the AreaInstance's two map-stat containers (final values in one ∩
    // membership in the other) and renders each via the generated Stats.dat/.csd template
    // table (GameLibrary MapModTemplates). Visitor delivers one display line per
    // call, in panel order; `text` is valid only for the duration of the call.
    // Empty outside a map. stat_row_index = the runtime stat key (Stats.dat row
    // index + 1, see AreaModAbi); value is the raw final stat value. For the
    // stat's Stats.dat Id string use enumerate_area_mods_ex. Append-only tail
    // (2026-07-18, after enumerate_skill_stats).
    void (*enumerate_area_mods)(PsdkAreaModVisitorFn cb, void* userdata);

    // Price database revision. Changes on snapshot publication, selection and
    // custom-price edits even when currency rates are identical. Zero means
    // unavailable; older hosts omit this optional tail. Append-only (2026-09-12).
    uint64_t (*get_prices_revision)(void);

