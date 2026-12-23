    GameState GetState() const {
        return static_cast<GameState>(
            (m_abi && m_abi->get_state) ? m_abi->get_state() : PSDK_GAME_STATE_NOT_LOADED);
    }

    bool IsAttached()    const { return m_abi && m_abi->is_attached     && m_abi->is_attached()     != 0; }
    bool IsInGame()      const { return m_abi && m_abi->is_in_game      && m_abi->is_in_game()      != 0; }
    bool IsForeground()  const { return m_abi && m_abi->is_foreground   && m_abi->is_foreground()   != 0; }
    bool IsMenuVisible() const { return m_abi && m_abi->is_menu_visible && m_abi->is_menu_visible() != 0; }
    bool IsOverlayMode() const { return m_abi && m_abi->is_overlay_mode && m_abi->is_overlay_mode() != 0; }
    DWORD GetProcessId() const { return (m_abi && m_abi->get_process_id) ? m_abi->get_process_id() : 0; }
    HWND  GetGameWindow() const {
        return (m_abi && m_abi->get_game_window) ? m_abi->get_game_window() : nullptr;
    }

    ScreenSize GetScreenSize() const {
        ScreenSize s;
        if (m_abi && m_abi->get_screen_size) m_abi->get_screen_size(&s.Width, &s.Height);
        return s;
    }

    // Character gold counter (the inventory gold amount). 0 when not in game.
    // Sourced from the host's ServerData snapshot via the HostAbi tail.
    int GetGold() const {
        return (m_host && m_host->get_gold) ? m_host->get_gold() : 0;
    }

    // Host Radar -> RuneShape "Show weights on map" toggle. Defaults to TRUE on
    // hosts that predate the tail function (keeps legacy chip behaviour).
    bool RuneshapeWeightsShown() const {
        return !m_host || !m_host->get_runeshape_weights_shown ||
               m_host->get_runeshape_weights_shown() != 0;
    }

    // Raw WorldArea id of the current zone (e.g. "Sanctum_1", "Sanctum_2_Foyer_1").
    // Carries the Trial-of-the-Sekhemas floor number even when room content is
    // hidden on the map. Empty on hosts that predate the tail function, off-trial,
    // or when not in game.
    std::string GetAreaId() const {
        if (!m_host || !m_host->get_area_id) return std::string();
        char buf[128];
        int n = m_host->get_area_id(buf, static_cast<int>(sizeof(buf)));
        return (n > 0) ? std::string(buf, static_cast<size_t>(n)) : std::string();
    }

    // Genesis-tree (Hiveblood) resource counter. Returns true and writes `out`
    // when the host's pattern-anchored chain resolves; false when not in game,
    // the chain is broken, or the host predates the tail function (`out`
    // untouched on false). Routed via the HostAbi TOP-LEVEL pointer
    // (m_host->get_hiveblood), NOT a GameServiceAbi member (m_abi->) — the
    // append-only tail keeps GameServiceAbi's layout frozen for already-compiled
    // plugins (same asymmetry as GetGold / GetAreaId).
    bool GetHiveblood(int32_t& out) const {
        return m_host && m_host->get_hiveblood && m_host->get_hiveblood(&out) != 0;
    }

    // One rendered area/map modifier line. statRowIndex is the game's runtime
    // stat key (Stats.dat row index + 1, the numbering EnumerateSkillStats uses);
    // it moves when a patch inserts Stats.dat rows. statId is the Stats.dat Id
    // ("map_item_drop_rarity_+%"), a string that stays the same from patch to
    // patch: match on it. Text and Id come from the same row of the host's
    // map-mod table, so after a patch that inserts Stats.dat rows both are right
    // once the host is updated for it. statId is empty on a host older than the
    // enumerate_area_mods_ex tail.
    struct AreaMod { uint32_t statRowIndex = 0; int32_t value = 0; std::string text; std::string statId; };

    // Area/map modifiers — the rendered area-info panel lines ("27% increased
    // Rarity of Items found in this Area"), in panel order. Empty outside a map
    // or on a host that predates the tail function. Routed via the HostAbi
    // top-level pointers (append-only tail; not GameServiceAbi members).
    std::vector<AreaMod> GetAreaMods() const {
        std::vector<AreaMod> out;
        if (!m_host) return out;
        // Optional tail with the Stats.dat Id: read the pointer only when the
        // host's HostAbi covers it, else fall back to the older call below.
        if (m_host->size_bytes >= offsetof(HostAbi, enumerate_area_mods_ex) +
                sizeof(m_host->enumerate_area_mods_ex) && m_host->enumerate_area_mods_ex) {
            m_host->enumerate_area_mods_ex(
                [](const AreaModAbi* m, void* ud) -> int32_t {
                    if (!m) return 1;
                    static_cast<std::vector<AreaMod>*>(ud)->push_back({ m->stat_row_index, m->value,
                        m->text ? std::string(m->text) : std::string(),
                        m->stat_id ? std::string(m->stat_id) : std::string() });
                    return 1;
                }, &out);
            return out;
        }
        if (!m_host->enumerate_area_mods) return out;
        m_host->enumerate_area_mods(
            [](uint32_t rid, int32_t val, const char* text, void* ud) -> int32_t {
                auto* v = static_cast<std::vector<AreaMod>*>(ud);
                v->push_back({ rid, val, text ? std::string(text) : std::string(), std::string() });
                return 1;
            }, &out);
        return out;
    }

    // ---- Optional tail (desktop 365+): stash objects, stash tabs, host automation.
    // These live on the HostAbi tail, so they are reached through m_host (never
    // m_abi: GameServiceAbi is frozen), and each pointer is read only when the
    // host's HostAbi covers it (size_bytes); the Has*() checks say so up front.

    bool HasStashObjects() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, enumerate_stash_objects) +
                   sizeof(m_host->enumerate_stash_objects) && m_host->enumerate_stash_objects;
    }

    // The current area's stash objects (own and guild), rank 2 first. Needs
    // ctx()->Overlay.SetEntityScanFlags(EntityScan::StashObjects) (by this or
    // another plugin): std::nullopt while nobody requests it, before the host
    // built the list (the first host tick after the request, loading, not in
    // game) and on a host older than this call. An empty vector is a real
    // answer: no stash object in this area.
    std::optional<std::vector<StashObject>> EnumerateStashObjects() const {
        if (!HasStashObjects()) return std::nullopt;
        std::vector<StashObject> objects;
        const int32_t n = m_host->enumerate_stash_objects(
            [](const StashObjectAbi* o, void* ud) -> int32_t {
                if (o) static_cast<std::vector<StashObject>*>(ud)->push_back(StashObject::FromAbi(*o));
                return 1;
            }, &objects);
        if (n < 0) return std::nullopt;
        return objects;
    }

    bool HasStashTabs() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, enumerate_stash_tabs) +
                   sizeof(m_host->enumerate_stash_tabs) && m_host->enumerate_stash_tabs;
    }

    // The tabs of the OPEN stash panel of `domain`, in tab-list order (see
    // StashTabList). A tab whose list entry is hidden takes the rect of its
    // visible button-strip twin when there is one; click CenterX/CenterY of a tab
    // with OnScreen. Toggle.OnScreen says the host can open a collapsed list.
    StashTabList EnumerateStashTabs(StashDomain domain) const {
        StashTabList result;
        if (!HasStashTabs()) return result;
        result.Supported = true;
        StashTabAbi toggle{};
        result.Status = m_host->enumerate_stash_tabs(static_cast<int32_t>(domain),
            [](const StashTabAbi* t, void* ud) -> int32_t {
                if (t) static_cast<std::vector<StashTab>*>(ud)->push_back(StashTab::FromAbi(*t));
                return 1;
            }, &result.Tabs, &toggle);
        result.Toggle = StashTab::FromAbi(toggle);
        if (result.Status < 0) result.Tabs.clear();
        return result;
    }

    bool HasHostAutomationFlag() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, get_host_automation_active) +
                   sizeof(m_host->get_host_automation_active) && m_host->get_host_automation_active;
    }

    // True while host automation drives the game's input (crafting, which also
    // suppresses plugin inventory scans; memory-mode trade and Manual Buy; the
    // auto-stash trip; trade recovery; the lobby auto-login): a plugin that drives
    // input should hold still. False on a host older than this call.
    bool IsHostAutomationActive() const {
        return HasHostAutomationFlag() && m_host->get_host_automation_active() != 0;
    }
};

// Enumerate / look up entities; Watch() keeps a component map fresh across
// frames. Reached as ctx()->Entities.
class EntitiesService {
    const EntitiesServiceAbi* m_abi = nullptr;
    const HostAbi*         m_host = nullptr;
public:
    void Init(const EntitiesServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    void Enumerate(std::function<bool(const Entity&)> cb) const {
        if (!m_abi || !m_abi->enumerate) return;
        struct Ctx {
            std::function<bool(const Entity&)>* cb;
            const HostAbi*                   host;
        };
        Ctx ctx{ &cb, m_host };
        m_abi->enumerate(
            [](const EntityInfoAbi* e, const ComponentAddressesAbi* c, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                return (*p->cb)(Entity::FromAbi(*e, *c, p->host)) ? 1 : 0;
            },
            &ctx);
    }

    Entity GetPlayer() const {
        if (!m_abi || !m_abi->get_player) return {};
        EntityInfoAbi e{};
        ComponentAddressesAbi c{};
        m_abi->get_player(&e, &c);
        return Entity::FromAbi(e, c, m_host);
    }

    std::optional<Entity> FindById(uint32_t id) const {
        if (!m_abi || !m_abi->find_by_id) return std::nullopt;
        EntityInfoAbi e{};
        ComponentAddressesAbi c{};
        if (!m_abi->find_by_id(id, &e, &c)) return std::nullopt;
        return Entity::FromAbi(e, c, m_host);
    }

    void Watch(uint32_t id)   const { if (m_abi && m_abi->watch)   m_abi->watch(id); }
    void Unwatch(uint32_t id) const { if (m_abi && m_abi->unwatch) m_abi->unwatch(id); }

    bool IsWatched(uint32_t id) const {
        return m_abi && m_abi->is_watched && m_abi->is_watched(id) != 0;
    }

    std::optional<ComponentAddresses> GetWatchedComponents(uint32_t id) const {
        if (!m_abi || !m_abi->get_watched_components) return std::nullopt;
        ComponentAddressesAbi raw{};
        if (!m_abi->get_watched_components(id, &raw)) return std::nullopt;
        return ComponentAddresses::FromAbi(raw);
    }

    std::optional<Entity> GetWorldItemInner(uintptr_t containerAddr) const {
        if (!m_host || !m_host->get_world_item_inner || containerAddr == 0)
            return std::nullopt;
        EntityInfoAbi e{};
        ComponentAddressesAbi c{};
        if (!m_host->get_world_item_inner(containerAddr, &e, &c))
            return std::nullopt;
        return Entity::FromAbi(e, c, m_host);
    }
};

// Read a single component from its address, or walk the list-valued ones
// (buffs / active skills / stats / mods). Reached as ctx()->Components.
class ComponentsService {
    const ComponentsServiceAbi* m_abi = nullptr;
    const HostAbi*           m_host = nullptr;
public:
    void Init(const ComponentsServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    Life ReadLife(uintptr_t addr) const {
        LifeAbi a{};
        if (m_abi && m_abi->read_life && m_abi->read_life(addr, &a))
            return Life::FromAbi(a);
        return {};
    }
    Render ReadRender(uintptr_t addr) const {
        RenderAbi a{};
        if (m_abi && m_abi->read_render && m_abi->read_render(addr, &a))
            return Render::FromAbi(a);
        return {};
    }
    Positioned ReadPositioned(uintptr_t addr) const {
        PositionedAbi a{};
        if (m_abi && m_abi->read_positioned && m_abi->read_positioned(addr, &a))
            return Positioned::FromAbi(a);
        return {};
    }
    Targetable ReadTargetable(uintptr_t addr) const {
        TargetableAbi a{};
        if (m_abi && m_abi->read_targetable && m_abi->read_targetable(addr, &a))
            return Targetable::FromAbi(a);
        return {};
    }
    Chest ReadChest(uintptr_t addr) const {
        ChestAbi a{};
        if (m_abi && m_abi->read_chest && m_abi->read_chest(addr, &a))
            return Chest::FromAbi(a);
        return {};
    }
    Shrine ReadShrine(uintptr_t addr) const {
        ShrineAbi a{};
        if (m_abi && m_abi->read_shrine && m_abi->read_shrine(addr, &a))
            return Shrine::FromAbi(a);
        return {};
    }
    Stack ReadStack(uintptr_t addr) const {
        StackAbi a{};
        if (m_abi && m_abi->read_stack && m_abi->read_stack(addr, &a))
            return Stack::FromAbi(a);
        return {};
    }
    Charges ReadCharges(uintptr_t addr) const {
        ChargesAbi a{};
        if (m_abi && m_abi->read_charges && m_abi->read_charges(addr, &a))
            return Charges::FromAbi(a);
        return {};
    }
    Player ReadPlayer(uintptr_t addr) const {
        PlayerAbi a{};
        if (m_abi && m_abi->read_player && m_abi->read_player(addr, &a))
            return Player::FromAbi(a, m_host);
        return {};
    }
    Animated ReadAnimated(uintptr_t addr) const {
        AnimatedAbi a{};
        if (m_abi && m_abi->read_animated && m_abi->read_animated(addr, &a))
            return Animated::FromAbi(a, m_host);
        return {};
    }
    Transitionable ReadTransitionable(uintptr_t addr) const {
        TransitionableAbi a{};
        if (m_abi && m_abi->read_transitionable && m_abi->read_transitionable(addr, &a))
            return Transitionable::FromAbi(a);
        return {};
    }
    TriggerableBlockage ReadTriggerableBlockage(uintptr_t addr) const {
        TriggerableBlockageAbi a{};
        if (m_abi && m_abi->read_triggerable_blockage
            && m_abi->read_triggerable_blockage(addr, &a))
            return TriggerableBlockage::FromAbi(a);
        return {};
    }
    MinimapIcon ReadMinimapIcon(uintptr_t addr) const {
        MinimapIconAbi a{};
        if (m_abi && m_abi->read_minimap_icon && m_abi->read_minimap_icon(addr, &a))
            return MinimapIcon::FromAbi(a);
        return {};
    }
    StateMachine ReadStateMachine(uintptr_t addr) const {
        StateMachineAbi a{};
        if (m_abi && m_abi->read_state_machine && m_abi->read_state_machine(addr, &a))
            return StateMachine::FromAbi(a);
        return {};
    }
    Base ReadBase(uintptr_t addr) const {
        BaseAbi a{};
        if (m_abi && m_abi->read_base && m_abi->read_base(addr, &a))
            return Base::FromAbi(a, m_host);
        return {};
    }
    Mods ReadMods(uintptr_t addr) const {
        ModsAbi a{};
        if (m_abi && m_abi->read_mods && m_abi->read_mods(addr, &a))
            return Mods::FromAbi(a);
        return {};
    }
    Stats ReadStats(uintptr_t addr) const {
        StatsAbi a{};
        if (m_abi && m_abi->read_stats && m_abi->read_stats(addr, &a))
            return Stats::FromAbi(a);
        return {};
    }
    Buffs ReadBuffs(uintptr_t addr) const {
        BuffsAbi a{};
        if (m_abi && m_abi->read_buffs && m_abi->read_buffs(addr, &a))
            return Buffs::FromAbi(a);
        return {};
    }
    Actor ReadActor(uintptr_t addr) const {
        ActorAbi a{};
        if (m_abi && m_abi->read_actor && m_abi->read_actor(addr, &a))
            return Actor::FromAbi(a, m_host);
        return {};
    }

    // Movement route as grid waypoints. Pass the ENTITY address (Entity::Address),
    // not a component address; empty if the unit isn't moving / not in the snapshot.
    std::vector<PathNode> ReadPathfinding(uintptr_t entityAddr) const {
        std::vector<PathNode> out;
        if (!m_host || !m_host->read_pathfinding || entityAddr == 0) return out;
        PathfindingAbi a{};
        if (!m_host->read_pathfinding(entityAddr, &a) || a.valid == 0) return out;
        int count = a.node_count;
        if (count < 0) count = 0;
        if (count > 64) count = 64;
        out.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i)
            out.push_back(PathNode{ a.nodes[i].x, a.nodes[i].y });
        return out;
    }

    // Current action (flags + target cell). Pass the Actor component address
    // (Entity::Components.Actor).
    ActorAction ReadActorAction(uintptr_t actorAddr) const {
        if (m_host && m_host->read_actor_action && actorAddr != 0) {
            ActorActionAbi a{};
            if (m_host->read_actor_action(actorAddr, &a))
                return ActorAction::FromAbi(a);
        }
        return {};
    }
    Npc ReadNpc(uintptr_t addr) const {
        NpcAbi a{};
        if (m_abi && m_abi->read_npc && m_abi->read_npc(addr, &a))
            return Npc::FromAbi(a);
        return {};
    }
    DiesAfterTime ReadDiesAfterTime(uintptr_t addr) const {
        DiesAfterTimeAbi a{};
        if (m_abi && m_abi->read_dies_after_time && m_abi->read_dies_after_time(addr, &a))
            return DiesAfterTime::FromAbi(a);
        return {};
    }

    std::vector<Buff> EnumerateBuffs(uintptr_t buffsAddr) const {
        std::vector<Buff> out;
        if (!m_abi || !m_abi->enumerate_buffs) return out;
        struct Ctx { std::vector<Buff>* out; const HostAbi* host; };
        Ctx c{ &out, m_host };
        m_abi->enumerate_buffs(buffsAddr,
            [](const BuffAbi* b, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(Buff::FromAbi(*b, p->host));
                return 1;
            },
            &c);
        return out;
    }

    // Like EnumerateBuffs, but duplicate-named status effects are aggregated
    // into ONE Buff whose Charges is the summed stack count, matching the
    // in-game charge-stack icon. Example: Chayula breach charges are stored as
    // N separate StatusEffect instances of Charges=1 — EnumerateBuffs returns N
    // rows of "1", while this returns one row of "N". Single-instance buffs
    // (power/frenzy charges) are identical to EnumerateBuffs. Returns empty if
    // the host predates this API (it lives on the HostAbi tail; null-checked).
    std::vector<Buff> EnumerateAggregatedBuffs(uintptr_t buffsAddr) const {
        std::vector<Buff> out;
        if (!m_host || !m_host->enumerate_buffs_aggregated) return out;
        struct Ctx { std::vector<Buff>* out; const HostAbi* host; };
        Ctx c{ &out, m_host };
        m_host->enumerate_buffs_aggregated(buffsAddr,
            [](const BuffAbi* b, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(Buff::FromAbi(*b, p->host));
                return 1;
            },
            &c);
        return out;
    }

    std::vector<ActiveSkill> EnumerateActiveSkills(uintptr_t actorAddr) const {
        std::vector<ActiveSkill> out;
        if (!m_abi || !m_abi->enumerate_active_skills) return out;
        struct Ctx { std::vector<ActiveSkill>* out; const HostAbi* host; };
        Ctx c{ &out, m_host };
        m_abi->enumerate_active_skills(actorAddr,
            [](const ActiveSkillAbi* s, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(ActiveSkill::FromAbi(*s, p->host));
                return 1;
            },
            &c);
        return out;
    }

    // One evaluated skill stat (EnumerateSkillStats). StatId is the Stats.dat
    // ROW INDEX + 1 (the game's runtime stat key — 0 is the "no stat"
    // sentinel), ascending within a set. Values are raw int32; many are x100
    // fixed-point. Useful runtime ids on PoE2 1.0 (they move with the game's
    // Stats table; match them by Stats.dat Id): 690 = attacks/s*100,
    // 691 = DPS*100, 694 = casts/s*100, 1964/1965 = avg damage per hit/use
    // *100, 693 = base cast time ms, 2062 = "shows average damage instead of
    // DPS" flag.
    struct SkillStatEntry {
        int SetIndex = 0;   // groups pairs into the skill's stat sets (emission order)
        int StatId   = 0;
        int Value    = 0;
    };

    // Evaluated per-skill stat sets for ONE active skill. Pass
    // ActiveSkill::SkillDetailsAddr from an EnumerateActiveSkills result of the
    // SAME frame (skill addresses go stale across frames/area changes; a stale
    // address safely returns empty). Works for any actor's skills — including
    // minions, whose combat blocks carry real aps/dps values. NOTE: the
    // DPS-family stats are VIRTUAL (engine compute callbacks) — they appear
    // only where the game itself evaluated them (the character-sheet-selected
    // skill, minion combat stats); absence means "not evaluated", not zero.
    // Returns empty if the host predates this API (HostAbi tail; null-checked).
    std::vector<SkillStatEntry> EnumerateSkillStats(uintptr_t skillDetailsAddr) const {
        std::vector<SkillStatEntry> out;
        if (!m_host || !m_host->enumerate_skill_stats) return out;
        m_host->enumerate_skill_stats(skillDetailsAddr,
            [](int32_t set, int32_t id, int32_t value, void* ud) -> int32_t {
                static_cast<std::vector<SkillStatEntry>*>(ud)->push_back({ set, id, value });
                return 1;
            },
            &out);
        return out;
    }

    struct StatEntry {
        int        Key = 0;
        int        Value = 0;
        StatSource Source = StatSource::Items;
    };
    std::vector<StatEntry> EnumerateStats(uintptr_t statsAddr) const {
        std::vector<StatEntry> out;
        if (!m_abi || !m_abi->enumerate_stats) return out;
        struct Ctx { std::vector<StatEntry>* out; };
        Ctx c{ &out };
        m_abi->enumerate_stats(statsAddr,
            [](int32_t key, int32_t value, PsdkStatSource src, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                StatEntry e;
                e.Key    = key;
                e.Value  = value;
                e.Source = static_cast<StatSource>(src);
                p->out->push_back(e);
                return 1;
            },
            &c);
        return out;
    }

    std::vector<Mod> EnumerateItemMods(uintptr_t modsAddr) const {
        std::vector<Mod> out;
        if (!m_abi || !m_abi->enumerate_item_mods) return out;
        struct Ctx { std::vector<Mod>* out; const HostAbi* host; };
        Ctx c{ &out, m_host };
        m_abi->enumerate_item_mods(modsAddr,
            [](const ModAbi* m, PsdkModKind kind, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(Mod::FromAbi(*m, static_cast<ModKind>(kind), p->host));
                return 1;
            },
            &c);
        return out;
    }

    // Enumerate a monster's rolled mods from its ObjectMagicProperties
    // component address (Entity::Components.OMP). Lets a plugin identify a
    // monster's modifiers the instant it spawns — before any related buff is
    // applied. Empty if the unit has no OMP component / no mods. Match on
    // MonsterMod::Id (most stable), Metadata, or Hash16/Hash32.
    std::vector<MonsterMod> EnumerateMonsterMods(uintptr_t ompAddr) const {
        std::vector<MonsterMod> out;
        if (!m_host || !m_host->enumerate_monster_mods || ompAddr == 0) return out;
        struct Ctx { std::vector<MonsterMod>* out; const HostAbi* host; };
        Ctx c{ &out, m_host };
        m_host->enumerate_monster_mods(ompAddr,
            [](const MonsterModAbi* m, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(MonsterMod::FromAbi(*m, p->host));
                return 1;
            },
            &c);
        return out;
    }

    float GetHealthPercent(uintptr_t lifeAddr) const {
        Life l = ReadLife(lifeAddr);
        return (l.Valid && l.Health.Total > 0)
            ? 100.f * (float)l.Health.Current / (float)l.Health.Total : 0.f;
    }
    float GetEsPercent(uintptr_t lifeAddr) const {
        Life l = ReadLife(lifeAddr);
        return (l.Valid && l.EnergyShield.Total > 0)
            ? 100.f * (float)l.EnergyShield.Current / (float)l.EnergyShield.Total : 0.f;
    }
    float GetManaPercent(uintptr_t lifeAddr) const {
        Life l = ReadLife(lifeAddr);
        return (l.Valid && l.Mana.Total > 0)
            ? 100.f * (float)l.Mana.Current / (float)l.Mana.Total : 0.f;
    }
    bool IsAlive(uintptr_t lifeAddr) const {
        Life l = ReadLife(lifeAddr);
        return l.Valid && l.Health.Current > 0;
    }
    bool GetWorldPosition(uintptr_t renderAddr, float& x, float& y, float& z) const {
        Render r = ReadRender(renderAddr);
        if (!r.Valid) return false;
        x = r.WorldX;
        y = r.WorldY;
        z = r.WorldZ;
        return true;
    }
    int GetItemRarity(uintptr_t modsAddr) const {
        Mods m = ReadMods(modsAddr);
        return m.Valid ? m.Rarity : 0;
    }
    bool IsItemIdentified(uintptr_t modsAddr) const {
        Mods m = ReadMods(modsAddr);
        return m.Valid && m.IsIdentified;
    }
    int GetStackCount(uintptr_t stackAddr) const {
        Stack s = ReadStack(stackAddr);
        return s.Valid ? s.CurrentSize : 0;
    }
    std::string GetPlayerName(uintptr_t playerAddr) const {
        return ReadPlayer(playerAddr).Name;
    }
    bool IsChestOpened(uintptr_t chestAddr) const {
        Chest c = ReadChest(chestAddr);
        return c.Valid && c.IsOpened;
    }

    // Read a ground effect from a VisibleServerGroundEffect entity. Pass the
    // ENTITY address (Entity::Address), NOT a component address — the host
    // resolves the "GroundEffect" component itself (it is not in the per-entity
    // component-address table). Returns an invalid GroundEffect if the entity has
    // no GroundEffect component, or if the host predates this API (it lives on
    // the HostAbi tail and is null-checked). Distinguish effects via TypeId, e.g.
    // "ShockedGround" / "IgnitedGround" / "CausticCloud" / "ChilledGround".
    GroundEffect ReadGroundEffect(uintptr_t entityAddr) const {
        if (m_host && m_host->read_ground_effect && entityAddr != 0) {
            GroundEffectAbi a{};
            if (m_host->read_ground_effect(entityAddr, &a))
                return GroundEffect::FromAbi(a, m_host);
        }
        return {};
    }
};

// Inventories, their items, and item-detail lookups. Reached as ctx()->Inventory.
// Item base defensive values (base, not the computed tooltip total).
struct ItemBaseStats {
    bool Valid = false;
    int Armour = 0, Evasion = 0, EnergyShield = 0, Ward = 0;
};

// One item's shop listing (InventoryService::ReadItemListing): its note, the price in it and its
// lock state. Supported == false on a host older than this call. Status: 1 read; -1 unreadable
// (no item at the address, a value the host does not trust, a note that kept growing while it
// was asked for again; also the value on an older host);
// -2 the host cannot read game memory now: ask again later. The other fields are filled only
// with Status 1.
struct ItemListing {
    bool        Supported = false;
    int         Status = -1;
    bool        HasNote = false;        // the item carries a note
    bool        HasPrice = false;       // the note holds a price: Amount and Currency are set
    bool        Locked = false;         // the game shows the padlock; the game decides whether
                                        // repricing or removing is allowed
    bool        EditGrace = false;      // the short grace after a price change, before the lock
    bool        Secured = false;        // the game marks the listing as secured by a buyer (the
                                        // item tooltip's line)
    bool        CannotRemove = false;   // the game marks the listing as one the seller cannot take
                                        // out now
    int64_t     LockUntilUnix = 0;      // when the lock ends, unix seconds; 0 = none. An estimate:
                                        // the server lifts the lock, sometimes earlier; Locked with
                                        // an end in the past means that update has not arrived yet
    double      Amount = 0.0;           // the price (> 0, not always whole), with HasPrice
    int         PriceKind = PSDK_LISTING_PRICE_NONE;   // the note's leading word (PSDK_LISTING_PRICE_*)
    std::string Currency;               // the currency code as the note wrote it, e.g. "divine"
    std::string Note;                   // the whole note, UTF-8
};

// One skill an item grants (InventoryService::ReadItemGrantedSkills).
struct GrantedSkill {
    uintptr_t   GemEntity = 0;   // the gem's entity; changes whenever the game re-sends the item
    int         Index = 0;       // position in the item's list (0-based)
    int         Level = -1;      // the gem's level (1-40); -1 when unreadable
    std::string Path;            // the gem's metadata path; compare case-insensitively
    std::string Name;            // the gem's name in the game's language (usually the skill's), UTF-8

    static GrantedSkill FromAbi(const GrantedSkillAbi& a) {
        GrantedSkill s;
        s.GemEntity = a.gem_entity;
        s.Index     = a.index;
        s.Level     = a.level;
        s.Path      = a.path ? a.path : "";
        s.Name      = a.name ? a.name : "";
        return s;
    }
};

// The skills an item grants. Supported == false on a host older than this call. Status: n >= 0
// skills (Skills holds them, in the item's order; 0 = the item grants none); -1 unreadable (also
// the value on an older host); -2 the host cannot read game memory now: ask again later.
struct GrantedSkillList {
    bool Supported = false;
    int  Status = -1;
    std::vector<GrantedSkill> Skills;
};

// One offer of the Well of Souls window (InventoryService::ReadUnveilOptions). Key an offer by
// Index (and Hash32), never by an address.
struct UnveilOption {
    int         Index = -1;          // the game's option number, 0-based, in display order
    bool        Selected = false;    // the offer the player clicked (Confirm not pressed yet)
    int         GenerationType = 0;  // 1 prefix, 2 suffix or 3 (Mods.dat GenerationType 3); a mod
                                     // of any other type makes the whole call -1
    int         Level = 0;           // Mods.dat Level of the row
    uint32_t    Hash32 = 0;          // Mods.dat HASH32
    int         Tier = 0;            // 1 = best for the slot item's class (the number the game's
                                     // advanced tooltip shows); 0 = no tier known
    int         TierCount = 0;       // tiers of this mod for that class; 0 when Tier is 0
    std::vector<int32_t> Values;     // the rolled raw stat values in the mod's stat order (as
                                     // ReadItemMods gives an item's mods)
    uintptr_t   ItemEntity = 0;      // the item in the slot (the inventory named "Unveiling1");
                                     // 0 when unreadable
    std::string Id;                  // Mods.dat Id
    std::string AffixName;           // the affix name in the game's language, UTF-8

    // Reads a field only when the host's struct holds it whole (its size_bytes): the fields past
    // an older host's struct keep their defaults.
    static UnveilOption FromAbi(const UnveilOptionAbi& a) {
        UnveilOption o;
        const size_t hostBytes = a.size_bytes;
        if (hostBytes >= offsetof(UnveilOptionAbi, index) + sizeof(a.index)) o.Index = a.index;
        if (hostBytes >= offsetof(UnveilOptionAbi, selected) + sizeof(a.selected)) o.Selected = a.selected != 0;
        if (hostBytes >= offsetof(UnveilOptionAbi, generation_type) + sizeof(a.generation_type))
            o.GenerationType = a.generation_type;
        if (hostBytes >= offsetof(UnveilOptionAbi, level) + sizeof(a.level)) o.Level = a.level;
        if (hostBytes >= offsetof(UnveilOptionAbi, hash32) + sizeof(a.hash32)) o.Hash32 = a.hash32;
        if (hostBytes >= offsetof(UnveilOptionAbi, tier) + sizeof(a.tier)) o.Tier = a.tier;
        if (hostBytes >= offsetof(UnveilOptionAbi, tier_count) + sizeof(a.tier_count)) o.TierCount = a.tier_count;
        if (hostBytes >= offsetof(UnveilOptionAbi, value_count) + sizeof(a.value_count) &&
            hostBytes >= offsetof(UnveilOptionAbi, values) + sizeof(a.values)) {
            constexpr int32_t kMaxValues = static_cast<int32_t>(sizeof(UnveilOptionAbi::values) / sizeof(int32_t));
            const int32_t n = a.value_count < 0 ? 0 : (a.value_count > kMaxValues ? kMaxValues : a.value_count);
            o.Values.assign(a.values, a.values + n);
        }
        if (hostBytes >= offsetof(UnveilOptionAbi, item_entity) + sizeof(a.item_entity)) o.ItemEntity = a.item_entity;
        if (hostBytes >= offsetof(UnveilOptionAbi, id) + sizeof(a.id) && a.id) o.Id = a.id;
        if (hostBytes >= offsetof(UnveilOptionAbi, affix_name) + sizeof(a.affix_name) && a.affix_name)
            o.AffixName = a.affix_name;
        return o;
    }
};

// The offers the Well of Souls window shows. Supported == false on a host older than this call.
// Status: n >= 0 offers (Options holds them, in the game's option order; 0 = none on screen: the
// window closed, or not revealed yet); -1 unreadable (also the value on an older host); -2 the
// host cannot read game memory now: ask again later.
struct UnveilOptionList {
    bool Supported = false;
    int  Status = -1;
    std::vector<UnveilOption> Options;
};

class InventoryService {
    const InventoryServiceAbi* m_abi = nullptr;
    const HostAbi*          m_host = nullptr;
public:
    void Init(const InventoryServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    void Scan(int inventoryId) const {
        if (m_abi && m_abi->scan) m_abi->scan(inventoryId);
    }

    // THE way to refresh the merchant-shop tabs: call it every 250-1000 ms while you read them.
    // Scan(PSDK_INVENTORY_ID_MERCHANT_TAB_FIRST) tells the host a plugin wants the merchant tabs,
    // then Scan(-1) reads every loaded tab. A Scan(id) of one merchant id reads only that tab, and
    // the other tabs drop out within 5 s; two scans in the same frame replace each other (the
    // host keeps one pending scan request).
    void ScanMerchantTabs() const {
        Scan(PSDK_INVENTORY_ID_MERCHANT_TAB_FIRST);
        Scan(-1);
    }

    InventorySnapshot ReadSnapshot(int inventoryId) const {
        InventorySnapshot result;
        // Do not inspect the tail pointer until its complete byte extent is
        // present: an older plugin host may end immediately before this field.
        if (!m_host || m_host->size_bytes < offsetof(HostAbi, read_inventory_snapshot) +
                sizeof(m_host->read_inventory_snapshot) || !m_host->read_inventory_snapshot)
            return result;
        result.Supported = true;
        InventoryAbi raw{};
        uint64_t stamp = 0;
        uint64_t area = 0;
        struct Ctx { std::vector<InventoryItem> items; const HostAbi* host; } callback{{}, m_host};
        const int32_t ready = m_host->read_inventory_snapshot(inventoryId, &raw, &stamp, &area,
            [](const InventoryItemAbi* item, void* userdata) -> int32_t {
                auto* state = static_cast<Ctx*>(userdata);
                if (!item) return 0;
                // Copy strings synchronously while the host retains the exact
                // publication that owns these item handles.
                state->items.push_back(InventoryItem::FromAbi(*item, state->host));
                return 1;
            }, &callback);
        if (ready == 1 && stamp != 0 && raw.inventory_id == inventoryId) {
            result.Ready = true;
            result.ScanStamp = stamp;
            result.AreaChangeCounter = area;
            result.Value = Inventory::FromAbi(raw);
            result.Value.Items = std::move(callback.items);
        }
        return result;
    }

    Inventory Get(int inventoryId) const {
        InventoryAbi raw{};
        if (m_abi && m_abi->get && m_abi->get(inventoryId, &raw)) {
            Inventory inv = Inventory::FromAbi(raw);
            inv.Items = GetItems(inventoryId);
            return inv;
        }
        return {};
    }

    std::vector<InventoryItem> GetItems(int inventoryId) const {
        std::vector<InventoryItem> out;
        if (!m_abi || !m_abi->enumerate_items) return out;
        struct Ctx { std::vector<InventoryItem>* out; const HostAbi* host; };
        Ctx c{ &out, m_host };
        m_abi->enumerate_items(inventoryId,
            [](const InventoryItemAbi* it, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(InventoryItem::FromAbi(*it, p->host));
                return 1;
            },
            &c);
        return out;
    }

