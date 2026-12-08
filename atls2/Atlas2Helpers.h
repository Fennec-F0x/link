#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Atlas2Types.h"
#include <cctype>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <d3d11.h>
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")

namespace Atlas2Plugin {

    inline std::string ToLowerAscii(const std::string& s) {
        std::string r = s;
        for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return r;
    }

    inline bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                return false;
        }
        return true;
    }

    inline bool ContainsIgnoreCase(const std::string& hay, const std::string& needle) {
        if (needle.empty()) return true;
        return ToLowerAscii(hay).find(ToLowerAscii(needle)) != std::string::npos;
    }

    inline ImU32 Vec4ToImU32(const ImVec4& c) {
        return ImGui::ColorConvertFloat4ToU32(c);
    }

    inline ImVec4 MostColorfulColor(const ImVec4& fg, const ImVec4& bg) {
        auto chroma = [](const ImVec4& c) {
            return (std::max)({ c.x, c.y, c.z }) - (std::min)({ c.x, c.y, c.z });
            };
        auto lum = [](const ImVec4& c) {
            return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
            };
        float cf = chroma(fg), cb = chroma(bg);
        if (std::abs(cf - cb) > 0.001f) return cb > cf ? bg : fg;
        return lum(bg) > lum(fg) ? bg : fg;
    }


    inline std::string NormalizeName(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        bool prevSpace = true;
        for (size_t i = 0; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == 0xC2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0xA0) {
                if (!prevSpace) { out.push_back(' '); prevSpace = true; }
                ++i;
                continue;
            }
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (!prevSpace) { out.push_back(' '); prevSpace = true; }
            }
            else {
                out.push_back(static_cast<char>(c));
                prevSpace = false;
            }
        }
        if (!out.empty() && out.back() == ' ') out.pop_back();
        return out;
    }

    struct TinyMt32 {
        static constexpr uint32_t MAT1 = 0x8f7011eeu;
        static constexpr uint32_t MAT2 = 0xfc78ff1fu;
        static constexpr uint32_t TMAT = 0x3793fdffu;

        static void NextState(uint32_t s[4]) {
            uint32_t x = (s[0] & 0x7fffffffu) ^ s[1] ^ s[2];
            uint32_t t = s[3] ^ (s[3] << 1);
            x = (x >> 1) ^ x ^ t;
            uint32_t mag = (x & 1) ? 0xffffffffu : 0u;
            uint32_t oldS1 = s[1], oldS2 = s[2];
            s[0] = oldS1;
            s[1] = (mag & MAT1) ^ oldS2;
            s[2] = (mag & MAT2) ^ (x << 10) ^ t;
            s[3] = x;
        }
        static void Seed(uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3, uint32_t s[4]) {
            s[0] = 0x40336052u; s[1] = 0xCFA3723Cu; s[2] = 0x3CAC5F71u; s[3] = 0x3793FDFFu;
            uint32_t w[4] = { w0, w1, w2, w3 };
            int r = 1;
            for (int i = 0; i < 4; i++) {
                int a = (r + 1) & 3, b = r & 3, c = (r + 3) & 3;
                uint32_t x = s[a] ^ s[c] ^ s[b];
                uint32_t h = ((x >> 27) ^ x) * 0x19660Du;
                s[a] += h;
                uint32_t h2 = h + w[i] + static_cast<uint32_t>(r);
                s[(r + 2) & 3] += h2; s[b] = h2; r = a;
            }
            for (int k = 0; k < 3; k++) {
                int a = (r + 1) & 3, b = r & 3, c = (r + 3) & 3;
                uint32_t x = s[a] ^ s[c] ^ s[b];
                uint32_t h = ((x >> 27) ^ x) * 0x19660Du;
                s[a] += h;
                uint32_t h2 = h + static_cast<uint32_t>(r);
                s[(r + 2) & 3] += h2; s[b] = h2; r = a;
            }
            for (int k = 0; k < 4; k++) {
                int a = (r + 1) & 3, b = r & 3, c = (r + 3) & 3;
                uint32_t x = s[c] + s[a] + s[b];
                x = ((x >> 27) ^ x) * 0x5D588B65u;
                uint32_t y = x - static_cast<uint32_t>(r);
                s[a] ^= x; s[(r + 2) & 3] ^= y; s[b] = y; r = a;
            }
            for (int k = 0; k < 8; k++) NextState(s);
        }
        static uint32_t Draw(uint32_t s[4]) {
            uint32_t oldS1 = s[1], oldS2 = s[2];
            uint32_t x = (s[0] & 0x7fffffffu) ^ s[1] ^ s[2];
            uint32_t t = s[3] ^ (s[3] << 1);
            x = (x >> 1) ^ x ^ t;
            uint32_t mag = (x & 1) ? 0xffffffffu : 0u;
            uint32_t newS2 = (mag & MAT2) ^ (x << 10) ^ t;
            s[0] = oldS1;
            s[1] = (mag & MAT1) ^ oldS2;
            s[2] = newS2;
            s[3] = x;
            uint32_t v = (newS2 >> 8) + oldS1;
            uint32_t magt = (v & 1) ? 0xffffffffu : 0u;
            return (magt & TMAT) ^ v ^ x;
        }

        static uint32_t RandBelow(uint32_t s[4], uint32_t n) {
            if (n <= 1) return 0;
            const uint32_t M = 0xffffffffu;
            while (true) {
                uint32_t r = Draw(s);
                if (M / n <= r / n && M % n != n - 1) continue;
                return r % n;
            }
        }
    };

    struct TextureEntry {
        ID3D11ShaderResourceView* Srv = nullptr;
        int Width = 0;
        int Height = 0;
    };

    class TextureCache {
    public:
        ~TextureCache() { Clear(); }

        void Clear() {
            for (auto& [k, v] : m_cache) {
                if (v.Srv) v.Srv->Release();
            }
            m_cache.clear();
        }

        bool GetOrLoad(ID3D11Device* device, const std::filesystem::path& filePath, TextureEntry& out) {
            std::string key = filePath.string();
            auto it = m_cache.find(key);
            if (it != m_cache.end()) {
                out = it->second;
                return out.Srv != nullptr;
            }
            TextureEntry entry{};
            if (device && std::filesystem::exists(filePath)) {
                LoadPngToSrv(device, filePath, entry);
            }
            m_cache[key] = entry;
            out = entry;
            return out.Srv != nullptr;
        }

    private:
        std::unordered_map<std::string, TextureEntry> m_cache;

        static bool LoadPngToSrv(ID3D11Device* device, const std::filesystem::path& path, TextureEntry& out) {
            IWICImagingFactory* factory = nullptr;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
                return false;

            IWICBitmapDecoder* decoder = nullptr;
            IWICBitmapFrameDecode* frame = nullptr;
            IWICFormatConverter* converter = nullptr;
            bool ok = false;

            if (SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
                SUCCEEDED(decoder->GetFrame(0, &frame)) &&
                SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
                SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {

                UINT w = 0, h = 0;
                frame->GetSize(&w, &h);
                if (w > 0 && h > 0) {
                    std::vector<uint8_t> pixels(w * h * 4);
                    if (SUCCEEDED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()))) {
                        ok = CreateSrvFromRgba(device, pixels.data(), w, h, out);
                    }
                }
            }
            if (converter) converter->Release();
            if (frame) frame->Release();
            if (decoder) decoder->Release();
            factory->Release();
            return ok;
        }

        static bool CreateSrvFromRgba(ID3D11Device* device, const uint8_t* rgba, UINT w, UINT h, TextureEntry& out) {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = w; desc.Height = h; desc.MipLevels = 1; desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA initData{ rgba, w * 4, 0 };
            ID3D11Texture2D* tex = nullptr;
            if (FAILED(device->CreateTexture2D(&desc, &initData, &tex))) return false;

            D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
            srvDesc.Format = desc.Format;
            srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            srvDesc.Texture2D.MipLevels = 1;

            HRESULT hr = device->CreateShaderResourceView(tex, &srvDesc, &out.Srv);
            tex->Release();
            if (FAILED(hr)) return false;
            out.Width = static_cast<int>(w);
            out.Height = static_cast<int>(h);
            return true;
        }
    };

    struct JsonVal {
        enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
        bool b = false;
        double n = 0.0;
        std::string s;
        std::vector<JsonVal> a;
        std::vector<std::pair<std::string, JsonVal>> o;

        const JsonVal* Get(const std::string& key) const {
            if (type != Obj) return nullptr;
            for (const auto& kv : o) if (kv.first == key) return &kv.second;
            return nullptr;
        }
        std::string StrOr(const std::string& key, const std::string& def = "") const {
            auto v = Get(key); return (v && v->type == Str) ? v->s : def;
        }
        int IntOr(const std::string& key, int def = 0) const {
            auto v = Get(key); return (v && v->type == Num) ? static_cast<int>(v->n) : def;
        }
        double NumOr(const std::string& key, double def = 0.0) const {
            auto v = Get(key); return (v && v->type == Num) ? v->n : def;
        }
        bool BoolOr(const std::string& key, bool def = false) const {
            auto v = Get(key); return (v && v->type == Bool) ? v->b : def;
        }
    };

    class MiniJson {
    public:
        static JsonVal Parse(const std::string& text) {
            MiniJson p(text);
            p.SkipWs();
            return p.ParseVal();
        }

    private:
        const std::string& m_s;
        size_t m_i = 0;
        explicit MiniJson(const std::string& s) : m_s(s) {}

        void SkipWs() {
            while (m_i < m_s.size() && (m_s[m_i] == ' ' || m_s[m_i] == '\t' || m_s[m_i] == '\r' || m_s[m_i] == '\n'))
                ++m_i;
        }

        std::string ParseStr() {
            std::string r;
            if (m_i >= m_s.size() || m_s[m_i] != '"') return r;
            ++m_i;
            while (m_i < m_s.size()) {
                char c = m_s[m_i++];
                if (c == '"') break;
                if (c == '\\' && m_i < m_s.size()) {
                    char e = m_s[m_i++];
                    if (e == 'n') r.push_back('\n');
                    else if (e == 'r') r.push_back('\r');
                    else if (e == 't') r.push_back('\t');
                    else r.push_back(e);
                }
                else {
                    r.push_back(c);
                }
            }
            return r;
        }
        JsonVal ParseVal() {
            SkipWs();
            if (m_i >= m_s.size()) return {};
            char c = m_s[m_i];
            if (c == '"') { JsonVal v; v.type = JsonVal::Str; v.s = ParseStr(); return v; }
            if (c == '{') {
                ++m_i; JsonVal v; v.type = JsonVal::Obj; SkipWs();
                while (m_i < m_s.size() && m_s[m_i] != '}') {
                    std::string k = ParseStr(); SkipWs();
                    if (m_i < m_s.size() && m_s[m_i] == ':') ++m_i;
                    v.o.emplace_back(std::move(k), ParseVal()); SkipWs();
                    if (m_i < m_s.size() && m_s[m_i] == ',') ++m_i;
                    SkipWs();
                }
                if (m_i < m_s.size()) ++m_i;
                return v;
            }
            if (c == '[') {
                ++m_i; JsonVal v; v.type = JsonVal::Arr; SkipWs();
                while (m_i < m_s.size() && m_s[m_i] != ']') {
                    v.a.push_back(ParseVal()); SkipWs();
                    if (m_i < m_s.size() && m_s[m_i] == ',') ++m_i;
                    SkipWs();
                }
                if (m_i < m_s.size()) ++m_i;
                return v;
            }
            if (c == 't' && m_s.compare(m_i, 4, "true") == 0) { m_i += 4; JsonVal v; v.type = JsonVal::Bool; v.b = true; return v; }
            if (c == 'f' && m_s.compare(m_i, 5, "false") == 0) { m_i += 5; JsonVal v; v.type = JsonVal::Bool; v.b = false; return v; }
            if (c == 'n' && m_s.compare(m_i, 4, "null") == 0) { m_i += 4; return {}; }
            size_t start = m_i;
            while (m_i < m_s.size() && (std::isdigit(static_cast<unsigned char>(m_s[m_i])) || m_s[m_i] == '-' || m_s[m_i] == '+' || m_s[m_i] == '.' || m_s[m_i] == 'e' || m_s[m_i] == 'E'))
                ++m_i;
            if (m_i > start) {
                JsonVal v; v.type = JsonVal::Num;
                v.n = std::strtod(m_s.substr(start, m_i - start).c_str(), nullptr);
                return v;
            }
            return {};
        }
    };

    inline ImVec4 ParseJsonColor(const JsonVal* arr, const ImVec4& def) {
        if (!arr || arr->type != JsonVal::Arr || arr->a.size() < 4) return def;
        return ImVec4{
            static_cast<float>(arr->a[0].n),
            static_cast<float>(arr->a[1].n),
            static_cast<float>(arr->a[2].n),
            static_cast<float>(arr->a[3].n)
        };
    }

    inline std::string ReadTextFileUtf8(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) return {};
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

} // namespace Atlas2Plugin
