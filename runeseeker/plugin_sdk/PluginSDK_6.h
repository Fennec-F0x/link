    // Every room of the static floor graph, in (layer, index) order.
    std::vector<SekhemaRoom> Rooms(uintptr_t panelAddress) const {
        std::vector<SekhemaRoom> out;
        if (!m_abi || !m_abi->enumerate_rooms) return out;
        struct Ctx { std::vector<SekhemaRoom>* out; };
        Ctx c{ &out };
        m_abi->enumerate_rooms(panelAddress,
            [](const SekhemaRoomAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                SekhemaRoom r;
                r.layer = a->layer;
                r.index = a->index;
                int n = a->connection_count;
                if (n > 16) n = 16;
                r.connections.reserve(static_cast<size_t>(n > 0 ? n : 0));
                for (int i = 0; i < n; ++i)
                    r.connections.push_back(a->connections[i]);
                p->out->push_back(std::move(r));
                return 1;
            },
            &c);
        return out;
    }

    // Every content entry, FK rows resolved to id/name strings.
    std::vector<SekhemaContentEntry> Content(uintptr_t panelAddress) const {
        std::vector<SekhemaContentEntry> out;
        if (!m_abi || !m_abi->enumerate_content) return out;
        struct Ctx { std::vector<SekhemaContentEntry>* out; };
        Ctx c{ &out };
        m_abi->enumerate_content(panelAddress,
            [](const SekhemaContentAbi* a, void* ud) -> int32_t {
                auto* p = static_cast<Ctx*>(ud);
                SekhemaContentEntry e;
                e.layer = a->layer;
                e.roomIndex = a->room_index;
                int n = a->fk_count;
                if (n > 3) n = 3;
                e.fks.reserve(static_cast<size_t>(n > 0 ? n : 0));
                for (int i = 0; i < n; ++i) {
                    SekhemaContentFk fk;
                    fk.rowAddress   = a->fks[i].row_addr;
                    fk.tableAddress = a->fks[i].table_addr;
                    fk.tablePath    = a->fks[i].table_path;  // NUL-terminated
                    fk.rowId        = a->fks[i].row_id;
                    fk.rowName      = a->fks[i].row_name;
                    e.fks.push_back(std::move(fk));
                }
                p->out->push_back(std::move(e));
                return 1;
            },
            &c);
        return out;
    }

    // StateMachine used/collected/closed flag: 1 = used, 0 = active,
    // -1 = unreadable (null component / host not attached).
    int GetRoomUsedFlag(uintptr_t stateMachineAddress) const {
        if (!m_abi || !m_abi->get_room_used_flag) return -1;
        int32_t used = 0;
        if (!m_abi->get_room_used_flag(stateMachineAddress, &used)) return -1;
        return used ? 1 : 0;
    }

    // One shared-state VALUE (8 bytes per define_shared_state entry, define
    // order — door open/activate states). False when out of range/unreadable.
    bool GetStateMachineValue(uintptr_t stateMachineAddress, int index,
                              uint64_t& outValue) const {
        outValue = 0;
        if (!m_abi || !m_abi->get_state_machine_value) return false;
        return m_abi->get_state_machine_value(stateMachineAddress,
                                              static_cast<int32_t>(index),
                                              &outValue) != 0;
    }

    // A UI element's StringId StdWString as UTF-8 — the field trial-HUD leaves
    // render their numbers into (NOT the Ui.GetText field). "" when empty.
    std::string GetUiStringId(uintptr_t uiAddress) const {
        if (!m_abi || !m_abi->get_ui_string_id) return {};
        char buf[256] = {};
        int32_t n = m_abi->get_ui_string_id(uiAddress, buf,
                                            static_cast<int32_t>(sizeof(buf)));
        return (n > 0) ? std::string(buf, static_cast<size_t>(n)) : std::string();
    }
};

// Bundles the host services plus the ImGui/D3D handles. Accessed via Plugin::ctx().
struct Context {
    GameService       Game;
    EntitiesService   Entities;
    ComponentsService Components;
    InventoryService  Inventory;
    UiService         Ui;
    RenderService     Render;
    TerrainService    Terrain;
    MemoryService     Memory;
    LogService        Log;
    EventsService     Events;
    OverlayService    Overlay;
    FlasksService     Flasks;
    PricesService     Prices;
    RuneshapeService  Runeshape;
    AtlasService      Atlas;
    SekhemaService    Sekhema;
    GamepadService    Gamepad;      // desktop 366+: Gamepad.IsSupported()
    LanguageService   Lang;         // desktop 371+: Lang.IsSupported(); English on an older host
    void* ImGuiContext = nullptr;
    void* D3DDevice    = nullptr;
};

}

// Wires the host ABI into a plugin instance. Auto-emitted in your DLL when
// PLUGIN_EXPORTS is defined (the inline definition is at the bottom of this
// file) — you never call this yourself.
extern "C" PLUGIN_API void PluginSDK_AttachHost(
    PluginSDK::Plugin* p, const HostAbi* abi, const char* directory);

// The host binds your ImGui context before every DrawUI and DrawSettings call
// (desktop 366+): with Settings -> "Separate menu window" the two run in DIFFERENT
// ImGui contexts (DrawUI in the in-game overlay's, DrawSettings in the menu window's),
// one frame each per loop iteration. Emitted by POEFIXER_PLUGIN_INFO (it needs imgui.h):
// it sets ctx()->ImGuiContext and makes that context current in your own ImGui copy.
// Never call it yourself; keep binding ctx()->ImGuiContext at your own entry points too.
extern "C" PLUGIN_API void PluginSDK_BindImGui(PluginSDK::Plugin* p, void* imguiContext);
// Writes ctx()->ImGuiContext for PluginSDK_BindImGui (the field is private to Plugin).
inline void PluginSDK_SetImGuiContextField(PluginSDK::Plugin* p, void* imguiContext);

namespace PluginSDK {

// Base class for every plugin. Subclass it, implement GetName(), and override
// the hooks you need. The host owns the instance (created via your exported
// CreatePlugin) — never delete it yourself. Reach the host through ctx().
class Plugin {
public:
    virtual ~Plugin() = default;

    // Required: a unique, stable plugin name.
    virtual const char* GetName() const = 0;

    // Enabled (arg = the game is already attached). Acquire resources / load config.
    virtual void OnEnable(bool ) {}

    // Disabled or unloaded. Release resources and persist state.
    virtual void OnDisable() {}

    // Draw your controls inside the host's plugin-settings window.
    virtual void DrawSettings() {}

    // Draw every frame (overlay + windows). Set ImGui's context from
    // ctx()->ImGuiContext first; gate work on ctx()->Game.IsInGame() as needed.
    virtual void DrawUI() {}

    // Persist configuration; the host may call this on shutdown.
    virtual void SaveSettings() {}

    // Return true if DrawUI renders an in-game overlay (vs. windows only).
    virtual bool WantsOverlay() const { return false; }

    // ABI version this plugin was built against; the host checks it on load.
    int GetSDKVersion() const { return PLUGIN_SDK_VERSION; }

protected:

    // The host API. Call services as ctx()->Game, ctx()->Entities, etc.
    const Context* ctx() const { return &m_ctx; }

    // This plugin's folder as UTF-8. Prefer DirectoryPath() for a Unicode-safe
    // path when loading/saving files next to the DLL.
    const char* Directory() const { return m_directory.c_str(); }

    std::filesystem::path DirectoryPath() const {
        if (m_directory.empty()) return {};
        int needed = ::MultiByteToWideChar(
            CP_UTF8, 0, m_directory.c_str(),
            static_cast<int>(m_directory.size()), nullptr, 0);
        if (needed <= 0) return {};
        std::wstring wide(static_cast<size_t>(needed), L'\0');
        ::MultiByteToWideChar(
            CP_UTF8, 0, m_directory.c_str(),
            static_cast<int>(m_directory.size()),
            wide.data(), needed);
        return std::filesystem::path(wide);
    }

    // False if the host ABI is incompatible (older host) — services are inert.
    bool HostCompatible() const { return m_host_compatible; }

private:
    friend void ::PluginSDK_AttachHost(Plugin*, const HostAbi*, const char*);
    friend void ::PluginSDK_SetImGuiContextField(Plugin*, void*);

    Context     m_ctx{};

    std::string m_directory;
    bool        m_host_compatible = false;
};

}

inline void PluginSDK_AttachHost(PluginSDK::Plugin* p,
                                 const HostAbi*  abi,
                                 const char*        directory) {
    if (!p) return;
    p->m_directory = directory ? directory : "";
    p->m_host_compatible =
        (abi != nullptr
         && abi->version == PLUGIN_SDK_VERSION
         // All earlier services remain required; the price revision tail is optional.
         && abi->size_bytes >= offsetof(HostAbi, get_prices_revision));
    if (!p->m_host_compatible) return;

    p->m_ctx.Game      .Init(&abi->game,       abi);
    p->m_ctx.Entities  .Init(&abi->entities,   abi);
    p->m_ctx.Components.Init(&abi->components, abi);
    p->m_ctx.Inventory .Init(&abi->inventory,  abi);
    p->m_ctx.Ui        .Init(&abi->ui,         abi);
    p->m_ctx.Render    .Init(&abi->render,     abi);
    p->m_ctx.Terrain   .Init(&abi->terrain,    abi);
    p->m_ctx.Memory    .Init(&abi->memory,     abi);
    p->m_ctx.Log       .Init(&abi->log,        abi);
    p->m_ctx.Events    .Init(&abi->events,     abi);
    p->m_ctx.Overlay   .Init(&abi->overlay,    abi, p);
    p->m_ctx.Flasks    .Init(&abi->flasks,     abi);
    p->m_ctx.Prices    .Init(&abi->prices,     abi);
    p->m_ctx.Runeshape .Init(&abi->runeshape,  abi);
    p->m_ctx.Atlas     .Init(&abi->atlas,      abi);
    p->m_ctx.Sekhema   .Init(&abi->sekhema,    abi);
    p->m_ctx.Gamepad   .Init(abi, p);
    p->m_ctx.Lang      .Init(abi);
    p->m_ctx.ImGuiContext = abi->imgui_context;
    p->m_ctx.D3DDevice    = abi->d3d_device;
    // The plugin's lang/ folder and the host's UI language (PluginI18n.h): English until the
    // host tells its language (the next bind or Tr call), and on an older host.
    ::PluginSDK::I18n::Detail::Attach(abi, directory);
}

inline void PluginSDK_SetImGuiContextField(PluginSDK::Plugin* p, void* imguiContext) {
    if (p) p->m_ctx.ImGuiContext = imguiContext;
}
