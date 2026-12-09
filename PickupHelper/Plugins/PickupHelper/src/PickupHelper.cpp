#define NOMINMAX
#include <windows.h>
#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "plugin_sdk/PluginSDK.h"
#include "imgui/imgui.h"
#include "plugin_sdk/PluginUi.h"
#include "plugin_sdk/PluginInfoWindow.h"

#include "ItemClassifier.h"
#include "PickupHelperSettings.h"

using namespace PickupHelper;

struct HoveredItem {
    bool Valid = false;
    uint64_t Key = 0;
    std::string InternalName;
    std::string DisplayName;
    std::string Path;
    std::string Category;
    int Rarity = 0;
    int Distance = 0;
};


class PickupHelperPlugin : public PluginSDK::Plugin {
    PickupHelperSettings m_settings;
    uint64_t m_lastClickMs = 0;
    uint64_t m_lastClickedKey = 0;
    uint64_t m_pendingClickKey = 0;
    uint64_t m_pendingClickAtMs = 0;
    uint64_t m_lastAddKeyMs = 0;
    uintptr_t m_cachedUiRoot = 0;
    uintptr_t m_cachedLabelsRoot = 0;
    uint64_t m_lastScanMs = 0;
    bool m_cachedHaveItem = false;
    HoveredItem m_cachedItem{};


    static void LeftClick() {
        INPUT in[2]{};
        in[0].type = INPUT_MOUSE;
        in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        in[1].type = INPUT_MOUSE;
        in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(2, in, sizeof(INPUT));
    }

    static bool IsVkDown(int vk) {
        return vk > 0 && (GetAsyncKeyState(vk) & 0x8000) != 0;
    }


    int NextRandomDelayMs() const {
        int lo = std::max(0, m_settings.MinPickupDelayMs);
        int hi = std::max(lo, m_settings.MaxPickupDelayMs);
        if (lo == hi) return lo;
        static thread_local std::mt19937 rng{ std::random_device{}() };
        return std::uniform_int_distribution<int>(lo, hi)(rng);
    }

    bool ShouldPickup(const HoveredItem& item, std::string* reason = nullptr) const {
        if (!item.InternalName.empty() && m_settings.Whitelist.contains(item.InternalName)) {
            if (reason) *reason = "whitelist";
            return true;
        }
        if (!item.Category.empty() && m_settings.EnabledCategories.contains(item.Category)) {
            if (reason) *reason = "category:" + item.Category;
            return true;
        }
        bool rarOk = (item.Rarity == 0 && m_settings.PickupNormal) ||
            (item.Rarity == 1 && m_settings.PickupMagic) ||
            (item.Rarity == 2 && m_settings.PickupRare) ||
            (item.Rarity == 3 && m_settings.PickupUnique);
        if (rarOk) {
            if (reason) *reason = "rarity:" + std::to_string(item.Rarity);
            return true;
        }
        return false;
    }

    struct UiLabelHit {
        bool Found = false;
        std::string Text;
        float X = 0.f, Y = 0.f, W = 0.f, H = 0.f;
    };

    UiLabelHit FindUiLabelUnderCursor(float mx, float my) {
        UiLabelHit best{};
        uintptr_t root = ctx()->Ui.GetGameUiRoot();
        if (!root) { m_cachedUiRoot = m_cachedLabelsRoot = 0; return best; }
        if (root != m_cachedUiRoot) {
            m_cachedUiRoot = root;
            m_cachedLabelsRoot = ctx()->Ui.FindPanelByStringId(root, "items_on_ground_label_root");
        }

        std::vector<uintptr_t> stack = { m_cachedLabelsRoot ? m_cachedLabelsRoot : root };
        std::vector<uintptr_t> visible;
        visible.reserve(256);
        int visited = 0;
        while (!stack.empty() && visited < 2500) {
            uintptr_t cur = stack.back();
            stack.pop_back();
            visited++;
            if (!ctx()->Ui.IsVisible(cur)) continue;
            visible.push_back(cur);
            for (uintptr_t ch : ctx()->Ui.GetChildren(cur)) stack.push_back(ch);
        }
        if (visible.empty()) return best;
        std::vector<PsdkScreenRectAbi> rects(visible.size());
        const HostAbi* raw = ctx()->Raw();
        if (raw && raw->size_bytes >= offsetof(HostAbi, compute_screen_rects) + sizeof(raw->compute_screen_rects) && raw->compute_screen_rects) {
            raw->compute_screen_rects(visible.data(), static_cast<int32_t>(visible.size()), rects.data());
        }
        else {
            for (size_t i = 0; i < visible.size(); ++i)
                rects[i].ok = ctx()->Ui.ComputeScreenRect(visible[i], rects[i].x, rects[i].y, rects[i].w, rects[i].h) ? 1 : 0;
        }
        for (size_t i = 0; i < visible.size(); ++i) {
            const auto& r = rects[i];
            if (!r.ok || mx < r.x || mx > r.x + r.w || my < r.y || my > r.y + r.h || r.w <= 10.f || r.h <= 10.f || r.w >= 800.f || r.h >= 120.f) continue;
            std::string txt = ctx()->Ui.GetText(visible[i]);
            if (!txt.empty()) best = { true, std::move(txt), r.x, r.y, r.w, r.h };
        }
        return best;
    }



        std::vector<uintptr_t> stack = { m_cachedLabelsRoot ? m_cachedLabelsRoot : root };
        int visited = 0;
        while (!stack.empty() && visited < 2500) {
            uintptr_t cur = stack.back();
            stack.pop_back();
            visited++;
            if (!ctx()->Ui.IsVisible(cur)) continue;

            float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
            if (ctx()->Ui.ComputeScreenRect(cur, x, y, w, h) &&
                mx >= x && mx <= x + w && my >= y && my <= y + h && w > 10.f && h > 10.f && w < 800.f && h < 120.f) {
                std::string txt = ctx()->Ui.GetText(cur);
                if (!txt.empty()) best = { true, txt, "", x, y, w, h };
            }
            for (uintptr_t ch : ctx()->Ui.GetChildren(cur)) stack.push_back(ch);
        }
        return best;
    }




    bool TryReadHoveredItem(const PluginSDK::Snapshot& snap, HoveredItem& out) {
        out = {};
        bool hasGroundItems = false;
        float bestDist = 1e9f;
        for (const auto& e : snap.Entities) {
            if (e.EntityType != PluginSDK::EntityType::Item) continue;
            float dist = std::hypot(
                static_cast<float>(e.GridPositionX - snap.Player.GridPositionX),
                static_cast<float>(e.GridPositionY - snap.Player.GridPositionY));
            if (dist >= bestDist) continue;
            if (!m_settings.ShowDebugWindow && m_settings.MaxPickupDistance > 0 &&
                dist > static_cast<float>(m_settings.MaxPickupDistance)) continue;
            std::string baseName = ctx()->Inventory.ReadItemBaseTypeName(e.Address);
            std::string uniqName = ctx()->Inventory.ReadItemUniqueName(e.Address);
            if (baseName != cleanName && uniqName != cleanName &&
                cleanName.find(baseName) == std::string::npos) continue;

            bestDist = dist;
            out.Valid = true;
            out.Key = e.Id ? e.Id : e.Address;
            out.Path = ctx()->Inventory.ReadItemPath(e.Address);
            out.Category = ItemClassifier::CategoryOf(out.Path);
            out.DisplayName = !uniqName.empty() ? uniqName : baseName;
            out.InternalName = out.DisplayName;
            out.Rarity = ctx()->Inventory.ReadItemRarity(e.Address);
            out.Distance = static_cast<int>(dist);
        }
        return out.Valid;
    }

        if (!hasGroundItems) return false;
        POINT pt{};
        HWND hwnd = ctx()->Game.GetGameWindow();
        if (!hwnd || !GetCursorPos(&pt) || !ScreenToClient(hwnd, &pt)) return false;

        auto hit = FindUiLabelUnderCursor(static_cast<float>(pt.x), static_cast<float>(pt.y));
        if (!hit.Found) return false;

        if (m_settings.ShowDebugWindow) {
            ImGui::GetBackgroundDrawList()->AddRect(
                ImVec2(hit.X, hit.Y), ImVec2(hit.X + hit.W, hit.Y + hit.H), IM_COL32(0, 255, 0, 220), 0.f, 0, 2.f);
        }

        std::string cleanName = hit.Text;
        auto xPos = cleanName.find("x ");
        if (xPos != std::string::npos && xPos > 0 && xPos <= 4) {
            cleanName = cleanName.substr(xPos + 2);
        }
        float bestDist = 1e9f;
        for (const auto& e : snap.Entities) {
            if (e.EntityType != PluginSDK::EntityType::Item) continue;
            std::string baseName = ctx()->Inventory.ReadItemBaseTypeName(e.Address);
            std::string uniqName = ctx()->Inventory.ReadItemUniqueName(e.Address);
            if (baseName != cleanName && uniqName != cleanName &&
                cleanName.find(baseName) == std::string::npos) continue;

            float dist = std::hypot(
                static_cast<float>(e.GridPositionX - snap.Player.GridPositionX),
                static_cast<float>(e.GridPositionY - snap.Player.GridPositionY));
            if (dist >= bestDist) continue;

            bestDist = dist;
            out.Valid = true;
            out.Key = e.Id ? e.Id : e.Address;
            out.Path = ctx()->Inventory.ReadItemPath(e.Address);
            out.Category = ItemClassifier::CategoryOf(out.Path);
            out.DisplayName = !uniqName.empty() ? uniqName : baseName;
            out.InternalName = out.DisplayName;
            out.Rarity = ctx()->Inventory.ReadItemRarity(e.Address);
            out.Distance = static_cast<int>(dist);
        }
        return out.Valid;
    }





    bool ShouldScanNow(bool addKeyDown) const {
        // Проверка окна, клавиш Alt, меню и открытого инвентаря / тайника
        if (GetForegroundWindow() != ctx()->Game.GetGameWindow()) return false;
        if ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) return false;
        if (ctx()->Game.IsMenuVisible() || ctx()->Game.IsHostAutomationActive()) return false;
        if (m_settings.BlockWhenLargePanelOpen) {
            auto inv = ctx()->Ui.FindPanelByStringId(ctx()->Ui.GetGameUiRoot(), "Inventory");
            if (inv && ctx()->Ui.IsVisible(inv)) return false;
            if (ctx()->Game.EnumerateStashTabs(PluginSDK::StashDomain::Own).IsOpen()) return false;
        }
        if (m_settings.ShowDebugWindow || addKeyDown) return true;
        return !m_settings.RequireHoldKey || IsVkDown(m_settings.PickupHoldKey);
    }

    bool CanAttemptPickup(bool haveItem, const HoveredItem& item) const {
        if (!haveItem) return false;
        if (m_settings.RequireHoldKey && !IsVkDown(m_settings.PickupHoldKey)) return false;
        if (m_settings.MaxPickupDistance > 0 && item.Distance > m_settings.MaxPickupDistance) return false;
        return ShouldPickup(item);
    }



    void DrawDebugWindow(bool haveItem, const HoveredItem& info) {
        PluginSDK::InfoWindowOptions opt;
        opt.id = "debug";
        opt.title = "PickupHelper Debug";
        opt.defaultPos = ImVec2(60.f, 200.f);
        opt.defaultSize = ImVec2(380.f, 220.f);
        PluginSDK::InfoWindow win(ctx()->Overlay, opt, &m_settings.ShowDebugWindow);
        if (!win) return;
        void DrawDebugWindow(bool haveItem, const HoveredItem & info) {
            PluginSDK::InfoWindowOptions opt;
            opt.id = "debug";
            opt.title = "PickupHelper Debug";
            opt.defaultPos = ImVec2(60.f, 200.f);
            opt.defaultSize = ImVec2(380.f, 220.f);
            PluginSDK::InfoWindow win(ctx()->Overlay, opt, &m_settings.ShowDebugWindow);
            if (!win) return;



    public:
        const char* GetName() const override { return "PickupHelper"; }

        void OnEnable(bool) override {
            if (ctx()->ImGuiContext)
                ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
            m_settings.Load(DirectoryPath());
        }

        void SaveSettings() override {
            m_settings.Save(DirectoryPath());
        }

        void DrawUI() override {
            if (!HostCompatible() || !ctx()->Game.IsInGame()) return;
            if (ctx()->Game.IsTownOrHideout()) return;
            if (ctx()->ImGuiContext)
                ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));

            uint64_t now = GetTickCount64();
            bool addKeyDown = IsVkDown(m_settings.AddHoveredKey);
            if (!ShouldScanNow(addKeyDown)) {
                m_pendingClickKey = 0;
                m_cachedHaveItem = false;
                return;
            }

            int hz = std::clamp(m_settings.ScansPerSecond, 1, 144);
            uint64_t scanIntervalMs = 1000ULL / static_cast<uint64_t>(hz);
            if (now - m_lastScanMs >= scanIntervalMs) {
                auto snap = ctx()->Game.GetSnapshot(PluginSDK::EntityType::Item);
                m_cachedHaveItem = TryReadHoveredItem(snap, m_cachedItem);
                m_lastScanMs = now;
            }

            bool haveItem = m_cachedHaveItem;
            HoveredItem& info = m_cachedItem;
            if (haveItem && !info.Category.empty()) m_settings.KnownCategories.insert(info.Category);

            if (haveItem && !info.InternalName.empty() && addKeyDown && now - m_lastAddKeyMs > 250) {
                m_settings.Whitelist[info.InternalName] = info.DisplayName;
                m_lastAddKeyMs = now;
            }
            if (m_settings.ShowDebugWindow) DrawDebugWindow(haveItem, info);

            if (!CanAttemptPickup(haveItem, info)) {
                m_pendingClickKey = 0;
                return;
            }
            if (m_pendingClickKey != info.Key) {
                m_pendingClickKey = info.Key;
                m_pendingClickAtMs = now + NextRandomDelayMs();
                return;
            }
            if (now < m_pendingClickAtMs || now - m_lastClickMs < static_cast<uint64_t>(m_settings.ClickCooldownMs))
                return;

            if (info.Key == m_lastClickedKey && now - m_lastClickMs < static_cast<uint64_t>(m_settings.SameItemCooldownMs)) {
                m_pendingClickKey = 0;
                return;
            }
            LeftClick();
            m_lastClickMs = now;
            m_lastClickedKey = info.Key;
            m_pendingClickKey = 0;
        }


        void DrawSettings() override {
            if (ctx()->ImGuiContext)
                ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));

            using namespace PluginUi;
            ImGui::BeginChild("##PHScroll", ImVec2(0, 0), false);
            BeginCard("##general");
            Heading(nullptr, "General");
            Check("Require holding key to pick up", "PHReqHold", &m_settings.RequireHoldKey,
                "When on, items are clicked only while the pickup key is held.");
            Check("Show debug window", "PHDbg", &m_settings.ShowDebugWindow);

            const LabelColumn col({
    "Pickup key (hold)", "Add hovered item key",
    "Max pickup distance", "Min pickup delay (ms)",
    "Max pickup delay (ms)", "Click cooldown (ms)",
    "Same-item cooldown (ms)"
                });
            col.Row("Pickup key (hold)");
            HotkeyCapture("##PHPickupKey", &m_settings.PickupHoldKey, "Key to hold for auto-clicking.");
            col.Row("Add hovered item key");
            HotkeyCapture("##PHAddKey", &m_settings.AddHoveredKey, "Adds hovered item to whitelist.");

            Check("Block while inventory is open", "PHBlockPanel", &m_settings.BlockWhenLargePanelOpen);
            SliderIntRow(col, "Max pickup distance", "PHMaxDist", &m_settings.MaxPickupDistance, 0, 300);
            SliderIntRow(col, "Scans per second", "PHScanHz", &m_settings.ScansPerSecond, 5, 144);
            SliderIntRow(col, "Min pickup delay (ms)", "PHMinDelay", &m_settings.MinPickupDelayMs, 0, 500);
            SliderIntRow(col, "Max pickup delay (ms)", "PHMaxDelay", &m_settings.MaxPickupDelayMs, 0, 500);
            SliderIntRow(col, "Click cooldown (ms)", "PHCd", &m_settings.ClickCooldownMs, 20, 500);
            SliderIntRow(col, "Same-item cooldown (ms)", "PHSameCd", &m_settings.SameItemCooldownMs, 100, 2000);


            ImGui::Spacing();
            BeginCard("##filters");
            Heading(nullptr, "Rarity");
            Check("Normal", "PHRarN", &m_settings.PickupNormal);
            ImGui::SameLine();
            Check("Magic", "PHRarM", &m_settings.PickupMagic);
            ImGui::SameLine();
            Check("Rare", "PHRarR", &m_settings.PickupRare);
            ImGui::SameLine();
            Check("Unique", "PHRarU", &m_settings.PickupUnique);

            ImGui::Spacing();
            Heading(nullptr, "Categories");
            std::set<std::string, CaseInsensitiveLess> allCats(
                ItemClassifier::CuratedCategories.begin(), ItemClassifier::CuratedCategories.end());
            allCats.insert(m_settings.KnownCategories.begin(), m_settings.KnownCategories.end());
            for (const auto& cat : allCats) {
                bool en = m_settings.EnabledCategories.contains(cat);
                if (ImGui::Checkbox((cat + "###cat_" + cat).c_str(), &en)) {
                    if (en) m_settings.EnabledCategories.insert(cat);
                    else m_settings.EnabledCategories.erase(cat);
                }
            }
            EndCard();

            ImGui::Spacing();
            BeginCard("##whitelist");
            Heading(nullptr, "Whitelist");
            ImGui::TextDisabled("%zu item(s). Hover an item and press the add key.", m_settings.Whitelist.size());
            std::string toRemove;
            for (const auto& [k, v] : m_settings.Whitelist) {
                if (ImGui::SmallButton(("X###del_" + k).c_str())) toRemove = k;
                ImGui::SameLine();
                ImGui::Text("%s", v.c_str());
            }
            if (!toRemove.empty()) m_settings.Whitelist.erase(toRemove);
            EndCard();
            ImGui::EndChild();
        }
};

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() {
    return new PickupHelperPlugin();
}

extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* p) {
    delete p;
}

POEFIXER_PLUGIN_INFO(
    "PickupHelper",
    "Pickup Helper",
    "1.0.0",
    "Ported",
    "Clicks hovered ground items matching configured categories, rarity, or whitelist."
)
