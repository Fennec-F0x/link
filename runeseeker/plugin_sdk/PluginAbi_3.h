    // One coherent inventory reading, including a genuinely empty inventory.
    // Metadata, item visitors, scan_stamp and area_counter come from one retained host
    // publication. Returns 1 only for an actual item scan in that publication's
    // area; 0 for absent/unread/stale/incomplete data. scan_stamp is an opaque
    // per-inventory scan token: equality means the same scan, not a fresh read.
    // All out pointers and cb are required. Strings are valid during each
    // synchronous callback only. Returning 0 from cb cancels the result.
    // InventoryAbi and InventoryServiceAbi stay frozen. Append-only (2026-09-13).
    int32_t (*read_inventory_snapshot)(int32_t inventory_id, InventoryAbi* out,
                                      uint64_t* scan_stamp, uint64_t* area_counter,
                                      PsdkInventoryItemVisitorFn cb, void* userdata);

    // format_stat_description in a named GAME language: the item-context text from
    // the `lang "<language>"` blocks of the host's stat_descriptions.csd, i.e. the
    // words the game client shows in that language. `language` is a .csd language
    // name - "English", "French", "German", "Portuguese", "Russian", "Thai",
    // "Traditional Chinese", "Simplified Chinese", "Spanish", "Korean",
    // "Japanese" (any ASCII case) - or a short code ("ko", "ru", "zh-CN", "zh-TW",
    // "pt-BR", ...); NULL or "" means English: format_stat_description's text,
    // except that loading answers -1 here where that function answers 0.
    // Same buffer contract: NUL-terminated UTF-8 in `out`, cut on a character
    // boundary to out_size; returns the length written (excl. NUL). Returns -1
    // (out = "") while the text is still loading - the host's .csd set, or that
    // language, which the first request after the set is ready parses in the
    // background (well under a second): ask again on a later frame and do not
    // cache the miss. Returns 0 for no text: an unknown language or stat, or a
    // .csd set that failed to load. A stat without a translation keeps its English
    // text, and a host that cannot build the language's table at all (no readable
    // stat_descriptions.csd) answers every stat in English. Optional append-only
    // tail (desktop 347): size-check before use.
    int32_t (*format_stat_description_lang)(const char* stat_key, float v0, float v1,
                                            const char* language,
                                            char* out, int32_t out_size);

    // Generated rooms of the current area (AreaGraph, read on every area by the
    // host): one AreaRoomAbi per named room, in graph/room order, from one
    // retained host publication. Returns 1 when the list is ready - every room
    // was visited, or cb returned 0 to stop - and 0 when it is not (not in game,
    // loading, still being read after an area change, or unreadable on this
    // area); a ready list may be empty. cb may be NULL to ask readiness and the
    // revision alone. *revision (may be NULL) is always written: nonzero names
    // one published list and is never reused for another list while the host
    // runs, 0 whenever the call returns 0; a plugin can keep its copy until the
    // value changes. A faulting cb ends the walk and the call returns 0.
    // Unnamed rooms are not listed. Optional append-only tail (after
    // format_stat_description_lang): size-check before use.
    int32_t (*enumerate_area_rooms)(PsdkAreaRoomVisitorFn cb, void* userdata,
                                    uint64_t* revision);

    // enumerate_area_mods with each line's Stats.dat Id string (AreaModAbi):
    // the same lines in the same order from the same host data. The Id comes
    // from the host's generated map-mod table, the same row that rendered the
    // line, so it is as current as the text. Empty outside a map. Optional
    // append-only tail (after enumerate_area_rooms): size-check before use.
    void (*enumerate_area_mods_ex)(PsdkAreaModExVisitorFn cb, void* userdata);

    // Locale-independent control name of a UI element (the engine's internal
    // name, e.g. "death_screen", "respawn_button", "NPCBuyWindow"), as UTF-8.
    // Unlike get_string_id / get_text (the LOCALIZED display text) it reads the
    // same in every client language; a button usually has a control name and no
    // text, its child label the text and no control name. Returns the full
    // length in bytes (excluding the NUL), 0 when unreadable or empty; when buf
    // and buf_size are non-zero writes at most buf_size - 1 bytes (cut on a
    // UTF-8 character boundary) plus a NUL. Optional append-only tail (after
    // enumerate_area_mods_ex): size-check before use.
    size_t (*ui_get_control_name)(uintptr_t element, char* buf, size_t buf_size);

    // Breadth-first search below `root` (0 = the in-game UI root, what
    // UiService::get_game_ui_root returns), root included at depth 0, for the
    // elements whose match_kind (PSDK_UI_MATCH_*) holds against `text` (UTF-8,
    // non-empty): 0 control name == text, 1 control name starts with text,
    // 2 localized StringId == text. visible_only != 0: the element AND every
    // ancestor up to and including root must be visible (invisible subtrees
    // are skipped whole). Bounded by max_depth (clamped to 32) and a node
    // budget of 4000 elements. Writes up to out_cap addresses into out in BFS
    // order (shallowest first) and returns how many matched within the budget,
    // which may exceed out_cap; -1 on bad arguments (text NULL or empty, an
    // unknown match_kind, max_depth < 0, out_cap < 0, out NULL with out_cap > 0).
    // out may be NULL with out_cap 0 to count. Optional append-only tail (after
    // ui_get_control_name): size-check before use.
    int32_t (*ui_find_elements)(uintptr_t root, const char* text, int32_t match_kind,
                                int32_t max_depth, int32_t visible_only,
                                uintptr_t* out, int32_t out_cap);

    // Wider entity scan for THIS plugin (plugin_token as in OverlayServiceAbi;
    // per plugin, OR-aggregated over plugins, cleared when the plugin is
    // disabled or unloaded). flags = PSDK_SCAN_* bits, unknown bits ignored,
    // 0 drops the request.
    //   PSDK_SCAN_INCLUDE_SLEEPING: the host's entity reader also reads the
    //     sleeping-entity map (published with is_sleeping = 1) and the awake
    //     map's decoration ids (>= 0x40000000); costs a fuller entity walk while
    //     any plugin holds it. Entities in the Useless state stay governed by
    //     OverlayServiceAbi::set_include_sleeping_entities.
    //   PSDK_SCAN_STASH_OBJECTS: the reader keeps the stash-object list for
    //     enumerate_stash_objects (implies PSDK_SCAN_INCLUDE_SLEEPING).
    // Optional append-only tail (after ui_find_elements): size-check before use.
    void (*set_entity_scan_flags)(void* plugin_token, uint32_t flags);

    // The current area's stash objects (StashObjectAbi), rank 2 objects first,
    // from one host publication. Returns the number visited (cb may be NULL to
    // count only); -1 while no plugin requests PSDK_SCAN_STASH_OBJECTS or the
    // list is not built yet (the first host tick after the request, not in
    // game, loading). Objects without a known position are left out. A
    // faulting cb ends the walk; the visits before it are counted. Optional
    // append-only tail (after set_entity_scan_flags): size-check before use.
    int32_t (*enumerate_stash_objects)(PsdkStashObjectVisitorFn cb, void* userdata);

    // Tabs of the OPEN stash panel of `domain` (PSDK_STASH_DOMAIN_*), in tab-list
    // order. Returns the number visited (cb may be NULL to count only); -1 when
    // that panel is not open (or not in game); -2 when this host does not
    // support the domain. A tab whose list entry is hidden (a collapsed tab
    // list) takes the rect of its visible button-strip twin when there is one;
    // tabs nobody can see report on_screen 0. list_toggle (may be NULL) is
    // always written: the control that opens a collapsed tab list, on_screen 1
    // only when the host can name it (index -1, is_active -1, name ""). A
    // faulting cb ends the walk; the visits before it are counted. Optional
    // append-only tail (after enumerate_stash_objects): size-check before use.
    int32_t (*enumerate_stash_tabs)(int32_t domain, PsdkStashTabVisitorFn cb, void* userdata,
                                    StashTabAbi* list_toggle);

    // 1 while host automation drives the game's input, else 0: the crafting
    // automation (it also suppresses plugin inventory scans meanwhile), memory-mode
    // trade and Manual Buy, the auto-stash trip / dump / refill, trade recovery and
    // the lobby auto-login. A plugin that drives input should hold still while it is 1.
    // Optional append-only tail (after enumerate_stash_tabs): size-check before use.
    int32_t (*get_host_automation_active)(void);

    // An informational window (InfoWindowDescAbi), from DrawUI only, render thread.
    // Returns 1 when a window began: draw its contents when out->visible, then call
    // info_window_end with the same token (also when not visible). Returns 0 when
    // nothing began (*io_open == 0, an invalid desc, outside DrawUI, or the window is
    // out of game and that layer is not up this frame): draw nothing, no end. While a
    // window is begun the plugin is bound to the context it draws in (out of game:
    // another ImGui context, through PluginSDK_BindImGui), so draw with plain ImGui
    // calls and never keep that context; info_window_end binds the plugin back. Push
    // window-level style before begin and pop it after end, never in between.
    // io_open may be NULL (no Close item); the host writes 0 to it at end when the
    // user closed the window. out may be NULL. Optional append-only tail (after
    // get_host_automation_active): size-check before use.
    int32_t (*info_window_begin)(void* plugin_token, const InfoWindowDescAbi* desc, uint8_t* io_open,
                                 InfoWindowFrameAbi* out);
    void (*info_window_end)(void* plugin_token);

    // Controller output for THIS plugin (plugin_token as in OverlayServiceAbi),
    // desktop 366+. The host presses buttons on the controller the GAME has selected
    // (XInput), added to what the player presses on it, as AutoPot and Hotkeys do;
    // no virtual controller is installed. A press reaches the game only while the
    // game is in controller mode and its own window is in front, and never while host
    // automation drives the game's input (a press held when it begins ends then). A
    // held button merges with the same button pressed by the player, AutoPot, Hotkeys
    // or another plugin: while it is held their presses of it make no new press.
    // Any thread; pulse and cancel can block their caller for up to a few hundred
    // milliseconds while the host hands the press to the game, so call them from a
    // worker thread, not DrawUI.
    //
    // gamepad_request_output: enable != 0 asks the host to attach controller output
    // (it attaches to the game only while some producer asks), 0 withdraws and releases
    // the buttons this plugin still holds. Ask while the feature that presses is on, not
    // around each press (the host attaches and detaches the game's controller each
    // time); the request is dropped when the plugin is disabled or unloaded. The first
    // request gives the plugin one of 16 output slots, its own until it is disabled or
    // unloaded (a withdrawal keeps it). Returns 1 when stored, 0 when plugin_token is not
    // an enabled plugin or no slot is free (retry later).
    int32_t (*gamepad_request_output)(void* plugin_token, int32_t enable);
    // gamepad_pulse: press `button` (PSDK_GAMEPAD_A .. PSDK_GAMEPAD_RT) for hold_ms,
    // clamped to 100-9950 ms; flags PSDK_GAMEPAD_WITH_LT holds the left trigger with
    // it. The press releases itself: nothing to undo. The same button can be pressed
    // again from hold + about 100 ms after it was admitted (a repeat cycle of at least
    // 200 ms); earlier the pulse answers REFUSED with status READY. These gaps are this
    // plugin's own. Returns PSDK_GAMEPAD_PULSE_*. ADMITTED means admitted, not that the
    // game has read it; REFUSED pressed nothing and is safe to retry.
    int32_t (*gamepad_pulse)(void* plugin_token, int32_t button, int32_t hold_ms, uint32_t flags);
    // gamepad_cancel: release every button this plugin's pulses still hold (never
    // another plugin's or the host's presses).
    void (*gamepad_cancel)(void* plugin_token);
    // gamepad_get_status: fills out (GamepadStatusAbi, up to its size_bytes; set
    // out->size_bytes first). Returns 1, or 0 when out is NULL or too small.
    // Optional append-only tail (after info_window_end): size-check before use.
    int32_t (*gamepad_get_status)(void* plugin_token, GamepadStatusAbi* out);

    // Optional append-only tail (after gamepad_get_status, desktop 371): size-check before use.
    // Languages, the host's plugin-kit texts, game-data revisions, prices by item identity
    // and game UI strings. Strings are UTF-8. Every out buffer that is not NULL and has room
    // for one byte comes back NUL-terminated, and a text that does not fit is cut on a
    // character boundary (never inside a UTF-8 character); where a call answers 0 for a
    // buffer that is too small, never use what the buffer holds. Any thread.
    //
    // get_ui_language: the program's UI language, a program code ("en", "pt_BR", "ru", "th",
    // "de", "fr", "es", "ja", "ko", "zh_TW"), into code, and into *revision (may be NULL) a
    // number that moves every time the host loads a language: reload your texts when it
    // moves. Returns the code's byte count, or 0 when code is NULL or too small (the
    // revision is still written).
    int32_t (*get_ui_language)(char* code, int32_t code_size, uint64_t* revision);
    // get_game_language: the game client's language (Settings -> General "Game language",
    // else detected from the game): its Languages.dat code ("en", "fr", "de", "pt-BR", "ru",
    // "th", "zh-TW", "zh-CN", "es", "ko-KR", "ja-JP") into code, its .csd block name
    // ("English", "Russian", "Simplified Chinese", ...; the language argument of
    // format_stat_description_lang) into csd_name, and into *revision (may be NULL) a number
    // that moves only when that language changes. Returns 1, or 0 when a buffer is NULL or
    // too small (the revision is still written).
    int32_t (*get_game_language)(char* code, int32_t code_size, char* csd_name, int32_t csd_size,
                                 uint64_t* revision);
    // get_host_text: the host's own text, in the UI language (English where that language has
    // none), for a key that starts with "plugin_kit_" (the shared labels of PluginUi.h).
    // Returns the byte count; 0 for any other key, an unknown key, or out NULL or too small.
    int32_t (*get_host_text)(const char* key, char* out, int32_t out_size);
    // get_game_data_revision: the generation of an installed game-data group
    // (PSDK_GAMEDATA_GROUP_*). It moves whenever the host installs new content for the
    // group: reload what you derived from it. 0 = no data this session, or an unknown group.
    uint64_t (*get_game_data_revision)(int32_t group);
    // lookup_price_by_item: the price of an item by its identity (rarity, unique name, base
    // item path), not by the localized name the game shows. item_entity is an item entity
    // address (an inventory item, or the entity of a WorldItem on the ground). Fills out
    // (zeroed first; may be NULL) and the English name the price was looked up by into
    // english_name. Returns 1 priced; 0 the item is known but has no price (english_name
    // filled); -1 the item could not be read (english_name "").
    int32_t (*lookup_price_by_item)(uintptr_t item_entity, PriceResultAbi* out, char* english_name,
                                    int32_t english_size);
    // get_game_string: the game's own UI text (ClientStrings) for client_string_id ("OK",
    // "ItemPopupCorrupted", ...) in the language of game_code (a Languages.dat code or alt
    // code; NULL or "" = the current game language), as the game shows it. Returns the byte
    // count (a text cut to fit when out is small), 0 when the id or language is unknown.
    int32_t (*get_game_string)(const char* client_string_id, const char* game_code, char* out,
                               int32_t out_size);

    // Optional append-only tail (after get_game_string, desktop 395): size-check before use.
    // One item's shop listing and the skills an item grants, read from the game on each call
    // (nothing is cached). item_entity is an item entity address: an inventory item's address
    // from a scan of the last second (the game replaces a listed item's entity whenever its
    // listing changes, so never keep one), or a WorldItem on the ground. Any thread.
    //
    // read_item_listing: the item's listing into out (ItemListingAbi; set out->size_bytes
    // first: the host fills at most that many bytes, writes the number it filled back into
    // size_bytes and leaves the bytes after them untouched) and its note into note (UTF-8,
    // NUL-terminated, cut on a character boundary to fit note_size; NULL or 0 asks for
    // out->note_bytes only). Returns 1 read (an item without a note too, without
    // PSDK_LISTING_HAS_NOTE); 0 out is NULL or its size_bytes does not cover flags; -1
    // unreadable (no item at the address, a value the host does not trust, a buffer it cannot
    // write); -2 the host cannot read game memory now (no game, or no game data for this game
    // build yet): ask again later. Use out and note only when the call returns 1.
    int32_t (*read_item_listing)(uintptr_t item_entity, ItemListingAbi* out, char* note, int32_t note_size);
    // enumerate_item_granted_skills: the skills the item grants (GrantedSkillAbi), in the
    // item's order. Returns the number visited (cb may be NULL to count; cb returns 0 to stop);
    // 0 when the item grants none; -1 unreadable; -2 as read_item_listing. A faulting cb ends
    // the walk; the visits before it are counted.
    int32_t (*enumerate_item_granted_skills)(uintptr_t item_entity, PsdkGrantedSkillVisitorFn cb,
                                             void* userdata);

    // Optional append-only tail (after enumerate_item_granted_skills, desktop 396): size-check
    // before use. The offers of the Well of Souls window, read from the game on each call
    // (nothing is cached). Any thread.
    //
    // enumerate_unveil_options: the offers the window shows after Reveal (UnveilOptionAbi; read
    // a field only when size_bytes holds it), in the game's option order. Returns the number
    // visited (cb may be NULL to count; cb returns 0 to stop); 0 when no offers are on screen (the
    // window closed, or not revealed yet); -1 unreadable (a value the host does not trust); -2 as
    // read_item_listing. A faulting cb ends the walk; the visits before it are counted.
    int32_t (*enumerate_unveil_options)(PsdkUnveilOptionVisitorFn cb, void* userdata);
} HostAbi;

/* ===========================================================================
 * Plugin info export (required since 2026-10-22; not part of HostAbi)
 * ===========================================================================
 *
 * Every plugin DLL exports
 *
 *     const PluginInfoAbi* PluginSDK_GetInfo(void);
 *
 * C++ plugins never write it by hand: POEFIXER_PLUGIN_INFO(...) in PluginSDK.h
 * emits it. The host calls it BEFORE CreatePlugin and refuses to load a DLL
 * that does not export it (a plugin built for an older POE2Fixer), whose block
 * is malformed, whose sdk_version differs from PLUGIN_SDK_VERSION, whose
 * imgui_version_num differs from the host's IMGUI_VERSION_NUM (plugins compile
 * their own copy of ImGui and draw into the host's context: a different
 * version corrupts it), or whose version / id string is invalid.
 *
 * The block and its strings are static data of the plugin and must stay valid
 * while the DLL is loaded. Append-only: a later PLUGIN_INFO_ABI_VERSION adds
 * fields at the END, and the host reads a field only when size_bytes covers it.
 */
#define PLUGIN_INFO_ABI_VERSION 1

typedef struct PluginInfoAbi {
    uint32_t    size_bytes;         /* sizeof(PluginInfoAbi) as the plugin was built */
    uint32_t    info_version;       /* PLUGIN_INFO_ABI_VERSION */
    int32_t     sdk_version;        /* PLUGIN_SDK_VERSION */
    int32_t     imgui_version_num;  /* IMGUI_VERSION_NUM the plugin compiled against */
    const char* id;                 /* = folder name = DLL base name, ASCII [A-Za-z0-9_] */
    const char* name;               /* display name, UTF-8 ("Farm Counter") */
    const char* version;            /* "X.Y.Z": X 1-3 digits, Y and Z exactly one digit 0-9 */
    const char* author;             /* UTF-8 */
    const char* description;        /* one short sentence, UTF-8, <= 200 bytes */
} PluginInfoAbi;

/* Export name: PluginSDK_GetInfo */
typedef const PluginInfoAbi* (*PluginGetInfoFunc)(void);

#ifdef __cplusplus
}
#endif

#endif
