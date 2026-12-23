struct ItemMods {
    int Rarity = 0;
    int ItemLevel = 0;
    int RequiredLevel = 0;
    int CraftedModCount = 0;
    bool IsIdentified = false;
    bool IsCorrupted = false;
    bool IsSplit = false;
    bool IsMirrored = false;
    bool IsRelic = false;
    bool IsSynthesised = false;
    std::vector<Mod> ImplicitMods;
    std::vector<Mod> ExplicitMods;
    std::vector<Mod> EnchantMods;
    std::vector<Mod> HellscapeMods;
    std::vector<Mod> CrucibleMods;
    bool Valid = false;
};

// One monster modifier from an ObjectMagicProperties component
// (ComponentsService::EnumerateMonsterMods). Match on Id (most stable),
// Metadata, or a hash. Metadata is empty for non-monster mods.
struct MonsterMod {
    std::string Id;        // Mods.dat Id, e.g. "MonsterAbyssLightlessFaction1"
    std::string Name;      // Mods.dat Name (display), e.g. "Abyssal"; localized UTF-8 (host 347+)
    std::string Metadata;  // Mods.dat MonsterMetadata, e.g. "Metadata/.../LightlessWells"
    uint16_t    Hash16 = 0;          // e.g. 0x63D1
    uint32_t    Hash32 = 0;          // e.g. 0xBFDA2A36
    int         GenerationType = 0;  // 1=Prefix 2=Suffix 3=Implicit

    static MonsterMod FromAbi(const MonsterModAbi& a, const HostAbi* abi) {
        MonsterMod m;
        m.Id             = FetchString(a.id_addr, abi);
        m.Name           = FetchString(a.display_name_addr, abi);
        m.Metadata       = FetchString(a.metadata_addr, abi);
        m.Hash16         = a.hash16;
        m.Hash32         = a.hash32;
        m.GenerationType = a.generation_type;
        return m;
    }
};

// A ground effect read from a VisibleServerGroundEffect entity's "GroundEffect"
// component (ComponentsService::ReadGroundEffect, by ENTITY address). Lets a
// plugin tell apart the many same-pathed ground effects and draw an accurate
// world-space area. Match on TypeId — the stable, patch-independent key. The
// entity's world position comes from the entity itself (Entity / Positioned /
// Render), so it is not duplicated here.
struct GroundEffect {
    bool        Valid = false;
    std::string TypeId;        // groundeffecttypes.Id — the stable key, e.g. "ShockedGround"
    float       Radius = 0.f;  // world units (e.g. 190.0); 0 = unset by this variant
    std::string EndEffect;     // end behaviour: "fadeout" / "close" / "end"
    std::string BuffVisual1;   // buffvisuals.Id, e.g. "ground_fire_burn_white" (empty if unset)
    std::string BuffVisual2;   // buffdefinitions.Name, e.g. "ground_tar_gold" (empty if unset)
    std::string AoFile;        // first .ao/.aoc visual path (empty if none)
    uintptr_t   GroundEffectsRowAddr = 0;     // raw groundeffects.datc64 row ptr (session-stable)
    uintptr_t   GroundEffectTypesRowAddr = 0; // raw groundeffecttypes.datc64 row ptr

    static GroundEffect FromAbi(const GroundEffectAbi& a, const HostAbi* abi) {
        GroundEffect g;
        g.Valid                    = a.valid != 0;
        g.Radius                   = a.radius;
        g.TypeId                   = FetchWStringNarrow(a.type_id_addr, abi);
        g.EndEffect                = FetchWStringNarrow(a.end_effect_addr, abi);
        g.BuffVisual1              = FetchWStringNarrow(a.buff_visual1_addr, abi);
        g.BuffVisual2              = FetchWStringNarrow(a.buff_visual2_addr, abi);
        g.AoFile                   = FetchWStringNarrow(a.ao_file_addr, abi);
        g.GroundEffectsRowAddr     = a.ground_effects_row;
        g.GroundEffectTypesRowAddr = a.ground_effect_types_row;
        return g;
    }
};

struct UiElement {
    uintptr_t ParentAddress = 0;
    int       ChildCount = 0;
    float     RelativeX = 0, RelativeY = 0;
    float     PositionModX = 0, PositionModY = 0;
    float     UnscaledWidth = 0, UnscaledHeight = 0;
    float     LocalScaleMultiplier = 1.f;
    uint32_t  Flags = 0;
    uint16_t  ElementType = 0;
    uint8_t   ScaleIndex = 0;
    bool      IsVisible = false;
    bool      HasPositionModifier = false;
    uintptr_t StringIdAddress = 0;
    bool      Valid = false;

    static UiElement FromAbi(const UiElementAbi& a) {
        UiElement u;
        u.ParentAddress         = a.parent_addr;
        u.ChildCount            = a.child_count;
        u.RelativeX             = a.relative_x;
        u.RelativeY             = a.relative_y;
        u.PositionModX          = a.position_mod_x;
        u.PositionModY          = a.position_mod_y;
        u.UnscaledWidth         = a.unscaled_width;
        u.UnscaledHeight        = a.unscaled_height;
        u.LocalScaleMultiplier  = a.local_scale_multiplier;
        u.Flags                 = a.flags;
        u.ElementType           = a.element_type;
        u.ScaleIndex            = a.scale_index;
        u.IsVisible             = a.is_visible != 0;
        u.HasPositionModifier   = a.has_position_modifier != 0;
        u.StringIdAddress       = a.string_id_addr;
        u.Valid                 = a.valid != 0;
        return u;
    }
};

struct MapTransform {
    float CenterX = 0, CenterY = 0;
    float ScaleX = 0, ScaleY = 0;
    float PlayerGridX = 0, PlayerGridY = 0;
    bool  IsVisible = false;

    static MapTransform FromAbi(const MapTransformAbi& a) {
        MapTransform m;
        m.CenterX     = a.center_x;
        m.CenterY     = a.center_y;
        m.ScaleX      = a.scale_x;
        m.ScaleY      = a.scale_y;
        m.PlayerGridX = a.player_grid_x;
        m.PlayerGridY = a.player_grid_y;
        m.IsVisible   = a.is_visible != 0;
        return m;
    }
};

struct MapData {
    float CenterX = 0, CenterY = 0;
    float SizeX = 0, SizeY = 0;
    float ShiftX = 0, ShiftY = 0;
    float DefaultShiftX = 0, DefaultShiftY = 0;
    float Zoom = 0;
    float Scale = 0;
    bool  IsVisible = false;

    static MapData FromAbi(const MapDataAbi& a) {
        MapData m;
        m.CenterX       = a.center_x;
        m.CenterY       = a.center_y;
        m.SizeX         = a.size_x;
        m.SizeY         = a.size_y;
        m.ShiftX        = a.shift_x;
        m.ShiftY        = a.shift_y;
        m.DefaultShiftX = a.default_shift_x;
        m.DefaultShiftY = a.default_shift_y;
        m.Zoom          = a.zoom;
        m.Scale         = a.scale;
        m.IsVisible     = a.is_visible != 0;
        return m;
    }
};

struct Vitals {
    int  CurrentHP = 0, MaxHP = 0, HPPercent = 0;
    int  CurrentES = 0, MaxES = 0, ESPercent = 0;
    int  CurrentMP = 0, MaxMP = 0, MPPercent = 0;
    bool IsTownOrHideout = false;
    bool IsPaused = false;
    bool IsValid = false;

    static Vitals FromAbi(const VitalsAbi& a) {
        Vitals v;
        v.CurrentHP       = a.current_hp;
        v.MaxHP           = a.max_hp;
        v.HPPercent       = a.hp_percent;
        v.CurrentES       = a.current_es;
        v.MaxES           = a.max_es;
        v.ESPercent       = a.es_percent;
        v.CurrentMP       = a.current_mp;
        v.MaxMP           = a.max_mp;
        v.MPPercent       = a.mp_percent;
        v.IsTownOrHideout = a.is_town_or_hideout != 0;
        v.IsPaused        = a.is_paused != 0;
        v.IsValid         = a.is_valid != 0;
        return v;
    }
};

struct TgtLocation {
    std::string Path;
    int   TileX = 0;
    int   TileY = 0;
    float X = 0;
    float Y = 0;

    static TgtLocation FromAbi(const TgtLocationAbi& a, const HostAbi* abi) {
        TgtLocation t;
        t.TileX = a.tile_x;
        t.TileY = a.tile_y;
        t.X     = a.x;
        t.Y     = a.y;
        t.Path  = FetchString(a.path_addr, abi);
        return t;
    }
};

// One generated room of the current area (TerrainService::GetAreaRooms): the
// AreaGraph rooms the host Radar matches its room targets (room_targets.json
// RoomPattern) against. Grid units are the ones the walkable grid, IsWalkable
// and entity grid positions use.
struct AreaRoom {
    std::string Name;            // room resource path, UTF-8, e.g.
                                 // "Metadata/Terrain/Gallows/Act1/1_11/Rooms/Ritual_02.arm"
    int   MinTileX = 0;          // tile bounds as the game stores them; one tile
    int   MinTileY = 0;          // spans 23 grid cells, so the room covers grid
    int   MaxTileX = 0;          // MinTile * 23 .. MaxTile * 23 on each axis
    int   MaxTileY = 0;
    float GridX = 0;             // room centre in grid cells: the Radar's room-target
    float GridY = 0;             // point before it snaps to a walkable cell
                                 // (the centre itself may be unwalkable)
    uint32_t GraphIndex = 0;     // which area graph / which room in it
    uint32_t RoomIndex = 0;

    // The Radar's RoomPattern rule: the WHOLE name must match, ASCII case is
    // ignored, '*' matches any run of characters (also none); there is no other
    // wildcard. An empty (or NULL) pattern matches nothing. No allocation.
    bool Matches(const char* pattern) const {
        return pattern && *pattern && MatchPattern(Name.c_str(), pattern);
    }
    bool Matches(const std::string& pattern) const { return Matches(pattern.c_str()); }

    static bool MatchPattern(const char* name, const char* pattern) {
        if (!name || !pattern) return false;
        auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; };
        const char* s = name;
        const char* p = pattern;
        const char* starS = nullptr;   // name position the last '*' resumes from
        const char* starP = nullptr;   // pattern position after the last '*'
        while (*s) {
            if (*p == '*') {
                while (*p == '*') ++p;
                if (!*p) return true;
                starP = p;
                starS = s;
            } else if (lower(*s) == lower(*p)) {
                ++s;
                ++p;
            } else if (starP) {
                s = ++starS;
                p = starP;
            } else {
                return false;
            }
        }
        while (*p == '*') ++p;
        return *p == '\0';
    }

    static AreaRoom FromAbi(const AreaRoomAbi& a) {
        AreaRoom r;
        r.Name       = a.name ? a.name : "";
        r.MinTileX   = a.min_tile_x;
        r.MinTileY   = a.min_tile_y;
        r.MaxTileX   = a.max_tile_x;
        r.MaxTileY   = a.max_tile_y;
        r.GridX      = a.grid_x;
        r.GridY      = a.grid_y;
        r.GraphIndex = a.graph_index;
        r.RoomIndex  = a.room_index;
        return r;
    }
};

// TerrainService::GetAreaRooms result.
struct AreaRooms {
    bool     Supported = false;  // false: the host predates this call (Rooms empty)
    bool     Ready = false;      // Rooms is the current area's list (may be empty);
                                 // false while not in game, loading, or while the
                                 // host is still reading the area's rooms
    uint64_t Revision = 0;       // nonzero names this published list and is never
                                 // reused for another one while the host runs;
                                 // 0 whenever Ready is false
    std::vector<AreaRoom> Rooms;
};

// How UiService::FindElements compares an element (PSDK_UI_MATCH_*).
enum class UiMatchKind : int32_t {
    ControlName       = PSDK_UI_MATCH_CONTROL_NAME,         // control name == text
    ControlNamePrefix = PSDK_UI_MATCH_CONTROL_NAME_PREFIX,  // control name starts with text
    StringId          = PSDK_UI_MATCH_STRING_ID,            // localized display text == text
};

// OverlayService::SetEntityScanFlags bits (PSDK_SCAN_*), OR-combined.
namespace EntityScan {
inline constexpr uint32_t IncludeSleeping = PSDK_SCAN_INCLUDE_SLEEPING;  // + sleeping map, decoration ids
inline constexpr uint32_t StashObjects    = PSDK_SCAN_STASH_OBJECTS;     // keep GameService::EnumerateStashObjects' list
}

// Which stash (PSDK_STASH_DOMAIN_*).
enum class StashDomain : int32_t {
    Own   = PSDK_STASH_DOMAIN_OWN,     // the player's own stash
    Guild = PSDK_STASH_DOMAIN_GUILD,   // the guild stash
};

// One stash object of the current area (GameService::EnumerateStashObjects).
struct StashObject {
    uint32_t    EntityId = 0;
    StashDomain Domain = StashDomain::Own;
    int         Rank = 0;            // 2 = the domain's unskinned object (Stash / GuildStash),
                                     // 1 = another stash of the domain (a skin, an affinity or pet stash)
    float       WorldX = 0, WorldY = 0, WorldZ = 0;
    float       GridX = 0, GridY = 0;
    uintptr_t   EntityAddress = 0;   // game entity base, 0 when unknown
    std::string Path;                // metadata path

    static StashObject FromAbi(const StashObjectAbi& a) {
        StashObject o;
        o.EntityId      = a.entity_id;
        o.Domain        = static_cast<StashDomain>(a.domain);
        o.Rank          = a.rank;
        o.WorldX        = a.world_x;
        o.WorldY        = a.world_y;
        o.WorldZ        = a.world_z;
        o.GridX         = a.grid_x;
        o.GridY         = a.grid_y;
        o.EntityAddress = a.entity_address;
        o.Path          = a.path ? a.path : "";
        return o;
    }
};

// One tab of an open stash panel, or the control that opens its tab list
// (GameService::EnumerateStashTabs).
struct StashTab {
    int         Index = -1;          // position in the tab list (0-based); -1 for the toggle
    int         IsActive = -1;       // 1 the selected tab, 0 not, -1 the host cannot tell
    bool        OnScreen = false;    // X/Y/W/H is a visible, clickable rect
    float       X = 0, Y = 0, W = 0, H = 0;   // client pixels (filled whenever known)
    std::string Name;                // the user's tab name, UTF-8

    float CenterX() const { return X + W * 0.5f; }
    float CenterY() const { return Y + H * 0.5f; }

    static StashTab FromAbi(const StashTabAbi& a) {
        StashTab t;
        t.Index    = a.index;
        t.IsActive = a.is_active;
        t.OnScreen = a.on_screen != 0;
        t.X = a.x; t.Y = a.y; t.W = a.w; t.H = a.h;
        t.Name     = a.name ? a.name : "";
        return t;
    }
};

// GameService::EnumerateStashTabs result.
struct StashTabList {
    bool Supported = false;   // false: the host predates EnumerateStashTabs (Status -2)
    int  Status = -2;         // >= 0: the panel is open, Status tabs listed;
                              // -1: that panel is not open (or not in game);
                              // -2: this host does not support the domain
    std::vector<StashTab> Tabs;
    StashTab Toggle;          // the control that opens a collapsed tab list;
                              // OnScreen == false when the host cannot name it
    bool IsOpen() const { return Status >= 0; }
};

struct InventoryItem {
    uintptr_t Address = 0;
    int       SlotX = 0;
    int       SlotY = 0;
    int       Width = 0;
    int       Height = 0;
    int       StackCount = 0;
    int       Rarity = 0;
    int       ItemLevel = 0;
    int       RequiredLevel = 0;
    bool      IsIdentified = false;
    bool      IsCorrupted = false;
    bool      IsCurrency = false;
    int       CraftedModCount = 0;
    std::string Path;          // Metadata/Items/... (ASCII id)
    // Localized display names in the game client's language, UTF-8 (host 347+;
    // older hosts turned every non-ASCII character into '?'). An unidentified
    // unique is named from its art in English (price-database name).
    std::string BaseTypeName;
    std::string UniqueName;

    float     ScreenX = 0.0f;
    float     ScreenY = 0.0f;
    float     ScreenW = 0.0f;
    float     ScreenH = 0.0f;
    bool      ScreenValid = false;

    static InventoryItem FromAbi(const InventoryItemAbi& a, const HostAbi* abi) {
        InventoryItem i;
        i.Address          = a.address;
        i.SlotX            = a.slot_x;
        i.SlotY            = a.slot_y;
        i.Width            = a.width;
        i.Height           = a.height;
        i.StackCount       = a.stack_count;
        i.Rarity           = a.rarity;
        i.ItemLevel        = a.item_level;
        i.RequiredLevel    = a.required_level;
        i.IsIdentified     = a.is_identified != 0;
        i.IsCorrupted      = a.is_corrupted != 0;
        i.IsCurrency       = a.is_currency != 0;
        i.CraftedModCount  = a.crafted_mod_count;
        i.Path             = FetchString(a.path_addr, abi);
        i.BaseTypeName     = FetchString(a.base_type_name_addr, abi);
        i.UniqueName       = FetchString(a.unique_name_addr, abi);
        i.ScreenX          = a.screen_x;
        i.ScreenY          = a.screen_y;
        i.ScreenW          = a.screen_w;
        i.ScreenH          = a.screen_h;
        i.ScreenValid      = a.screen_valid != 0;
        return i;
    }
};

struct Flask {
    uintptr_t   EntityAddress = 0;
    int32_t     SlotIndex = -1;
    int32_t     ChargesCurrent = 0;
    int32_t     PerUseBase = 0;
    int32_t     PerUseEffective = 0;
    bool        Usable = false;
    bool        Active = false;
    bool        IsLife = false;
    bool        IsMana = false;
    int32_t     SlotX = 0;
    int32_t     SlotY = 0;
    int32_t     ModCount = 0;
    std::string Name;
    std::string BaseType;
    std::string Path;
    bool        Valid = false;

    static Flask FromAbi(const FlaskAbi& a, const HostAbi* abi) {
        Flask f;
        f.EntityAddress    = a.entity_address;
        f.SlotIndex        = a.slot_index;
        f.ChargesCurrent   = a.charges_current;
        f.PerUseBase       = a.per_use_base;
        f.PerUseEffective  = a.per_use_effective;
        f.Usable           = a.usable != 0;
        f.Active           = a.active != 0;
        f.IsLife           = a.is_life != 0;
        f.IsMana           = a.is_mana != 0;
        f.SlotX            = a.slot_x;
        f.SlotY            = a.slot_y;
        f.ModCount         = a.mod_count;
        f.Valid            = a.valid != 0;
        f.Name             = FetchString(a.name_addr, abi);
        f.BaseType         = FetchString(a.base_type_addr, abi);
        f.Path             = FetchString(a.path_addr, abi);
        return f;
    }
};

struct Charm {
    uintptr_t   EntityAddress = 0;
    int32_t     SlotIndex = -1;
    int32_t     ChargesCurrent = 0;
    int32_t     PerUseBase = 0;
    bool        Active = false;
    int32_t     SlotX = 0;
    int32_t     SlotY = 0;
    int32_t     ModCount = 0;
    std::string Name;
    std::string BaseType;
    std::string Path;
    bool        Valid = false;

    static Charm FromAbi(const CharmAbi& a, const HostAbi* abi) {
        Charm c;
        c.EntityAddress    = a.entity_address;
        c.SlotIndex        = a.slot_index;
        c.ChargesCurrent   = a.charges_current;
        c.PerUseBase       = a.per_use_base;
        c.Active           = a.active != 0;
        c.SlotX            = a.slot_x;
        c.SlotY            = a.slot_y;
        c.ModCount         = a.mod_count;
        c.Valid            = a.valid != 0;
        c.Name             = FetchString(a.name_addr, abi);
        c.BaseType         = FetchString(a.base_type_addr, abi);
        c.Path             = FetchString(a.path_addr, abi);
        return c;
    }
};

struct InventoryGrid {
    float GridScreenX = 0;
    float GridScreenY = 0;
    float CellSize = 0;
    bool  Valid = false;
};

struct Inventory {
    int       InventoryId = 0;
    int       TotalBoxesX = 0;
    int       TotalBoxesY = 0;
    int       ServerRequestCounter = 0;
    uintptr_t Address = 0;
    InventoryGrid Grid;
    std::vector<InventoryItem> Items;

    static Inventory FromAbi(const InventoryAbi& a) {
        Inventory i;
        i.InventoryId          = a.inventory_id;
        i.TotalBoxesX          = a.total_boxes_x;
        i.TotalBoxesY          = a.total_boxes_y;
        i.ServerRequestCounter = a.server_request_counter;
        i.Address              = a.address;
        i.Grid.GridScreenX     = a.grid_screen_x;
        i.Grid.GridScreenY     = a.grid_screen_y;
        i.Grid.CellSize        = a.cell_size;
        i.Grid.Valid           = a.grid_valid != 0;
        return i;
    }
};

// Supported=false means an older host omitted the optional callback. Ready=false
// means there is no usable scan yet; an empty Items vector is authoritative only
// when Ready=true. ScanStamp identifies the actual scan, not this API invocation.
struct InventorySnapshot {
    bool Supported = false;
    bool Ready = false;
    uint64_t ScanStamp = 0;
    uint64_t AreaChangeCounter = 0; // correlate with the GameSnapshot used by the consumer
    Inventory Value;
};

// The host-synthesized "currently open Guild Stash tab" inventory (see
// PSDK_INVENTORY_ID_GUILD_STASH in PluginAbi.h). Present in GetAll()/Get()
// only while the Guild Stash panel is open; its name is "GuildStash1". Use
// these to separate guild storage from the player's own stash tabs before
// depositing/withdrawing.
inline bool IsGuildStashInventoryId(int inventoryId) {
    return inventoryId == PSDK_INVENTORY_ID_GUILD_STASH;
}
inline bool IsGuildStashInventory(const Inventory& inv) {
    return IsGuildStashInventoryId(inv.InventoryId);
}

// The player's own merchant-shop tabs (PSDK_INVENTORY_ID_MERCHANT_TAB_FIRST + k, see
// PluginAbi.h): reachable by id only, never in GetAll(); every tab is named "MerchantTab".
// Never treat one as a stash: a Ctrl+click takes a listed item out of the shop.
inline bool IsMerchantTabInventoryId(int inventoryId) {
    return inventoryId >= PSDK_INVENTORY_ID_MERCHANT_TAB_FIRST &&
           inventoryId < PSDK_INVENTORY_ID_MERCHANT_TAB_FIRST + PSDK_INVENTORY_ID_MERCHANT_TAB_COUNT;
}

// Per-entity component addresses (0 = absent). Pass a non-zero member to the
// matching ComponentsService::Read* call; HasX() are convenience checks.
struct ComponentAddresses {
    uintptr_t Render = 0, Positioned = 0, Life = 0, Targetable = 0;
    uintptr_t Chest = 0, Shrine = 0, Player = 0, Npc = 0;
    uintptr_t Buffs = 0;
    uintptr_t WorldItem = 0, AreaTransition = 0, MinimapIcon = 0;
    uintptr_t Stats = 0, Actor = 0, Animated = 0, Base = 0;
    uintptr_t Charges = 0, Mods = 0, Stack = 0, Transitionable = 0;
    uintptr_t StateMachine = 0, DiesAfterTime = 0;
    uintptr_t TriggerableBlockage = 0, OMP = 0;

    static ComponentAddresses FromAbi(const ComponentAddressesAbi& a) {
        ComponentAddresses c;
        c.Render               = a.render;
        c.Positioned           = a.positioned;
        c.Life                 = a.life;
        c.Targetable           = a.targetable;
        c.Chest                = a.chest;
        c.Shrine               = a.shrine;
        c.Player               = a.player;
        c.Npc                  = a.npc;
        c.Buffs                = a.buffs;
        c.WorldItem            = a.world_item;
        c.AreaTransition       = a.area_transition;
        c.MinimapIcon          = a.minimap_icon;
        c.Stats                = a.stats;
        c.Actor                = a.actor;
        c.Animated             = a.animated;
        c.Base                 = a.base;
        c.Charges              = a.charges;
        c.Mods                 = a.mods;
        c.Stack                = a.stack;
        c.Transitionable       = a.transitionable;
        c.StateMachine         = a.state_machine;
        c.DiesAfterTime        = a.dies_after_time;
        c.TriggerableBlockage  = a.triggerable_blockage;
        c.OMP                  = a.omp;
        return c;
    }

    bool HasRender() const              { return Render != 0; }
    bool HasPositioned() const          { return Positioned != 0; }
    bool HasLife() const                { return Life != 0; }
    bool HasTargetable() const          { return Targetable != 0; }
    bool HasChest() const               { return Chest != 0; }
    bool HasShrine() const              { return Shrine != 0; }
    bool HasPlayer() const              { return Player != 0; }
    bool HasNpc() const                 { return Npc != 0; }
    bool HasBuffs() const               { return Buffs != 0; }
    bool HasWorldItem() const           { return WorldItem != 0; }
    bool HasAreaTransition() const      { return AreaTransition != 0; }
    bool HasMinimapIcon() const         { return MinimapIcon != 0; }
    bool HasStats() const               { return Stats != 0; }
    bool HasActor() const               { return Actor != 0; }
    bool HasAnimated() const            { return Animated != 0; }
    bool HasBase() const                { return Base != 0; }
    bool HasCharges() const             { return Charges != 0; }
    bool HasMods() const                { return Mods != 0; }
    bool HasStack() const               { return Stack != 0; }
    bool HasTransitionable() const      { return Transitionable != 0; }
    bool HasStateMachine() const        { return StateMachine != 0; }
    bool HasDiesAfterTime() const       { return DiesAfterTime != 0; }
    bool HasTriggerableBlockage() const { return TriggerableBlockage != 0; }
    bool HasOMP() const                 { return OMP != 0; }
};

using EntityComponents = ComponentAddresses;

// One entity. Address identifies it (pass to ReadPathfinding etc.); Components
// holds its component addresses; grid vs world coords are both provided.
struct Entity {
    uint32_t  Id = 0;
    uintptr_t Address = 0;
    uintptr_t EntityDetailsAddress = 0;
    uintptr_t RenderComponentAddress = 0;
    bool      IsValid = false;
    PluginSDK::EntityType    EntityType    = PluginSDK::EntityType::Unidentified;
    PluginSDK::EntitySubtype EntitySubtype = PluginSDK::EntitySubtype::Unidentified;
    PluginSDK::EntityState   EntityState   = PluginSDK::EntityState::None;
    int       Rarity = 0;
    int       Reaction = 0;
    float     GridPositionX = 0, GridPositionY = 0;
    float     TerrainHeight = 0;
    float     WorldX = 0, WorldY = 0, WorldZ = 0;
    float     ModelBoundsZ = 0;
    std::wstring Path;
    std::wstring PlayerName;
    std::string  TgtPath;
    int       CurrentHP = 0, MaxHP = 0;
    int       CurrentES = 0, MaxES = 0;
    bool      IsSleeping = false;
    bool      IsChestOpened = false;
    PluginSDK::NearbyZone Zone = PluginSDK::NearbyZone::None;
    ComponentAddresses Components;

    static Entity FromAbi(const EntityInfoAbi& e,
                          const ComponentAddressesAbi& c,
                          const HostAbi* abi) {
        Entity x;
        x.Id                       = e.id;
        x.Address                  = e.address;
        x.EntityDetailsAddress     = e.entity_details_address;
        x.RenderComponentAddress   = e.render_component_address;
        x.EntityType               = static_cast<PluginSDK::EntityType>(e.entity_type);
        x.EntitySubtype            = static_cast<PluginSDK::EntitySubtype>(e.entity_subtype);
        x.EntityState              = static_cast<PluginSDK::EntityState>(e.entity_state);
        x.Rarity                   = e.rarity;
        x.Reaction                 = e.reaction;
        x.Zone                     = static_cast<PluginSDK::NearbyZone>(e.zone);
        x.GridPositionX            = e.grid_x;
        x.GridPositionY            = e.grid_y;
        x.TerrainHeight            = e.terrain_height;
        x.WorldX                   = e.world_x;
        x.WorldY                   = e.world_y;
        x.WorldZ                   = e.world_z;
        x.ModelBoundsZ             = e.model_bounds_z;
        x.CurrentHP                = e.hp_current;
        x.MaxHP                    = e.hp_max;
        x.CurrentES                = e.es_current;
        x.MaxES                    = e.es_max;
        x.IsValid                  = e.is_valid != 0;
        x.IsSleeping               = e.is_sleeping != 0;
        x.IsChestOpened            = e.is_chest_opened != 0;
        x.Path                     = FetchWString(e.path_addr, abi);
        x.PlayerName               = FetchWString(e.player_name_addr, abi);
        x.TgtPath                  = FetchString(e.tgt_path_addr, abi);
        x.Components               = ComponentAddresses::FromAbi(c);
        return x;
    }
};

// One frame of world state from GameService::GetSnapshot(). Entities/inventories
// /buffs are not inline — enumerate them through their services.
struct Snapshot {
    GameState   State = GameState::NotLoaded;
    std::string CurrentAreaName;
    std::string CurrentAreaHash;
    int         CurrentAreaLevel = 0;
    bool        IsTown = false;
    bool        IsHideout = false;
    bool        IsPaused = false;
    bool        IsSkillTreeVisible = false;
    float       WorldToGridConvertor = 0;
    Entity              Player;
    std::vector<Entity> Entities;
    MapData     LargeMap;
    MapData     MiniMap;
    PluginSDK::Vitals Vitals;
    int         ScreenWidth = 0, ScreenHeight = 0;
    DWORD       ProcessId = 0;
    HWND        GameWindow = nullptr;
    bool        GameWindowForeground = true;
    bool        IsAttached = false;
    bool        IsWindowValid = false;
    uint64_t    LastUpdateTime = 0;
    uint64_t    AreaChangeCounter = 0;
    float       WorldToScreenMatrix[16] = {};

    static Snapshot FromAbi(const SnapshotAbi& a, const HostAbi* abi,
                            std::optional<EntityType> entityType = std::nullopt);
};

inline Snapshot Snapshot::FromAbi(const SnapshotAbi& a, const HostAbi* abi,
                                  std::optional<EntityType> entityType) {
    Snapshot s;
    s.State                = static_cast<GameState>(a.game_state);
    s.CurrentAreaLevel     = a.current_area_level;
    s.IsTown               = a.is_town != 0;
    s.IsHideout            = a.is_hideout != 0;
    s.IsPaused             = a.is_paused != 0;
    s.IsSkillTreeVisible   = a.is_skill_tree_visible != 0;
    s.IsAttached           = a.is_attached != 0;
    s.IsWindowValid        = a.is_window_valid != 0;
    s.GameWindowForeground = a.game_window_foreground != 0;
    s.ScreenWidth          = a.screen_width;
    s.ScreenHeight         = a.screen_height;
    s.WorldToGridConvertor = a.world_to_grid_convertor;
    s.LastUpdateTime       = a.last_update_time;
    s.AreaChangeCounter    = a.area_change_counter;
    s.ProcessId            = a.process_id;
    s.GameWindow           = a.game_window;
    s.LargeMap             = MapData::FromAbi(a.large_map);
    s.MiniMap              = MapData::FromAbi(a.mini_map);
    s.Vitals               = PluginSDK::Vitals::FromAbi(a.vitals);
    s.Player               = Entity::FromAbi(a.player, a.player_components, abi);
    s.CurrentAreaName      = FetchString(a.area_name_addr, abi);
    s.CurrentAreaHash      = FetchString(a.area_hash_addr, abi);
    for (int i = 0; i < 16; ++i) {
        s.WorldToScreenMatrix[i] = a.world_to_screen_matrix[i];
    }
    if (abi && abi->entities.enumerate) {
        struct Ctx {
            std::vector<Entity>* out;
            const HostAbi*    host;
            std::optional<EntityType> entityType;
        };
        Ctx ctx{ &s.Entities, abi, entityType };
        abi->entities.enumerate(
            [](const EntityInfoAbi* ei, const ComponentAddressesAbi* ca, void* ud) -> int32_t {
                auto* c = static_cast<Ctx*>(ud);
                // Filter the POD before materializing strings: a dense loot pile
                // can contain thousands of entities a monster-only consumer never uses.
                if (c->entityType && ei->entity_type != static_cast<int32_t>(*c->entityType))
                    return 1;
                c->out->push_back(Entity::FromAbi(*ei, *ca, c->host));
                return 1;
            },
            &ctx);
    }
    return s;
}

struct ScreenSize {
    float Width = 0;
    float Height = 0;
};

// World/engine state and the per-frame snapshot. Reached as ctx()->Game.
class GameService {
    const GameServiceAbi* m_abi = nullptr;
    const HostAbi*     m_host = nullptr;
public:
    void Init(const GameServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    // The optional filter affects only Entities; player/area data is retained.
    // This is a wrapper-side optimization and requires no new host ABI entry.
    Snapshot GetSnapshot(std::optional<EntityType> entityType = std::nullopt) const {
        SnapshotAbi raw{};
        if (m_abi && m_abi->get_snapshot) m_abi->get_snapshot(&raw);
        return Snapshot::FromAbi(raw, m_host, entityType);
    }

    // Cheap area-change counter WITHOUT the per-entity enumeration that
    // GetSnapshot() does in Snapshot::FromAbi. The host get_snapshot ABI fills
    // only scalars (+ player/maps/vitals), so a plugin can detect area
    // transitions every frame without paying the full-snapshot cost. Bumps on
    // every area load (use it to re-arm per-area work).
    uint64_t GetAreaChangeCounter() const {
        SnapshotAbi raw{};
        if (m_abi && m_abi->get_snapshot) m_abi->get_snapshot(&raw);
        return raw.area_change_counter;
    }

    // Cheap town/hideout flag WITHOUT the per-entity enumeration that GetSnapshot()
    // does in Snapshot::FromAbi (same pattern as GetAreaChangeCounter — the raw ABI
    // fill copies only scalars + player/maps/vitals). Use it to gate map-content
    // overlays every frame. false when not in game.
    bool IsTownOrHideout() const {
        SnapshotAbi raw{};
        if (m_abi && m_abi->get_snapshot) m_abi->get_snapshot(&raw);
        return raw.vitals.is_town_or_hideout != 0;
    }

