#pragma once

#include <d3d11.h>
#include <wincodec.h>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <filesystem>
#include "../../../POEFixer/imgui/imgui.h"
#include "../../../POEFixer/plugin_sdk/PluginSDK.h"

#pragma comment(lib, "windowscodecs.lib")

namespace PathRadar {

    enum class MechanicCategory : uint8_t {
        Breach = 0,
        Ritual,
        Delirium,
        Expedition,
        Abyss,
        Azmeri,
        Shrine,
        Strongbox,
        Temple,
        Runestone,
        Sekhemas,
        TgtMarker,
        Count
    };

    struct AtlasIcon {
        std::string name;
        MechanicCategory category = MechanicCategory::Breach;
        int col = 0;
        int row = 0;
        float scale = 30.0f;
        bool show = true;
        bool showPath = false;
        ImU32 pathColor = IM_COL32(0, 255, 255, 220);
        ImVec2 uv0{ 0.0f, 0.0f };
        ImVec2 uv1{ 0.0f, 0.0f };
    };

    class IconAtlas {
    public:
        static constexpr float kCellSize = 64.0f;

        ~IconAtlas() { Release(); }

        void Release() {
            if (m_srv) {
                m_srv->Release();
                m_srv = nullptr;
            }
            m_texW = 0;
            m_texH = 0;
        }

        ID3D11ShaderResourceView* GetSRV() const { return m_srv; }
        bool IsLoaded() const { return m_srv != nullptr && m_texW > 0 && m_texH > 0; }

        bool LoadFromFile(ID3D11Device* device, const std::filesystem::path& pngPath) {
            Release();
            if (!device || !std::filesystem::exists(pngPath)) {
                return false;
            }

            CoInitializeEx(nullptr, COINIT_MULTITHREADED);

            IWICImagingFactory* factory = nullptr;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&factory))) || !factory) {
                return false;
            }

            IWICBitmapDecoder* decoder = nullptr;
            IWICBitmapFrameDecode* frame = nullptr;
            IWICFormatConverter* converter = nullptr;
            bool ok = false;

            if (SUCCEEDED(factory->CreateDecoderFromFilename(
                pngPath.wstring().c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnLoad, &decoder)) && decoder) {
                if (SUCCEEDED(decoder->GetFrame(0, &frame)) && frame) {
                    UINT w = 0, h = 0;
                    frame->GetSize(&w, &h);
                    if (w > 0 && h > 0 &&
                        SUCCEEDED(factory->CreateFormatConverter(&converter)) && converter &&
                        SUCCEEDED(converter->Initialize(
                            frame, GUID_WICPixelFormat32bppRGBA,
                            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {

                        std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
                        if (SUCCEEDED(converter->CopyPixels(
                            nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()))) {

                            D3D11_TEXTURE2D_DESC desc{};
                            desc.Width = w;
                            desc.Height = h;
                            desc.MipLevels = 1;
                            desc.ArraySize = 1;
                            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                            desc.SampleDesc.Count = 1;
                            desc.Usage = D3D11_USAGE_IMMUTABLE;
                            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

                            D3D11_SUBRESOURCE_DATA initData{};
                            initData.pSysMem = pixels.data();
                            initData.SysMemPitch = w * 4;

                            ID3D11Texture2D* tex = nullptr;
                            if (SUCCEEDED(device->CreateTexture2D(&desc, &initData, &tex)) && tex) {
                                D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
                                srvDesc.Format = desc.Format;
                                srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                                srvDesc.Texture2D.MipLevels = 1;
                                if (SUCCEEDED(device->CreateShaderResourceView(tex, &srvDesc, &m_srv)) && m_srv) {
                                    m_texW = static_cast<int>(w);
                                    m_texH = static_cast<int>(h);
                                    RecalculateUVs();
                                    ok = true;
                                }
                                tex->Release();
                            }
                        }
                    }
                }
            }

            if (converter) converter->Release();
            if (frame) frame->Release();
            if (decoder) decoder->Release();
            factory->Release();
            return ok;
        }


        void InitDefaults() {
            m_icons.clear();

            auto add = [&](const char* key, const char* name, MechanicCategory cat,
                int col, int row, float scale, bool show = true,
                bool showPath = false, ImU32 pathCol = IM_COL32(0, 255, 255, 220)) {
                    AtlasIcon ic;
                    ic.name = name;
                    ic.category = cat;
                    ic.col = col;
                    ic.row = row;
                    ic.scale = scale;
                    ic.show = show;
                    ic.showPath = showPath;
                    ic.pathColor = pathCol;
                    m_icons[key] = std::move(ic);
                };

            // Breach
            add("breach_init", "Breach", MechanicCategory::Breach, 8, 12, 50.0f, true, true, IM_COL32(204, 25, 128, 230));
            add("breach_chest", "Breach Chest", MechanicCategory::Breach, 6, 41, 30.0f, true, false);

            // Ritual
            add("ritual", "Ritual", MechanicCategory::Ritual, 8, 40, 50.0f, true, true, IM_COL32(113, 0, 255, 230));

            // Delirium
            add("deli_mire", "Loathsome Mire", MechanicCategory::Delirium, 8, 71, 40.0f, true, true, IM_COL32(180, 180, 200, 230));
            add("deli_boss", "Delirium Shard Boss", MechanicCategory::Delirium, 5, 73, 40.0f, true, true, IM_COL32(255, 153, 0, 230));
            add("deli_bomb", "Delirium Bomb", MechanicCategory::Delirium, 5, 0, 35.0f, true, false);
            add("deli_spawner", "Delirium Spawner", MechanicCategory::Delirium, 6, 71, 35.0f, true, false);

            // Expedition
            add("exp_chest", "Expedition Chest", MechanicCategory::Expedition, 5, 41, 30.0f, true, false);
            add("exp_marker", "Expedition Marker", MechanicCategory::Expedition, 1, 70, 30.0f, true, false);
            add("exp_splinter", "Expedition Splinter/Logbook", MechanicCategory::Expedition, 4, 40, 45.0f, true, false);
            add("exp_remnant", "Expedition Remnant", MechanicCategory::Expedition, 11, 40, 40.0f, true, false);

            // Abyss
            add("abyss_pit", "Abyss Pit", MechanicCategory::Abyss, 7, 63, 50.0f, true, true, IM_COL32(140, 255, 0, 230));
            add("abyss_crack", "Abyss Crack", MechanicCategory::Abyss, 5, 63, 40.0f, false, false, IM_COL32(140, 255, 0, 230));

            // Azmeri Spirits
            add("azmeri_wild", "Azmeri Wild Spirit", MechanicCategory::Azmeri, 2, 33, 40.0f, true, false);
            add("azmeri_vivid", "Azmeri Vivid Spirit", MechanicCategory::Azmeri, 1, 32, 40.0f, true, false);
            add("azmeri_primal", "Azmeri Primal Spirit", MechanicCategory::Azmeri, 4, 32, 40.0f, true, false);
            add("azmeri_sacred", "Azmeri Sacred Spirit", MechanicCategory::Azmeri, 6, 31, 40.0f, true, false);
            add("azmeri_abyss", "Azmeri Abyss Spirit", MechanicCategory::Azmeri, 3, 31, 40.0f, true, false);

            // Shrines & Strongboxes
            add("shrine", "Shrine", MechanicCategory::Shrine, 7, 0, 32.0f, true, false);
            add("sb_research", "Research Strongbox", MechanicCategory::Strongbox, 10, 38, 45.0f, true, false);
            add("sb_armourer", "Armourer Strongbox", MechanicCategory::Strongbox, 1, 39, 45.0f, true, false);
            add("sb_generic", "Strongbox", MechanicCategory::Strongbox, 8, 38, 30.0f, false, false);

            // Temple, Runestones, Sekhemas, TGT Markers
            add("vaal_ruins", "Vaal Ruins", MechanicCategory::Temple, 9, 2, 55.0f, true, true, IM_COL32(255, 153, 0, 230));
            add("runestone_enc", "Runestone Encounter", MechanicCategory::Runestone, 4, 71, 50.0f, true, true, IM_COL32(0, 145, 209, 230));
            add("runestones", "Runestones", MechanicCategory::Runestone, 13, 1, 50.0f, true, false);
            add("sekhemas_water", "Sacred Water", MechanicCategory::Sekhemas, 4, 15, 30.0f, true, false);
            add("boss_arena", "Boss Arena", MechanicCategory::TgtMarker, 6, 57, 45.0f, true, true, IM_COL32(255, 75, 75, 235));
            add("stairs", "Stairs", MechanicCategory::TgtMarker, 4, 1, 38.0f, true, true, IM_COL32(0, 220, 255, 220));

            add("essence", "Monolith", MechanicCategory::Shrine, 5, 48, 36.0f, true, false);

            //Мобы
            add("mon_normal", "Normal Monster", MechanicCategory::TgtMarker, 0, 14, 20.0f, true, false);
            add("mon_magic", "Magic Monster", MechanicCategory::TgtMarker, 6, 3, 22.0f, true, false);
            add("mon_rare", "Rare Monster", MechanicCategory::TgtMarker, 4, 57, 30.0f, true, false);



            RecalculateUVs();
        }

        const AtlasIcon* Find(const std::string& key) const {
            auto it = m_icons.find(key);
            return (it != m_icons.end()) ? &it->second : nullptr;
        }

        const AtlasIcon* ClassifyEntity(const PluginSDK::Entity& e) const {
            const std::wstring& p = e.Path;
            if (p.empty()) return nullptr;

            if (p.find(L"Brequel/BrequelInitiator") != std::wstring::npos) return Find("breach_init");
            if (p.find(L"Ritual/RitualRuneObject") != std::wstring::npos) return Find("ritual");
            if (p.find(L"DeliriumShardSeethingChyme") != std::wstring::npos) return Find("deli_mire");
            if (p.find(L"DeliriumShardBoss") != std::wstring::npos) return Find("deli_boss");
            if (e.EntityType == PluginSDK::EntityType::DeliriumBomb) return Find("deli_bomb");
            if (e.EntityType == PluginSDK::EntityType::DeliriumSpawner) return Find("deli_spawner");

            // Монолиты (эссенции и др.)
            if (p.find(L"MiscellaneousObjects/Monolith") != std::wstring::npos) {
                return Find("essence");
            }

            // Чекпоинт и силовое поле у входа к боссу на картах
            if (p.find(L"Checkpoints/Checkpoint_Endgame_Boss") != std::wstring::npos ||
                p.find(L"MiscellaneousObjects/BossForceFieldDoorVisuals") != std::wstring::npos) {
                return Find("boss_arena");
            }


            if (p.find(L"Expedition2/Expedition2Encounter") != std::wstring::npos) return Find("runestone_enc");
            if (p.find(L"Expedition/ExpeditionMarker") != std::wstring::npos ||
                p.find(L"Expedition/Objects/Expedition") != std::wstring::npos) {
                return Find("exp_marker");
            }
            if (p.find(L"Expedition/ExpeditionRelic") != std::wstring::npos) return Find("exp_remnant");
            if (e.EntityType == PluginSDK::EntityType::Chest) {
                if (p.find(L"Breach") != std::wstring::npos) return Find("breach_chest");
                if (p.find(L"Expedition") != std::wstring::npos) {
                    return (p.find(L"LeagueFaction") != std::wstring::npos) ? Find("exp_splinter") : Find("exp_chest");
                }
                if (p.find(L"ResearchStrongbox") != std::wstring::npos) return Find("sb_research");
                if (p.find(L"ArmourerStrongbox") != std::wstring::npos) return Find("sb_armourer");
                if (p.find(L"Strongbox") != std::wstring::npos) return Find("sb_generic");
            }

            if (p.find(L"AbyssFinalNodeBase") != std::wstring::npos) return Find("abyss_pit");
            if (p.find(L"AbyssCrack") != std::wstring::npos) return Find("abyss_crack");
            if (p.find(L"Sanctum/Objects/SanctumMote") != std::wstring::npos) return Find("sekhemas_water");

            if (e.EntityType == PluginSDK::EntityType::Shrine &&
                e.EntityState != PluginSDK::EntityState::Useless) {
                return Find("shrine");
            }

            if (p.find(L"TormentedSpirits/") != std::wstring::npos &&
                p.find(L"Proxy") == std::wstring::npos) {
                if (p.find(L"Ox") != std::wstring::npos || p.find(L"Boar") != std::wstring::npos || p.find(L"Bear") != std::wstring::npos) return Find("azmeri_wild");
                if (p.find(L"Cat") != std::wstring::npos || p.find(L"Wolf") != std::wstring::npos || p.find(L"Stag") != std::wstring::npos) return Find("azmeri_vivid");
                if (p.find(L"Owl") != std::wstring::npos || p.find(L"Serpent") != std::wstring::npos || p.find(L"Primate") != std::wstring::npos) return Find("azmeri_primal");
                if (p.find(L"Rabbit") != std::wstring::npos || p.find(L"Fox") != std::wstring::npos) return Find("azmeri_sacred");
                if (p.find(L"Abyss") != std::wstring::npos) return Find("azmeri_abyss");
                return Find("azmeri_wild");
            }

            return nullptr;
        }

        const AtlasIcon* ClassifySpecialTgt(const std::string& tgtPath) const {
            if (tgtPath.rfind("Metadata/Terrain/Leagues/Incursion/Tiles/Features/Waygates/WaygateDevice", 0) == 0 &&
                tgtPath.size() >= 6 && tgtPath.substr(tgtPath.size() - 6) == ":1-y:1") {
                return Find("vaal_ruins");
            }
            if (tgtPath.rfind("Metadata/Terrain/Leagues/Expedition/Tiles/CampaignRunes/", 0) == 0 &&
                tgtPath.size() >= 6 && tgtPath.substr(tgtPath.size() - 6) == ":1-y:1") {
                return Find("runestones");
            }
            return nullptr;
        }

    private:
        void RecalculateUVs() {
            if (m_texW <= 0 || m_texH <= 0) return;
            const float dimX = kCellSize / static_cast<float>(m_texW);
            const float dimY = kCellSize / static_cast<float>(m_texH);
            for (auto& [_, ic] : m_icons) {
                ic.uv0 = ImVec2(ic.col * dimX, ic.row * dimY);
                ic.uv1 = ImVec2((ic.col + 1) * dimX, (ic.row + 1) * dimY);
            }
        }

        ID3D11ShaderResourceView* m_srv = nullptr;
        int m_texW = 0;
        int m_texH = 0;
        std::unordered_map<std::string, AtlasIcon> m_icons;
    };

} // namespace PathRadar