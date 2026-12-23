    void Unsubscribe(Token tok) {
        if (!tok.Valid() || !m_abi || !m_abi->unsubscribe) return;
        auto it = m_holders.find(tok.Value);
        if (it == m_holders.end()) return;
        m_abi->unsubscribe(tok.Value);
        delete it->second;
        m_holders.erase(it);
    }
};

// Per-plugin overlay requests (receive sleeping entities, capture overlay
// input). Auto-cleared on unload. Reached as ctx()->Overlay.
class OverlayService {
    const OverlayServiceAbi* m_abi = nullptr;
    const HostAbi*           m_host = nullptr;
    void*                    m_plugin_token = nullptr;
public:
    void Init(const OverlayServiceAbi* abi, const HostAbi* host, void* token) {
        m_abi          = abi;
        m_host         = host;
        m_plugin_token = token;
    }

    void SetIncludeSleepingEntities(bool enable) const {
        if (m_abi && m_abi->set_include_sleeping_entities) {
            m_abi->set_include_sleeping_entities(m_plugin_token, enable ? 1 : 0);
        }
    }

    void SetWantsOverlayInput(bool enable) const {
        if (m_abi && m_abi->set_wants_overlay_input) {
            m_abi->set_wants_overlay_input(m_plugin_token, enable ? 1 : 0);
        }
    }

    // Optional tail (desktop 365+): reached through m_host (OverlayServiceAbi is
    // frozen), the pointer read only when the host's HostAbi covers it.
    bool HasEntityScanFlags() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, set_entity_scan_flags) +
                   sizeof(m_host->set_entity_scan_flags) && m_host->set_entity_scan_flags;
    }

    // This plugin's wider entity scan (EntityScan::* bits; 0 drops it). Auto-
    // cleared on disable / unload; clear it yourself when you no longer need it,
    // the sleeping scan costs the host a fuller entity walk.
    //   IncludeSleeping: the entity list also carries the sleeping map
    //     (Entity::IsSleeping) and decoration ids; Useless entities still need
    //     SetIncludeSleepingEntities.
    //   StashObjects: GameService::EnumerateStashObjects answers (implies
    //     IncludeSleeping).
    // No-op on a host older than this call.
    void SetEntityScanFlags(uint32_t flags) const {
        if (HasEntityScanFlags()) m_host->set_entity_scan_flags(m_plugin_token, flags);
    }

    // Optional tail (desktop 366+): informational windows with the host's gear menu
    // (HostAbi::info_window_begin). Use PluginSDK::InfoWindow (PluginInfoWindow.h),
    // which falls back to a plain ImGui window on an older host.
    bool HasInfoWindows() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, info_window_end) +
                   sizeof(m_host->info_window_end) && m_host->info_window_begin && m_host->info_window_end;
    }
    int32_t BeginInfoWindow(const InfoWindowDescAbi& desc, uint8_t* ioOpen, InfoWindowFrameAbi* out) const {
        return HasInfoWindows() ? m_host->info_window_begin(m_plugin_token, &desc, ioOpen, out) : 0;
    }
    void EndInfoWindow() const {
        if (HasInfoWindows()) m_host->info_window_end(m_plugin_token);
    }
};

// Controller buttons for GamepadService::Pulse (PSDK_GAMEPAD_*).
enum class GamepadButton : int32_t {
    A = PSDK_GAMEPAD_A, B = PSDK_GAMEPAD_B, X = PSDK_GAMEPAD_X, Y = PSDK_GAMEPAD_Y,
    Start = PSDK_GAMEPAD_START, Back = PSDK_GAMEPAD_BACK,
    DPadUp = PSDK_GAMEPAD_DPAD_UP, DPadDown = PSDK_GAMEPAD_DPAD_DOWN,
    DPadLeft = PSDK_GAMEPAD_DPAD_LEFT, DPadRight = PSDK_GAMEPAD_DPAD_RIGHT,
    LB = PSDK_GAMEPAD_LB, RB = PSDK_GAMEPAD_RB,
    LS = PSDK_GAMEPAD_LS, RS = PSDK_GAMEPAD_RS,     // stick clicks
    LT = PSDK_GAMEPAD_LT, RT = PSDK_GAMEPAD_RT,     // triggers, fully pressed
};

// What GamepadService::Pulse did (PSDK_GAMEPAD_PULSE_*, plus Unsupported).
enum class GamepadPulseResult : int32_t {
    Admitted       = PSDK_GAMEPAD_PULSE_ADMITTED,         // on its way to the game
    Refused        = PSDK_GAMEPAD_PULSE_REFUSED,          // not now: nothing pressed, retry later
    BadArgument    = PSDK_GAMEPAD_PULSE_BAD_ARGUMENT,
    NotRequested   = PSDK_GAMEPAD_PULSE_NOT_REQUESTED,    // call RequestOutput(true) first
    HostAutomation = PSDK_GAMEPAD_PULSE_HOST_AUTOMATION,  // host automation drives input: nothing stays pressed
    NotEnabled     = PSDK_GAMEPAD_PULSE_NOT_ENABLED,      // the plugin is not enabled
    Unsupported    = -100,                                // a host older than desktop 366
};

// The host's controller output (PSDK_GAMEPAD_STATUS_*, plus Unsupported).
enum class GamepadOutputStatus : int32_t {
    Unsupported           = -1,                                        // a host older than desktop 366
    Idle                  = PSDK_GAMEPAD_STATUS_IDLE,                  // nobody asks for output
    WaitingForGame        = PSDK_GAMEPAD_STATUS_WAITING_FOR_GAME,
    NoController          = PSDK_GAMEPAD_STATUS_NO_CONTROLLER,
    KeyboardMode          = PSDK_GAMEPAD_STATUS_KEYBOARD_MODE,          // the game is in mouse / keyboard mode
    Ready                 = PSDK_GAMEPAD_STATUS_READY,                  // a press can reach the game now
    NotInFront            = PSDK_GAMEPAD_STATUS_NOT_IN_FRONT,           // another window (POEFixer's menu too) is in front
    UnsupportedBuild      = PSDK_GAMEPAD_STATUS_UNSUPPORTED_BUILD,
    Busy                  = PSDK_GAMEPAD_STATUS_BUSY,
    Error                 = PSDK_GAMEPAD_STATUS_ERROR,
    UnsupportedController = PSDK_GAMEPAD_STATUS_UNSUPPORTED_CONTROLLER,
    ForeignHook           = PSDK_GAMEPAD_STATUS_FOREIGN_HOOK,
    IncompatibleBridge    = PSDK_GAMEPAD_STATUS_INCOMPATIBLE_BRIDGE,
};

struct GamepadState {
    GamepadOutputStatus Status = GamepadOutputStatus::Unsupported;
    int  Port = -1;            // XInput index (0-3); -1 for native controllers or unavailable output. Use Ready().
    int  ControllerUi = -1;    // 1 the game shows its controller UI, 0 mouse / keyboard UI, -1 unknown
    bool Requested = false;    // this plugin holds RequestOutput(true)
    bool Ready() const { return Status == GamepadOutputStatus::Ready; }
};

// Press buttons on the controller the GAME has selected (desktop 366+), added to
// what the player presses on it, as the host's AutoPot and Hotkeys do. Reached as
// ctx()->Gamepad. A press reaches the game only while the game is in controller mode
// and its own window is in front (GetState().Ready(); Game.IsForeground() also counts
// POEFixer's windows, this does not), and never while host automation drives the
// game's input. RequestOutput(true) while your feature is on, not around each press
// (the host attaches to the game's controller only while someone asks; dropped on
// disable / unload), then Pulse from a worker thread: Pulse and Cancel can block for
// up to a few hundred milliseconds. A press releases itself; the same button can be
// pressed again from hold + about 100 ms after it was admitted (a repeat cycle of at
// least 200 ms). A held button hides other presses of the same button meanwhile.
class GamepadService {
    const HostAbi* m_host = nullptr;
    void*          m_plugin_token = nullptr;
public:
    void Init(const HostAbi* host, void* token) {
        m_host         = host;
        m_plugin_token = token;
    }

    // The host has controller output for plugins (all four calls).
    bool IsSupported() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, gamepad_get_status) +
                   sizeof(m_host->gamepad_get_status) && m_host->gamepad_request_output &&
               m_host->gamepad_pulse && m_host->gamepad_cancel && m_host->gamepad_get_status;
    }

    // Ask for (true) or withdraw (false, also releases what this plugin holds) controller
    // output. The first request takes one of 16 output slots, kept until the plugin is
    // disabled. False on an older host, when the plugin is not enabled, or when no slot
    // is free (retry later).
    bool RequestOutput(bool enable) const {
        return IsSupported() && m_host->gamepad_request_output(m_plugin_token, enable ? 1 : 0) != 0;
    }

    // Press `button` for holdMs (100-9950 ms), with the left trigger held for the same
    // time when holdLeftTrigger. Admitted = admitted, not proof the game read it.
    GamepadPulseResult Pulse(GamepadButton button, int holdMs = 100, bool holdLeftTrigger = false) const {
        if (!IsSupported()) return GamepadPulseResult::Unsupported;
        return static_cast<GamepadPulseResult>(m_host->gamepad_pulse(m_plugin_token,
            static_cast<int32_t>(button), holdMs, holdLeftTrigger ? PSDK_GAMEPAD_WITH_LT : 0u));
    }

    // Release every button this plugin's pulses still hold (never anyone else's).
    void Cancel() const {
        if (IsSupported()) m_host->gamepad_cancel(m_plugin_token);
    }

    // Status Unsupported on an older host.
    GamepadState GetState() const {
        GamepadState state;
        if (!IsSupported()) return state;
        GamepadStatusAbi abi{};
        abi.size_bytes = sizeof(abi);
        if (!m_host->gamepad_get_status(m_plugin_token, &abi)) return state;
        state.Status       = static_cast<GamepadOutputStatus>(abi.status);
        state.Port         = abi.port;
        state.ControllerUi = abi.controller_ui;
        state.Requested    = abi.requested != 0;
        return state;
    }
};

// The game client's language as the host knows it (LanguageService::GameLanguage).
struct GameLanguageInfo {
    std::string gameCode = "en";       // Languages.dat code: "en", "fr", "de", "pt-BR", "ru", "th",
                                       // "zh-TW", "zh-CN", "es", "ko-KR", "ja-JP"
    std::string csdName  = "English";  // .csd block name: the language of FormatStatDescriptionLang
    uint64_t    revision = 0;          // moves only when the game language changes
    bool        known    = false;      // false on an older host (English assumed)
};

// Languages (desktop 371+), reached as ctx()->Lang: the program's UI language (your own
// texts follow it), the game client's language (game text you match or show follows it), the
// host's shared kit texts, revisions of the game data the host installs, and the game's own
// UI strings. Every call works on an older host too: English, 0 or "".
class LanguageService {
    const HostAbi* m_host = nullptr;

    bool HasUiLanguage() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, get_ui_language) + sizeof(m_host->get_ui_language) &&
               m_host->get_ui_language;
    }
    bool HasGameLanguage() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, get_game_language) + sizeof(m_host->get_game_language) &&
               m_host->get_game_language;
    }
    bool HasHostText() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, get_host_text) + sizeof(m_host->get_host_text) &&
               m_host->get_host_text;
    }
    bool HasGameDataRevision() const {
        return m_host &&
               m_host->size_bytes >= offsetof(HostAbi, get_game_data_revision) + sizeof(m_host->get_game_data_revision) &&
               m_host->get_game_data_revision;
    }
    bool HasGameString() const {
        return m_host && m_host->size_bytes >= offsetof(HostAbi, get_game_string) + sizeof(m_host->get_game_string) &&
               m_host->get_game_string;
    }

public:
    void Init(const HostAbi* host) { m_host = host; }

    // The host answers languages, kit texts and game-data revisions (desktop 371+).
    bool IsSupported() const {
        return HasUiLanguage() && HasGameLanguage() && HasHostText() && HasGameDataRevision();
    }

    // The program's UI language, a program code ("en", "pt_BR", "ru", "th", "de", "fr", "es",
    // "ja", "ko", "zh_TW"); "en" on an older host. *revision (when given) moves every time the
    // host loads a language: reload your texts when it moves. 0 on an older host.
    std::string UiLanguage(uint64_t* revision = nullptr) const {
        if (revision) *revision = 0;
        if (!HasUiLanguage()) return "en";
        char code[32] = {};
        uint64_t rev = 0;
        const int32_t n = m_host->get_ui_language(code, static_cast<int32_t>(sizeof(code)), &rev);
        if (revision) *revision = rev;
        return (n > 0 && n < static_cast<int32_t>(sizeof(code))) ? std::string(code, static_cast<size_t>(n))
                                                                  : std::string("en");
    }

    // The game client's language (Settings -> General "Game language", else detected); English
    // with known == false on an older host.
    GameLanguageInfo GameLanguage() const {
        GameLanguageInfo info;
        if (!HasGameLanguage()) return info;
        char code[32] = {};
        char csd[64] = {};
        uint64_t rev = 0;
        if (m_host->get_game_language(code, static_cast<int32_t>(sizeof(code)), csd,
                                      static_cast<int32_t>(sizeof(csd)), &rev) != 1)
            return info;
        code[sizeof(code) - 1] = '\0';
        csd[sizeof(csd) - 1] = '\0';
        if (!code[0] || !csd[0]) return info;
        info.gameCode = code;
        info.csdName  = csd;
        info.revision = rev;
        info.known    = true;
        return info;
    }

    // The host's own text for a "plugin_kit_*" key in the UI language (PluginUi.h's shared
    // labels); "" for any other key, an unknown key, or on an older host.
    std::string HostText(const char* key) const {
        if (!key || !HasHostText()) return {};
        char buf[1024] = {};
        const int32_t n = m_host->get_host_text(key, buf, static_cast<int32_t>(sizeof(buf)));
        return (n > 0 && n < static_cast<int32_t>(sizeof(buf))) ? std::string(buf, static_cast<size_t>(n))
                                                                 : std::string();
    }

    // The generation of a game-data group the host installs (PSDK_GAMEDATA_GROUP_*): reload what
    // you derived from it when it moves. 0 = no data yet, an unknown group, or an older host.
    uint64_t GameDataRevision(int32_t group) const {
        return HasGameDataRevision() ? m_host->get_game_data_revision(group) : 0;
    }

    // The game's own UI text (ClientStrings) for `id` in the language of gameCode (a
    // Languages.dat code or alt code; nullptr or "" = the current game language), as the game
    // shows it; "" when unknown or on an older host.
    std::string GameString(const char* id, const char* gameCode = nullptr) const {
        if (!id || !HasGameString()) return {};
        char buf[4096];
        buf[0] = '\0';
        const int32_t n = m_host->get_game_string(id, gameCode, buf, static_cast<int32_t>(sizeof(buf)));
        return (n > 0 && n < static_cast<int32_t>(sizeof(buf))) ? std::string(buf, static_cast<size_t>(n))
                                                                : std::string();
    }
};

// The utility belt: life/mana flasks and charms in slot order (empty =>
// Valid==false). Reached as ctx()->Flasks.
class FlasksService {
    const FlasksServiceAbi* m_abi = nullptr;
    const HostAbi*          m_host = nullptr;
public:
    void Init(const FlasksServiceAbi* abi, const HostAbi* host) {
        m_abi  = abi;
        m_host = host;
    }

    std::optional<Flask> GetFlask(int32_t slot) const {
        if (!m_abi || !m_abi->get_flask) return std::nullopt;
        FlaskAbi a{};
        if (!m_abi->get_flask(slot, &a)) return std::nullopt;
        return Flask::FromAbi(a, m_host);
    }

    std::optional<Charm> GetCharm(int32_t slot) const {
        if (!m_abi || !m_abi->get_charm) return std::nullopt;
        CharmAbi a{};
        if (!m_abi->get_charm(slot, &a)) return std::nullopt;
        return Charm::FromAbi(a, m_host);
    }

    std::vector<Flask> AllFlasks() const {
        std::vector<Flask> out;
        if (!m_abi || !m_abi->enumerate_flasks) return out;
        struct Ctx { std::vector<Flask>* out; const HostAbi* host; };
        Ctx c{ &out, m_host };
        m_abi->enumerate_flasks(
            [](const FlaskAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(Flask::FromAbi(*a, p->host));
                return 1;
            },
            &c);
        return out;
    }

    std::vector<Charm> AllCharms() const {
        std::vector<Charm> out;
        if (!m_abi || !m_abi->enumerate_charms) return out;
        struct Ctx { std::vector<Charm>* out; const HostAbi* host; };
        Ctx c{ &out, m_host };
        m_abi->enumerate_charms(
            [](const CharmAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                p->out->push_back(Charm::FromAbi(*a, p->host));
                return 1;
            },
            &c);
        return out;
    }

    int32_t FlaskSlotCount() const {
        return (m_abi && m_abi->flask_slot_count) ? m_abi->flask_slot_count() : 0;
    }
    int32_t CharmSlotCount() const {
        return (m_abi && m_abi->charm_slot_count) ? m_abi->charm_slot_count() : 0;
    }
};

// Item prices from the host PriceService. Reached as ctx()->Prices.
struct PriceResult { bool found=false; float chaos=0, divine=0, exalt=0; std::string category; std::string iconPath; };
struct PriceRates  { float divineInChaos=0, exaltedInChaos=0; };
struct PriceStatus { bool loaded=false; int totalItems=0;
                     float divineInChaos=0, exaltedInChaos=0;
                     int catsOk=0, catsPending=0, catsFailed=0; };

class PricesService {
    const PricesServiceAbi* m_abi = nullptr;
    const HostAbi*          m_host = nullptr;
public:
    void Init(const PricesServiceAbi* abi, const HostAbi* host) { m_abi = abi; m_host = host; }

    PriceResult LookupPrice(const std::string& name) const {
        PriceResult r;
        if (!m_abi || !m_abi->lookup_price) return r;
        PriceResultAbi a{};
        if (m_abi->lookup_price(name.c_str(), &a)) {
            r.found = a.found != 0; r.chaos = a.chaos; r.divine = a.divine; r.exalt = a.exalt;
            r.category = a.category;
            if (m_host && m_host->lookup_price_icon) {
                char ip[260] = {};
                if (m_host->lookup_price_icon(name.c_str(), ip, (int32_t)sizeof(ip)))
                    r.iconPath = ip;
            }
        }
        return r;
    }
    PriceRates GetRates() const {
        PriceRates r;
        if (m_abi && m_abi->get_rates) m_abi->get_rates(&r.divineInChaos, &r.exaltedInChaos);
        return r;
    }
    // The host prices items by identity (desktop 371+).
    bool CanLookupByItem() const {
        return m_host &&
               m_host->size_bytes >= offsetof(HostAbi, lookup_price_by_item) + sizeof(m_host->lookup_price_by_item) &&
               m_host->lookup_price_by_item;
    }

    // The price of an item by its identity (rarity, unique name, base item path), never by the
    // localized name the game shows: works in every game language. `item` is an item entity
    // address (an inventory item, or the entity of a WorldItem on the ground). *englishName
    // (when given) gets the English name the price was looked up by ("" when the item could not
    // be read, or on an older host: use LookupPrice by name there).
    PriceResult LookupPriceByItem(uintptr_t item, std::string* englishName = nullptr) const {
        PriceResult r;
        if (englishName) englishName->clear();
        if (!CanLookupByItem()) return r;
        PriceResultAbi a{};
        char name[256] = {};
        const int32_t rc = m_host->lookup_price_by_item(item, &a, name, static_cast<int32_t>(sizeof(name)));
        if (rc < 0) return r;
        name[sizeof(name) - 1] = '\0';
        if (englishName) *englishName = name;
        if (rc == 1 && a.found) {
            a.category[sizeof(a.category) - 1] = '\0';
            r.found = true; r.chaos = a.chaos; r.divine = a.divine; r.exalt = a.exalt;
            r.category = a.category;
            if (name[0] && m_host->lookup_price_icon) {
                char ip[260] = {};
                if (m_host->lookup_price_icon(name, ip, static_cast<int32_t>(sizeof(ip))))
                    r.iconPath = ip;
            }
        }
        return r;
    }

    uint64_t GetRevision() const {
        // This optional callback extends the previously required host prefix.
        // Check the complete pointer's extent before accessing an older table.
        if (!m_host || m_host->size_bytes < offsetof(HostAbi, get_prices_revision) + sizeof(m_host->get_prices_revision))
            return 0;
        return m_host->get_prices_revision ? m_host->get_prices_revision() : 0;
    }
    PriceStatus GetStatus() const {
        PriceStatus s;
        if (m_abi && m_abi->get_status) {
            PriceStatusAbi a{};
            m_abi->get_status(&a);
            s.loaded = a.loaded != 0; s.totalItems = a.total_items;
            s.divineInChaos = a.divine_in_chaos; s.exaltedInChaos = a.exalted_in_chaos;
            s.catsOk = a.cats_ok; s.catsPending = a.cats_pending; s.catsFailed = a.cats_failed;
        }
        return s;
    }
};

// One Runeshape device resolved by the host RuneshapeResolver.
struct Runeshape {
    uint64_t    entityId    = 0;
    uint32_t    color       = 0;
    bool        isUnique    = false;
    int         holeCount   = 0;
    std::string anchorName;
    int         rewardCount = 0;
    int         bestIndex   = -1;
    std::vector<int> propagatingSlots;  // slot(s) whose rune propagates (0.5.4)
    // Best recipe-combination weight at this station (user per-rune weights,
    // Radar -> RuneShape tab; 0 when the user has no weights configured).
    int         comboWeight = 0;
    // Anchor rune identity: Expedition2Runes row index (-1 = anchor-less
    // unique station) and the anchor's slot position (0-based).
    int         anchorRuneIdx = -1;
    int         anchorPos     = 0;
    // Collected or broken/unavailable — the host hides it on the radar;
    // overlays should gray it out.
    bool        completed     = false;
    // Per-slot rune indices of the best-priced recipe (empty = unknown; show
    // just the anchor rune in its slot). -1 entries = empty slots.
    std::vector<int> bestRunes;
};

// One reward slot for a Runeshape device.
struct RuneshapeReward {
    std::string name;
    int         count      = 0;
    float       unitChaos  = 0.f;
    float       totalChaos = 0.f;
    bool        priced     = false;
    // Rune propagation (0.5.4): rune(s) at this recipe's propagating slot(s).
    std::string propagatingRunes;            // e.g. "Power" / "Cold, Time"; "" if none
    int         propagatingCount   = 0;
    bool        propagatingHasRare = false;  // any propagating rune is rare ("purple")
    // Combination weight of THIS recipe: sum of the user's per-rune weights
    // over its slots (Radar -> RuneShape tab).
    int         comboWeight        = 0;
    // Number of rune slots in this recipe (recipe size).
    int         recipeSize         = 0;
};

// Runeshape devices and their per-entity reward lists.
// Reached as ctx()->Runeshape.
class RuneshapeService {
    const RuneshapeServiceAbi* m_abi  = nullptr;
    const HostAbi*             m_host = nullptr;
public:
    void Init(const RuneshapeServiceAbi* abi, const HostAbi* host) {
        m_abi  = abi;
        m_host = host;
    }

    // Collect all resolved Runeshape devices.
    std::vector<Runeshape> Runeshapes() const {
        std::vector<Runeshape> out;
        if (!m_abi || !m_abi->enumerate_runeshapes) return out;
        struct Ctx { std::vector<Runeshape>* out; };
        Ctx c{ &out };
        m_abi->enumerate_runeshapes(
            [](const RuneshapeAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                Runeshape r;
                r.entityId   = a->entity_id;
                r.color      = a->color;
                r.isUnique   = a->is_unique != 0;
                r.holeCount  = a->hole_count;
                r.anchorName = a->anchor_name;  // NUL-terminated char buffer
                r.rewardCount = a->reward_count;
                r.bestIndex  = a->best_index;
                for (int i = 0; i < a->propagating_slot_count && i < 4; ++i)
                    r.propagatingSlots.push_back(a->propagating_slots[i]);
                r.comboWeight   = a->combo_weight;
                r.anchorRuneIdx = a->anchor_rune_idx;
                r.anchorPos     = a->anchor_pos;
                r.completed     = a->completed != 0;
                for (int i = 0; i < a->best_rune_count && i < 12; ++i)
                    r.bestRunes.push_back(a->best_runes[i]);
                p->out->push_back(std::move(r));
                return 1;
            },
            &c);
        return out;
    }

    // Collect rewards for a specific Runeshape entity.
    std::vector<RuneshapeReward> Rewards(uint64_t entityId) const {
        std::vector<RuneshapeReward> out;
        if (!m_abi || !m_abi->enumerate_rewards) return out;
        struct Ctx { std::vector<RuneshapeReward>* out; };
        Ctx c{ &out };
        m_abi->enumerate_rewards(entityId,
            [](const RuneshapeRewardAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                RuneshapeReward r;
                r.name       = a->name;  // NUL-terminated char buffer
                r.count      = a->count;
                r.unitChaos  = a->unit_chaos;
                r.totalChaos = a->total_chaos;
                r.priced     = a->priced != 0;
                r.propagatingRunes   = a->propagating_runes;  // NUL-terminated
                r.propagatingCount   = a->propagating_count;
                r.propagatingHasRare = a->propagating_has_rare != 0;
                r.comboWeight        = a->combo_weight;
                r.recipeSize         = a->recipe_size;
                p->out->push_back(std::move(r));
                return 1;
            },
            &c);
        return out;
    }
};

// ---------------------------------------------------------------------------
// Atlas service — live endgame-atlas panel data (nodes / per-anchor adjacency
// / selection vectors / Rite line seed / eligibility weights), read host-side
// through the GameLibrary atlas offsets. See PsdkAtlasNodeDetail for the
// per-node cost model: request only the detail bits a hot path needs.
// ---------------------------------------------------------------------------

// One atlas node (owned view of AtlasNodeAbi). Grid coords are stable per map;
// the node ADDRESSES churn every frame as the atlas UI rebuilds.
struct AtlasNode {
    int         gridX = 0;
    int         gridY = 0;
    uintptr_t   uiAddress    = 0;   // node UI widget (Ui.ComputeScreenRect target)
    uintptr_t   extraAddress = 0;   // per-node data record
    uint32_t    marker   = 0;       // Record detail: Rite line-map type (0x47B = non-reward)
    uint32_t    flags    = 0;       // Record detail: bit0 AccessibleNow, bit1 Completed
    int         biome    = 0;       // UiState detail: EndGameMapBiomes _rid
    int         mapState = 0;       // UiState detail: low 2 bits; bit1 = completed
    std::string name;               // Name detail: display name ("" unresolved)
};

// One per-anchor adjacency entry (the Rite "conn table"). Neighbour slot
// order is preserved — the reward fn's neighbour rank derives from it.
struct AtlasConnection {
    int x = 0, y = 0;                             // anchor map grid
    std::vector<std::pair<int, int>> neighbors;   // linked grids (up to 5)
};

struct AtlasGridPoint { int x = 0, y = 0; };
// One RAW weight row; keys repeat across rows — dedup-sum client-side.
struct AtlasWeight    { int key = 0; int value = 0; };

class AtlasService {
    const AtlasServiceAbi* m_abi  = nullptr;
    const HostAbi*         m_host = nullptr;
public:
    void Init(const AtlasServiceAbi* abi, const HostAbi* host) {
        m_abi  = abi;
        m_host = host;
    }

    // Atlas panel address; 0 = panel absent (not in game / UI not built).
    uintptr_t GetPanel() const {
        return (m_abi && m_abi->get_panel) ? m_abi->get_panel() : 0;
    }

    // All atlas nodes. detail = PSDK_ATLAS_NODE_* bits; the default skips the
    // expensive names — resolve those lazily via GetNodeName().
    std::vector<AtlasNode> Nodes(
            int detail = PSDK_ATLAS_NODE_RECORD | PSDK_ATLAS_NODE_UISTATE) const {
        std::vector<AtlasNode> out;
        if (!m_abi || !m_abi->enumerate_nodes) return out;
        struct Ctx { std::vector<AtlasNode>* out; };
        Ctx c{ &out };
        m_abi->enumerate_nodes(static_cast<int32_t>(detail),
            [](const AtlasNodeAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                AtlasNode n;
                n.gridX        = a->grid_x;
                n.gridY        = a->grid_y;
                n.uiAddress    = a->ui_addr;
                n.extraAddress = a->extra_addr;
                n.marker       = a->marker;
                n.flags        = a->flags;
                n.biome        = a->biome;
                n.mapState     = a->map_state;
                n.name         = a->name;  // NUL-terminated char buffer
                p->out->push_back(std::move(n));
                return 1;
            },
            &c);
        return out;
    }

    // The per-anchor adjacency table (viewport-dependent: grows/shrinks with
    // the loaded atlas region).
    std::vector<AtlasConnection> Connections() const {
        std::vector<AtlasConnection> out;
        if (!m_abi || !m_abi->enumerate_connections) return out;
        struct Ctx { std::vector<AtlasConnection>* out; };
        Ctx c{ &out };
        m_abi->enumerate_connections(
            [](const AtlasConnAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                AtlasConnection e;
                e.x = a->key_x;
                e.y = a->key_y;
                int n = a->neighbor_count;
                if (n > 5) n = 5;
                e.neighbors.reserve(static_cast<size_t>(n));
                for (int i = 0; i < n; ++i)
                    e.neighbors.emplace_back(a->neighbor_x[i], a->neighbor_y[i]);
                p->out->push_back(std::move(e));
                return 1;
            },
            &c);
        return out;
    }

    // which = 0 -> selection A (revealed Rite-line "purple" maps),
    // which = 1 -> selection B (picked anchors, in pick order).
    std::vector<AtlasGridPoint> Selection(int which) const {
        std::vector<AtlasGridPoint> out;
        if (!m_abi || !m_abi->get_selection) return out;
        struct Ctx { std::vector<AtlasGridPoint>* out; };
        Ctx c{ &out };
        m_abi->get_selection(static_cast<int32_t>(which),
            [](const AtlasGridAbi* g, void* ud) -> int32_t {
                static_cast<Ctx*>(ud)->out->push_back(AtlasGridPoint{ g->x, g->y });
                return 1;
            },
            &c);
        return out;
    }

    // Rite reward-selection seed; 0 = no Rite line / panel absent.
    uint32_t GetLineSeed() const {
        uint32_t seed = 0;
        if (m_abi && m_abi->get_line_seed) m_abi->get_line_seed(&seed);
        return seed;
    }

    // Raw eligibility-weight rows; stat keys depend on the game build.
    std::vector<AtlasWeight> Weights() const {
        std::vector<AtlasWeight> out;
        if (!m_abi || !m_abi->enumerate_weights) return out;
        struct Ctx { std::vector<AtlasWeight>* out; };
        Ctx c{ &out };
        m_abi->enumerate_weights(
            [](const AtlasWeightAbi* w, void* ud) -> int32_t {
                static_cast<Ctx*>(ud)->out->push_back(AtlasWeight{ w->key, w->value });
                return 1;
            },
            &c);
        return out;
    }

    // Display name for a node's uiAddress ("" when unresolved).
    std::string GetNodeName(uintptr_t uiAddress) const {
        if (!m_abi || !m_abi->get_node_name) return {};
        char buf[128] = {};
        int32_t n = m_abi->get_node_name(uiAddress, buf,
                                         static_cast<int32_t>(sizeof(buf)));
        return (n > 0) ? std::string(buf, static_cast<size_t>(n)) : std::string();
    }
};

// ---------------------------------------------------------------------------
// Sekhema service — Trial of the Sekhemas floor-map data (room graph /
// choices / content FK rows) plus the StateMachine flag reads trial objects
// need, read host-side through the GameLibrary SekhemaTrial offsets. The
// graph calls take the trial panel UI address explicitly: keep your own panel
// discovery (ProbeFloor is the cheap per-node BFS pre-filter) or start from
// GetPanel(), the host's direct child-index resolution.
// ---------------------------------------------------------------------------

// Floor header: per-run dynamic state (choices/counter) + per-layer room
// counts of the static graph. (counter & 7) = choices made.
struct SekhemaFloor {
    bool      valid = false;
    uintptr_t floorData  = 0;        // resolved FloorData base (change signal)
    int       layerCount = 0;
    std::vector<int>     roomCounts; // rooms per layer
    std::vector<uint8_t> choices;    // per-layer chosen room index; 0xFF = none
    uint8_t   counter = 0;
};

// One room of the static floor graph (immutable for a whole floor).
struct SekhemaRoom {
    int layer = 0;
    int index = 0;                   // room index within its layer
    std::vector<int> connections;    // room indices in the NEXT layer
};

// One resolved content FK pair. Dispatch on tablePath and read only the field
// meaningful for that table (SanctumRooms -> rowId, SanctumPersistentEffects
// -> rowName) — the other may hold noise where the row layout differs.
struct SekhemaContentFk {
    uintptr_t   rowAddress   = 0;    // DAT row object (identity/change signal)
    uintptr_t   tableAddress = 0;    // DAT table object
    std::string tablePath;           // in-memory .dat table path
    std::string rowId;               // row Id (e.g. "Caverns_Arena_03")
    std::string rowName;             // localized display name
};

// One content entry: which (layer, room) it decorates + its FK pairs. The
// target indices are delivered as read — bounds-check against the graph
// before joining.
struct SekhemaContentEntry {
    int layer = 0;
    int roomIndex = 0;
    std::vector<SekhemaContentFk> fks;   // up to 3
};

class SekhemaService {
    const SekhemaServiceAbi* m_abi  = nullptr;
    const HostAbi*           m_host = nullptr;
public:
    void Init(const SekhemaServiceAbi* abi, const HostAbi* host) {
        m_abi  = abi;
        m_host = host;
    }

    // Host-resolved trial panel (the trial panel under GameUI, floor-object gated);
    // 0 = absent / controller mode / not in game.
    uintptr_t GetPanel() const {
        return (m_abi && m_abi->get_panel) ? m_abi->get_panel() : 0;
    }

    // Cheap probe: the layer count of the FloorData resolving from uiAddress,
    // 0 = not a trial floor. Use as the per-node pre-filter when BFS-scanning
    // the UI tree for the panel.
    int ProbeFloor(uintptr_t uiAddress) const {
        return (m_abi && m_abi->probe_floor)
            ? static_cast<int>(m_abi->probe_floor(uiAddress)) : 0;
    }

    // Floor header; {valid=false} when no FloorData resolves from the panel.
    SekhemaFloor GetFloor(uintptr_t panelAddress) const {
        SekhemaFloor out;
        if (!m_abi || !m_abi->get_floor) return out;
        SekhemaFloorAbi abi{};
        if (!m_abi->get_floor(panelAddress, &abi) || !abi.valid) return out;
        out.valid      = true;
        out.floorData  = abi.floor_data;
        out.layerCount = abi.layer_count;
        int n = abi.layer_count;
        if (n < 0) n = 0;
        if (n > 64) n = 64;
        out.roomCounts.reserve(static_cast<size_t>(n));
        out.choices.reserve(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            out.roomCounts.push_back(abi.room_counts[i]);
            out.choices.push_back(abi.choices[i]);
        }
        out.counter = abi.counter;
        return out;
    }

