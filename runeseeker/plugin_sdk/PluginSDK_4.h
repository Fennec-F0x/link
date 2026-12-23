    std::vector<Inventory> GetAll() const {
        std::vector<Inventory> out;
        if (!m_abi || !m_abi->enumerate) return out;
        struct Ctx { std::vector<Inventory>* out; const InventoryService* self; };
        Ctx c{ &out, this };
        m_abi->enumerate(
            [](const InventoryAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                Inventory inv = Inventory::FromAbi(*a);
                inv.Items = p->self->GetItems(a->inventory_id);
                p->out->push_back(std::move(inv));
                return 1;
            },
            &c);
        return out;
    }

    const char* GetName(int inventoryId) const {
        return (m_abi && m_abi->get_name) ? m_abi->get_name(inventoryId) : "";
    }

    int ReadItemRarity(uintptr_t entityAddr) const {
        return (m_abi && m_abi->read_item_rarity) ? m_abi->read_item_rarity(entityAddr) : 0;
    }
    int ReadItemStackCount(uintptr_t entityAddr) const {
        return (m_abi && m_abi->read_item_stack_count)
            ? m_abi->read_item_stack_count(entityAddr) : 0;
    }

    // Localized base type / unique name as UTF-8 (host 347+), like InventoryItem.
    std::string ReadItemBaseTypeName(uintptr_t entityAddr) const {
        if (!m_abi || !m_abi->read_item_base_type_name) return {};
        size_t needed = m_abi->read_item_base_type_name(entityAddr, nullptr, 0);
        if (needed <= 1) return {};
        std::string s;
        s.resize(needed - 1);
        m_abi->read_item_base_type_name(entityAddr, s.data(), needed);
        return s;
    }

    std::string ReadItemUniqueName(uintptr_t entityAddr) const {
        if (!m_abi || !m_abi->read_item_unique_name) return {};
        size_t needed = m_abi->read_item_unique_name(entityAddr, nullptr, 0);
        if (needed <= 1) return {};
        std::string s;
        s.resize(needed - 1);
        m_abi->read_item_unique_name(entityAddr, s.data(), needed);
        return s;
    }

    std::string ReadItemPath(uintptr_t entityAddr) const {
        if (!m_abi || !m_abi->read_item_path) return {};
        size_t needed = m_abi->read_item_path(entityAddr, nullptr, 0);
        if (needed <= 1) return {};
        std::string s;
        s.resize(needed - 1);
        m_abi->read_item_path(entityAddr, s.data(), needed);
        return s;
    }

    ItemMods ReadItemMods(uintptr_t entityAddr) const {
        ItemMods im{};
        if (!m_abi || !m_abi->read_item_mods_summary) return im;
        ItemModsSummaryAbi s{};
        if (!m_abi->read_item_mods_summary(entityAddr, &s)) return im;
        im.Rarity          = s.rarity;
        im.ItemLevel       = s.item_level;
        im.RequiredLevel   = s.required_level;
        im.CraftedModCount = s.crafted_mod_count;
        im.IsIdentified    = s.is_identified  != 0;
        im.IsCorrupted     = s.is_corrupted   != 0;
        im.IsSplit         = s.is_split       != 0;
        im.IsMirrored      = s.is_mirrored    != 0;
        im.IsRelic         = s.is_relic       != 0;
        im.IsSynthesised   = s.is_synthesised != 0;
        im.Valid           = s.valid != 0;

        if (m_abi->enumerate_item_mods_by_entity) {
            struct Ctx { ItemMods* out; const HostAbi* host; };
            Ctx c{ &im, m_host };
            m_abi->enumerate_item_mods_by_entity(entityAddr,
                [](const ModAbi* mod, PsdkModKind kind, void* ud) -> int32_t {
                    auto* p = static_cast<Ctx*>(ud);
                    Mod m = Mod::FromAbi(*mod, static_cast<ModKind>(kind), p->host);
                    switch (kind) {
                        case PSDK_MOD_KIND_IMPLICIT:
                            p->out->ImplicitMods.push_back(std::move(m));
                            break;
                        case PSDK_MOD_KIND_EXPLICIT:
                            p->out->ExplicitMods.push_back(std::move(m));
                            break;
                        case PSDK_MOD_KIND_ENCHANT:
                            p->out->EnchantMods.push_back(std::move(m));
                            break;
                        case PSDK_MOD_KIND_HELLSCAPE:
                            p->out->HellscapeMods.push_back(std::move(m));
                            break;
                        case PSDK_MOD_KIND_CRUCIBLE:
                            p->out->CrucibleMods.push_back(std::move(m));
                            break;
                        default:
                            break;
                    }
                    return 1;
                },
                &c);
        }
        return im;
    }

    // In-game-style text for a stat key + value(s) via the host .csd formatter
    // (the same formatting the Debug panel uses), in English. Empty if unavailable.
    std::string FormatStat(const std::string& statKey, float v0, float v1 = 0.0f) const {
        if (!m_host || !m_host->format_stat_description) return {};
        char buf[256];
        int32_t n = m_host->format_stat_description(statKey.c_str(), v0, v1, buf,
                                                    static_cast<int32_t>(sizeof(buf)));
        return (n > 0) ? std::string(buf, static_cast<size_t>(n)) : std::string();
    }

    // FormatStat in a named GAME language, as UTF-8: the words the game client
    // shows in that language (the host's stat_descriptions.csd `lang` blocks).
    // `language`: "English", "French", "German", "Portuguese", "Russian", "Thai",
    // "Traditional Chinese", "Simplified Chinese", "Spanish", "Korean", "Japanese"
    // (any case) or a short code ("ko", "ru", "zh-CN", "zh-TW", "pt-BR", ...);
    // nullptr / "" / "English" give FormatStat's text. Empty with *pending = true
    // while the host is still loading the text (its .csd set, or that language,
    // parsed in the background on first use): ask again on a later frame and do
    // not cache that result. Empty with *pending = false: no text - an unknown
    // language or stat, a host whose .csd set failed to load, a non-English
    // language on a host older than desktop 347, or (older host, English) the
    // .csd set still loading there. A stat without a translation keeps its
    // English text; a host that cannot build the language's table at all answers
    // every stat in English.
    std::string FormatStatLocalized(const std::string& statKey, float v0, float v1,
                                    const char* language, bool* pending = nullptr) const {
        if (pending) *pending = false;
        // Tail function: read the pointer only when the host's HostAbi covers it.
        // Routed through m_host (HostAbi tail), not m_abi (InventoryServiceAbi).
        if (!m_host || m_host->size_bytes < offsetof(HostAbi, format_stat_description_lang) +
                sizeof(m_host->format_stat_description_lang) ||
                !m_host->format_stat_description_lang) {
            // Older host: the English spellings the new host accepts still get FormatStat.
            auto isEnglish = [](const char* l) {
                if (!l || !*l) return true;
                std::string k;
                for (; *l; ++l) {
                    char c = *l;
                    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
                    k.push_back(c == '_' ? '-' : c);
                }
                const size_t b = k.find_first_not_of(" \t\r\n");
                if (b == std::string::npos) return false;
                k = k.substr(b, k.find_last_not_of(" \t\r\n") - b + 1);
                return k == "english" || k == "en" || k == "en-us" || k == "en-gb";
            };
            return isEnglish(language) ? FormatStat(statKey, v0, v1) : std::string();
        }
        char buf[2048];
        int32_t n = m_host->format_stat_description_lang(statKey.c_str(), v0, v1, language, buf,
                                                         static_cast<int32_t>(sizeof(buf)));
        if (n < 0 && pending) *pending = true;
        return (n > 0) ? std::string(buf, static_cast<size_t>(n)) : std::string();
    }

    // Base defensive values for an item (base, not the computed tooltip total).
    ItemBaseStats ReadItemBaseStats(uintptr_t entityAddr) const {
        ItemBaseStats r;
        if (!m_host || !m_host->read_item_base_stats) return r;
        int32_t v[4] = { 0, 0, 0, 0 };
        if (m_host->read_item_base_stats(entityAddr, v)) {
            r.Valid = true;
            r.Armour = v[0]; r.Evasion = v[1]; r.EnergyShield = v[2]; r.Ward = v[3];
        }
        return r;
    }

    // Aggregated stats (StatsFromMods) as {statId, value} pairs (waystone
    // Item Rarity/Pack Size/etc. + every aggregated stat).
    std::vector<std::pair<int, int>> ReadItemAggregatedStats(uintptr_t entityAddr) const {
        std::vector<std::pair<int, int>> out;
        if (!m_host || !m_host->read_item_aggregated_stats) return out;
        int32_t buf[128];
        int32_t count = m_host->read_item_aggregated_stats(entityAddr, buf, 64);
        int32_t n = (count < 64) ? count : 64;
        for (int32_t i = 0; i < n; ++i)
            out.emplace_back(buf[2 * i], buf[2 * i + 1]);
        return out;
    }

    // ---- Optional tail (desktop 395+): an item's shop listing and the skills it grants.
    // Routed through m_host (HostAbi tail), never m_abi (InventoryServiceAbi is frozen), and each
    // pointer is read only when the host's HostAbi covers it; Has*() say so up front. `item` is an
    // item's Address from a scan of the last second: the game replaces a listed item's entity
    // whenever its listing changes, so key a listing by inventory id + SlotX/SlotY + Path, never
    // by Address, and never keep an Address. Each call reads the game anew (nothing is cached).

    bool HasItemListing() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, read_item_listing) + sizeof(m_host->read_item_listing) &&
               m_host->read_item_listing;
    }

    // The item's listing (see ItemListing): its note, the price in it and its lock state.
    ItemListing ReadItemListing(uintptr_t item) const {
        ItemListing result;
        if (!HasItemListing()) return result;
        result.Supported = true;
        ItemListingAbi abi{};
        abi.size_bytes = static_cast<uint32_t>(sizeof(ItemListingAbi));
        char buf[1024];
        buf[0] = '\0';
        result.Status = m_host->read_item_listing(item, &abi, buf, static_cast<int32_t>(sizeof(buf)));
        if (result.Status != 1) return result;
        std::string note;
        if (abi.note_bytes >= static_cast<int32_t>(sizeof(buf))) {
            // The note did not fit: ask again, each time with its latest reported size (the
            // listing may change in between), at most kNoteAsks times, and take every field from
            // the last answer. A note that still does not fit is never handed on cut: -1.
            constexpr int kNoteAsks = 3;
            std::vector<char> big;
            for (int ask = 0; ask < kNoteAsks; ++ask) {
                big.assign(static_cast<size_t>(abi.note_bytes) + 1, '\0');
                abi = ItemListingAbi{};
                abi.size_bytes = static_cast<uint32_t>(sizeof(ItemListingAbi));
                result.Status = m_host->read_item_listing(item, &abi, big.data(), static_cast<int32_t>(big.size()));
                if (result.Status != 1) return result;
                if (abi.note_bytes < static_cast<int32_t>(big.size())) break;
            }
            if (abi.note_bytes >= static_cast<int32_t>(big.size())) {
                result.Status = -1;   // still growing after the last ask
                return result;
            }
            note = TextBeforeNul(big.data(), big.size());
        } else {
            note = TextBeforeNul(buf, sizeof(buf));
        }
        abi.currency[sizeof(abi.currency) - 1] = '\0';
        result.HasNote       = (abi.flags & PSDK_LISTING_HAS_NOTE) != 0;
        result.HasPrice      = (abi.flags & PSDK_LISTING_HAS_PRICE) != 0;
        result.Locked        = (abi.flags & PSDK_LISTING_LOCKED) != 0;
        result.EditGrace     = (abi.flags & PSDK_LISTING_EDIT_GRACE) != 0;
        result.Secured       = (abi.flags & PSDK_LISTING_SECURED) != 0;
        result.CannotRemove  = (abi.flags & PSDK_LISTING_CANNOT_REMOVE) != 0;
        result.LockUntilUnix = abi.lock_until_unix;
        result.Amount        = abi.amount;
        result.PriceKind     = abi.price_kind;
        result.Currency      = abi.currency;
        result.Note          = std::move(note);
        return result;
    }

    bool HasGrantedSkills() const {
        return m_host &&
               m_host->size_bytes >= offsetof(HostAbi, enumerate_item_granted_skills) +
                   sizeof(m_host->enumerate_item_granted_skills) &&
               m_host->enumerate_item_granted_skills;
    }

    // The skills the item grants (see GrantedSkillList): the skill an amulet rolled, the one a
    // staff or a sceptre grants, with each gem's level and name.
    GrantedSkillList ReadItemGrantedSkills(uintptr_t item) const {
        GrantedSkillList result;
        if (!HasGrantedSkills()) return result;
        result.Supported = true;
        result.Status = m_host->enumerate_item_granted_skills(item,
            [](const GrantedSkillAbi* s, void* ud) -> int32_t {
                // Copy the strings now: they are valid during this callback only.
                if (s) static_cast<std::vector<GrantedSkill>*>(ud)->push_back(GrantedSkill::FromAbi(*s));
                return 1;
            }, &result.Skills);
        if (result.Status < 0) result.Skills.clear();
        return result;
    }

    // ---- Optional tail (desktop 396+): the offers of the Well of Souls window. Routed through
    // m_host like the tail above, the pointer read only when the host's HostAbi covers it;
    // HasUnveilOptions() says so up front. The offers are there only while the window shows them
    // (after Reveal; during the reveal animation they appear one by one): poll a few times a
    // second at most while the window is open. Each call reads the game anew (nothing is cached).
    // The slot item: any offer's ItemEntity, or the inventory named "Unveiling1".

    bool HasUnveilOptions() const {
        return m_host &&
               m_host->size_bytes >= offsetof(HostAbi, enumerate_unveil_options) +
                   sizeof(m_host->enumerate_unveil_options) &&
               m_host->enumerate_unveil_options;
    }

    // The offers on screen (see UnveilOptionList), each with its Mods.dat row, rolled values and
    // its tier for the slot item's class.
    UnveilOptionList ReadUnveilOptions() const {
        UnveilOptionList result;
        if (!HasUnveilOptions()) return result;
        result.Supported = true;
        result.Status = m_host->enumerate_unveil_options(
            [](const UnveilOptionAbi* o, void* ud) -> int32_t {
                // Copy the strings now: they are valid during this callback only.
                if (o) static_cast<std::vector<UnveilOption>*>(ud)->push_back(UnveilOption::FromAbi(*o));
                return 1;
            }, &result.Options);
        if (result.Status < 0) result.Options.clear();
        return result;
    }

private:
    // The NUL-terminated text in buf (at most size - 1 bytes when no NUL is found).
    static std::string TextBeforeNul(const char* buf, size_t size) {
        size_t n = 0;
        while (n + 1 < size && buf[n] != '\0') ++n;
        return std::string(buf, n);
    }
};

// Walk the game's UI tree (children, paths, visibility, screen rects).
// Reached as ctx()->Ui.
class UiService {
    const UiServiceAbi* m_abi = nullptr;
    const HostAbi*   m_host = nullptr;
public:
    void Init(const UiServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    UiElement Read(uintptr_t addr) const {
        UiElementAbi a{};
        if (m_abi && m_abi->read && m_abi->read(addr, &a))
            return UiElement::FromAbi(a);
        return {};
    }

    std::vector<uintptr_t> GetChildren(uintptr_t addr) const {
        std::vector<uintptr_t> out;
        if (!m_abi || !m_abi->enumerate_children) return out;
        struct Ctx { std::vector<uintptr_t>* out; };
        Ctx c{ &out };
        m_abi->enumerate_children(addr,
            [](uintptr_t child, int32_t , void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(child);
                return 1;
            },
            &c);
        return out;
    }

    uintptr_t GetChildAt(uintptr_t addr, int index) const {
        return (m_abi && m_abi->get_child_at) ? m_abi->get_child_at(addr, index) : 0;
    }

    uintptr_t FollowPath(uintptr_t root, const int* indices, int count) const {
        if (!m_abi || !m_abi->follow_path) return 0;
        return m_abi->follow_path(root,
                                  reinterpret_cast<const int32_t*>(indices),
                                  count);
    }

    bool IsVisible(uintptr_t addr) const {
        return m_abi && m_abi->is_visible && m_abi->is_visible(addr) != 0;
    }

    std::string GetStringId(uintptr_t addr) const {
        if (!m_abi || !m_abi->get_string_id) return {};
        size_t needed = m_abi->get_string_id(addr, nullptr, 0);
        if (needed <= 1) return {};
        std::string s;
        s.resize(needed - 1);
        m_abi->get_string_id(addr, s.data(), needed);
        return s;
    }

    std::string GetText(uintptr_t addr) const {
        if (!m_abi || !m_abi->get_text) return {};
        size_t needed = m_abi->get_text(addr, nullptr, 0);
        if (needed <= 1) return {};
        std::string s;
        s.resize(needed - 1);
        m_abi->get_text(addr, s.data(), needed);
        return s;
    }

    bool ComputeScreenRect(uintptr_t addr, float& x, float& y, float& w, float& h) const {
        if (!m_abi || !m_abi->compute_screen_rect) return false;
        return m_abi->compute_screen_rect(addr, &x, &y, &w, &h) != 0;
    }

    struct ScreenRect { float x = 0, y = 0, w = 0, h = 0; bool ok = false; };

    // Batch variant of ComputeScreenRect. Returns one ScreenRect per input addr
    // (same order). Empty / all-not-ok if the host is too old to provide it.
    std::vector<ScreenRect> ComputeScreenRects(const std::vector<uintptr_t>& addrs) const {
        std::vector<ScreenRect> out(addrs.size());
        // compute_screen_rects lives on the HostAbi tail (see PluginAbi.h), so it
        // is reached through m_host, not m_abi. Old hosts leave it null -> all not-ok.
        if (!m_host || !m_host->compute_screen_rects || addrs.empty()) return out;
        std::vector<PsdkScreenRectAbi> tmp(addrs.size());
        m_host->compute_screen_rects(addrs.data(), static_cast<int32_t>(addrs.size()), tmp.data());
        for (size_t i = 0; i < addrs.size(); ++i)
            out[i] = { tmp[i].x, tmp[i].y, tmp[i].w, tmp[i].h, tmp[i].ok != 0 };
        return out;
    }

    uintptr_t GetGameUiRoot() const {
        return (m_abi && m_abi->get_game_ui_root) ? m_abi->get_game_ui_root() : 0;
    }
    uintptr_t GetUiRoot() const {
        return (m_abi && m_abi->get_ui_root) ? m_abi->get_ui_root() : 0;
    }
    int GetCullValue() const {
        return (m_abi && m_abi->get_cull_value) ? m_abi->get_cull_value() : 0;
    }

    uintptr_t FindPanelByStringId(uintptr_t parent, const char* stringId) const {
        return (m_abi && m_abi->find_panel_by_string_id)
            ? m_abi->find_panel_by_string_id(parent, stringId) : 0;
    }

    // ---- Optional tail (desktop 365+): control names and UI search. Both live on
    // the HostAbi tail, so they are reached through m_host (never m_abi:
    // UiServiceAbi is frozen), and each pointer is read only when the host's
    // HostAbi covers it (size_bytes); HasControlNames / HasFindElements say so.
    using MatchKind = UiMatchKind;

    bool HasControlNames() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, ui_get_control_name) +
                   sizeof(m_host->ui_get_control_name) && m_host->ui_get_control_name;
    }

    // The element's locale-independent control name ("death_screen",
    // "respawn_button"), the same in every client language; "" when it has none,
    // the address is unreadable or the host predates this call. GetStringId /
    // GetText return the LOCALIZED display text instead.
    std::string GetControlName(uintptr_t addr) const {
        if (!HasControlNames() || addr == 0) return {};
        char stackBuf[128];
        const size_t n = m_host->ui_get_control_name(addr, stackBuf, sizeof(stackBuf));
        if (n == 0) return {};
        if (n < sizeof(stackBuf)) return std::string(stackBuf, n);
        std::vector<char> big(n + 1, '\0');
        if (m_host->ui_get_control_name(addr, big.data(), big.size()) == 0) return {};
        return std::string(big.data());   // a name that changed between the calls stays cut
    }

    bool HasFindElements() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, ui_find_elements) +
                   sizeof(m_host->ui_find_elements) && m_host->ui_find_elements;
    }

    // Breadth-first search below `root` (0 = GetGameUiRoot()), root included, for
    // elements matching `text` by `match`: shallowest first, at most maxResults.
    // visibleOnly: the element and every ancestor up to root must be visible.
    // maxDepth is clamped to 32 and the host reads at most 4000 elements per
    // call. Empty on no match, an empty text or a host older than this call.
    // e.g. FindElements(0, "death_screen", UiMatchKind::ControlName, 12, true, 1).
    std::vector<uintptr_t> FindElements(uintptr_t root, const std::string& text,
                                        UiMatchKind match = UiMatchKind::ControlName,
                                        int maxDepth = 12, bool visibleOnly = true,
                                        int maxResults = 16) const {
        std::vector<uintptr_t> out;
        if (!HasFindElements() || text.empty() || maxResults <= 0 || maxDepth < 0) return out;
        if (maxResults > 4000) maxResults = 4000;   // the host's node budget
        out.resize(static_cast<size_t>(maxResults));
        const int32_t found = m_host->ui_find_elements(root, text.c_str(), static_cast<int32_t>(match),
                                                       maxDepth, visibleOnly ? 1 : 0, out.data(), maxResults);
        out.resize(found > 0 ? static_cast<size_t>(found < maxResults ? found : maxResults) : 0u);
        return out;
    }
};

// Project world/grid coordinates to screen and to the large/mini map.
// Reached as ctx()->Render.
class RenderService {
    const RenderServiceAbi* m_abi = nullptr;
    const HostAbi*       m_host = nullptr;
public:
    void Init(const RenderServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    bool WorldToScreen(float wx, float wy, float wz, float& sx, float& sy) const {
        return m_abi && m_abi->world_to_screen
            && m_abi->world_to_screen(wx, wy, wz, &sx, &sy) != 0;
    }
    bool GridToLargeMap(float gx, float gy, float worldZ, float& sx, float& sy) const {
        return m_abi && m_abi->grid_to_large_map
            && m_abi->grid_to_large_map(gx, gy, worldZ, &sx, &sy) != 0;
    }
    bool GridToMiniMap(float gx, float gy, float worldZ, float& sx, float& sy) const {
        return m_abi && m_abi->grid_to_mini_map
            && m_abi->grid_to_mini_map(gx, gy, worldZ, &sx, &sy) != 0;
    }

    MapTransform GetLargeMapTransform() const {
        MapTransformAbi raw{};
        if (m_abi && m_abi->get_large_map_transform)
            m_abi->get_large_map_transform(&raw);
        return MapTransform::FromAbi(raw);
    }
    MapTransform GetMiniMapTransform() const {
        MapTransformAbi raw{};
        if (m_abi && m_abi->get_mini_map_transform)
            m_abi->get_mini_map_transform(&raw);
        return MapTransform::FromAbi(raw);
    }
};

// RAII view over a walkable-grid snapshot; releases the host buffer on destruct.
class WalkableGridHandle {
    WalkableGridHandleAbi m_h{};
public:
    WalkableGridHandle() = default;
    explicit WalkableGridHandle(const WalkableGridHandleAbi& h) : m_h(h) {}
    WalkableGridHandle(const WalkableGridHandle&) = delete;
    WalkableGridHandle& operator=(const WalkableGridHandle&) = delete;
    WalkableGridHandle(WalkableGridHandle&& o) noexcept : m_h(o.m_h) { o.m_h = {}; }
    WalkableGridHandle& operator=(WalkableGridHandle&& o) noexcept {
        if (this != &o) {
            Reset();
            m_h = o.m_h;
            o.m_h = {};
        }
        return *this;
    }
    ~WalkableGridHandle() { Reset(); }

    void Reset() {
        if (m_h.release && m_h.opaque) m_h.release(m_h.opaque);
        m_h = {};
    }
    const uint8_t* Data() const { return m_h.data; }
    int Width()  const { return m_h.width; }
    int Height() const { return m_h.height; }
    bool Valid() const { return m_h.data != nullptr; }

    size_t SizeBytes() const {
        if (m_h.width <= 0 || m_h.height <= 0) return 0;
        return (static_cast<size_t>(m_h.width)
              * static_cast<size_t>(m_h.height)) / 2;
    }
};

// RAII view over a height-grid snapshot; releases the host buffer on destruct.
class HeightGridHandle {
    HeightGridHandleAbi m_h{};
public:
    HeightGridHandle() = default;
    explicit HeightGridHandle(const HeightGridHandleAbi& h) : m_h(h) {}
    HeightGridHandle(const HeightGridHandle&) = delete;
    HeightGridHandle& operator=(const HeightGridHandle&) = delete;
    HeightGridHandle(HeightGridHandle&& o) noexcept : m_h(o.m_h) { o.m_h = {}; }
    HeightGridHandle& operator=(HeightGridHandle&& o) noexcept {
        if (this != &o) {
            Reset();
            m_h = o.m_h;
            o.m_h = {};
        }
        return *this;
    }
    ~HeightGridHandle() { Reset(); }

    void Reset() {
        if (m_h.release && m_h.opaque) m_h.release(m_h.opaque);
        m_h = {};
    }
    const float* Data() const { return m_h.data; }
    int Width()  const { return m_h.width; }
    int Height() const { return m_h.height; }
    bool Valid() const { return m_h.data != nullptr; }

    size_t ElementCount() const {
        if (m_h.width <= 0 || m_h.height <= 0) return 0;
        return static_cast<size_t>(m_h.width)
             * static_cast<size_t>(m_h.height);
    }
    size_t SizeBytes() const { return ElementCount() * sizeof(float); }
};

// Walkability, terrain height, and loaded tile locations. Reached as ctx()->Terrain.
class TerrainService {
    const TerrainServiceAbi* m_abi = nullptr;
    const HostAbi*        m_host = nullptr;
public:
    void Init(const TerrainServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    WalkableGridHandle GetWalkableGrid() const {
        WalkableGridHandleAbi raw{};
        if (m_abi && m_abi->get_walkable_grid) m_abi->get_walkable_grid(&raw);
        return WalkableGridHandle{ raw };
    }
    HeightGridHandle GetHeightGrid() const {
        HeightGridHandleAbi raw{};
        if (m_abi && m_abi->get_height_grid) m_abi->get_height_grid(&raw);
        return HeightGridHandle{ raw };
    }

    // One grid cell of the walkable grid. Hosts older than GetAreaRooms
    // (AreaRooms::Supported == false) read the wrong byte here; on those,
    // decode GetWalkableGrid() instead.
    bool IsWalkable(int gridX, int gridY) const {
        return m_abi && m_abi->is_walkable && m_abi->is_walkable(gridX, gridY) != 0;
    }
    float GetTerrainHeight(int gridX, int gridY) const {
        return (m_abi && m_abi->get_terrain_height)
            ? m_abi->get_terrain_height(gridX, gridY) : 0.f;
    }
    float GetWorldToGridConvertor() const {
        return (m_abi && m_abi->get_world_to_grid_convertor)
            ? m_abi->get_world_to_grid_convertor() : 0.f;
    }

    void EnumerateTgtLocations(std::function<bool(const TgtLocation&)> cb) const {
        if (!m_abi || !m_abi->enumerate_tgt_locations) return;
        struct Ctx {
            std::function<bool(const TgtLocation&)>* cb;
            const HostAbi*                        host;
        };
        Ctx c{ &cb, m_host };
        m_abi->enumerate_tgt_locations(
            [](const TgtLocationAbi* loc, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                return (*p->cb)(TgtLocation::FromAbi(*loc, p->host)) ? 1 : 0;
            },
            &c);
    }

    // The current area's generated rooms (see AreaRoom), copied from one host
    // publication. Ready == false while not in game, loading, or while the host
    // is still reading the area's rooms: the area's rooms are not known yet, so
    // do not keep using an older list; ask again later. Supported == false on a
    // host older than this call. To copy only when the list changes, keep the
    // last result and refresh it when GetAreaRoomsRevision() != its Revision.
    // Routed through m_host (HostAbi tail), not m_abi (TerrainServiceAbi).
    AreaRooms GetAreaRooms() const {
        AreaRooms result;
        // Tail function: read the pointer only when the host's HostAbi covers it.
        if (!m_host || m_host->size_bytes < offsetof(HostAbi, enumerate_area_rooms) +
                sizeof(m_host->enumerate_area_rooms) || !m_host->enumerate_area_rooms)
            return result;
        result.Supported = true;
        const int32_t ready = m_host->enumerate_area_rooms(
            [](const AreaRoomAbi* room, void* ud) -> int32_t {
                if (room) static_cast<std::vector<AreaRoom>*>(ud)->push_back(AreaRoom::FromAbi(*room));
                return 1;
            },
            &result.Rooms, &result.Revision);
        result.Ready = ready != 0;
        if (!result.Ready) {
            result.Rooms.clear();
            result.Revision = 0;
        }
        return result;
    }

    // Revision of the host's room list without copying it (no allocation):
    // GetAreaRooms().Revision, i.e. 0 while the list is not ready and on a host
    // older than GetAreaRooms. `ready` (optional) receives GetAreaRooms().Ready.
    uint64_t GetAreaRoomsRevision(bool* ready = nullptr) const {
        if (ready) *ready = false;
        if (!m_host || m_host->size_bytes < offsetof(HostAbi, enumerate_area_rooms) +
                sizeof(m_host->enumerate_area_rooms) || !m_host->enumerate_area_rooms)
            return 0;
        uint64_t revision = 0;
        const int32_t isReady = m_host->enumerate_area_rooms(nullptr, nullptr, &revision);
        if (ready) *ready = isReady != 0;
        return isReady != 0 ? revision : 0;
    }
};

// Raw reads from the game process (bytes / strings / std::vector / patterns).
// Reached as ctx()->Memory.
class MemoryService {
    const MemoryServiceAbi* m_abi = nullptr;
    const HostAbi*       m_host = nullptr;
public:
    void Init(const MemoryServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    bool Read(uintptr_t addr, void* buf, size_t size) const {
        return m_abi && m_abi->read && m_abi->read(addr, buf, size) != 0;
    }

    std::string  ReadString(uintptr_t addr)  const { return FetchString(addr, m_host); }
    std::wstring ReadWString(uintptr_t addr) const { return FetchWString(addr, m_host); }

    std::wstring ReadStdWString(uintptr_t containerAddr) const {
        if (!m_abi || !m_abi->read_std_wstring) return {};
        size_t needed = m_abi->read_std_wstring(containerAddr, nullptr, 0);
        if (needed <= 1) return {};
        std::wstring s;
        s.resize(needed - 1);
        m_abi->read_std_wstring(containerAddr, s.data(), needed);
        return s;
    }

    std::vector<uint8_t> ReadStdVector(uintptr_t containerAddr, int elementSize,
                                       int maxElements = 1024) const {
        if (!m_abi || !m_abi->read_std_vector || elementSize <= 0) return {};
        std::vector<uint8_t> buf(static_cast<size_t>(maxElements) * elementSize);
        int32_t count = maxElements;
        if (!m_abi->read_std_vector(containerAddr, elementSize, buf.data(), &count))
            return {};
        if (count < 0) count = 0;
        buf.resize(static_cast<size_t>(count) * elementSize);
        return buf;
    }

    uintptr_t GetBaseAddress() const {
        return (m_abi && m_abi->get_base_address) ? m_abi->get_base_address() : 0;
    }
    uintptr_t GetModuleSize() const {
        return (m_abi && m_abi->get_module_size) ? m_abi->get_module_size() : 0;
    }
    uintptr_t GetPatternAddress(const char* patternName) const {
        return (m_abi && m_abi->get_pattern_address)
            ? m_abi->get_pattern_address(patternName) : 0;
    }
};

// Write to the host log (Info / Warn / Error). Reached as ctx()->Log.
class LogService {
    const LogServiceAbi* m_abi = nullptr;
    const HostAbi*    m_host = nullptr;
public:
    void Init(const LogServiceAbi* abi, const HostAbi* host) {
        m_abi = abi;
        m_host = host;
    }

    void Log(const char* level, const char* message) const {
        if (m_abi && m_abi->log) m_abi->log(level, message ? message : "");
    }
    void Debug(const char* message) const { Log("Debug",   message); }
    void Info (const char* message) const { Log("Info",    message); }
    void Warn (const char* message) const { Log("Warning", message); }
    void Error(const char* message) const { Log("Error",   message); }
};

// Subscribe to host events (area change, frame, attach/detach); the returned
// Token unsubscribes on destruct. Reached as ctx()->Events.
class EventsService {
    const EventsServiceAbi* m_abi = nullptr;
    std::map<uint64_t, std::function<void()>*> m_holders;
public:
    struct Token {
        uint64_t Value = 0;
        bool Valid() const { return Value != 0; }
    };

    void Init(const EventsServiceAbi* abi, const HostAbi* ) {
        m_abi = abi;
    }

    EventsService() = default;
    EventsService(const EventsService&) = delete;
    EventsService& operator=(const EventsService&) = delete;
    EventsService(EventsService&&) = delete;
    EventsService& operator=(EventsService&&) = delete;

    ~EventsService() {
        if (m_abi && m_abi->unsubscribe) {
            for (auto& kv : m_holders) {
                m_abi->unsubscribe(kv.first);
                delete kv.second;
            }
        } else {
            for (auto& kv : m_holders) {
                delete kv.second;
            }
        }
        m_holders.clear();
    }

    Token Subscribe(EventKind kind, std::function<void()> cb) {
        if (!m_abi || !m_abi->subscribe) return {};
        auto* holder = new std::function<void()>(std::move(cb));
        uint64_t tok = m_abi->subscribe(
            static_cast<PsdkEventKind>(kind),
            [](void* ud) {
                (*static_cast<std::function<void()>*>(ud))();
            },
            holder);
        if (!tok) {
            delete holder;
            return {};
        }
        m_holders[tok] = holder;
        return Token{ tok };
    }

    Token OnAreaChange  (std::function<void()> cb) { return Subscribe(EventKind::AreaChange,   std::move(cb)); }
    Token OnFrame       (std::function<void()> cb) { return Subscribe(EventKind::Frame,        std::move(cb)); }
    Token OnGameAttached(std::function<void()> cb) { return Subscribe(EventKind::GameAttached, std::move(cb)); }
    Token OnGameDetached(std::function<void()> cb) { return Subscribe(EventKind::GameDetached, std::move(cb)); }

