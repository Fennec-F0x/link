#pragma once

#include <d3d11.h>
#include <cstdint>
#include <vector>
#include <algorithm>
#include "../../../POEFixer/plugin_sdk/PluginSDK.h"
#include "MapEdgeDetector.h"

namespace PathRadar {

class MapTexture {
public:
    ~MapTexture() { Release(); }

    void Release() {
        if (m_srv) {
            m_srv->Release();
            m_srv = nullptr;
        }
        m_width = 0;
        m_height = 0;
        m_lastWalkablePtr = nullptr;
    }

    ID3D11ShaderResourceView* GetSRV() const { return m_srv; }
    int Width() const { return m_width; }
    int Height() const { return m_height; }
    const uint8_t* LastWalkablePtr() const { return m_lastWalkablePtr; }

    bool Build(
        ID3D11Device* device,
        const PluginSDK::WalkableGridHandle& walkHandle,
        const PluginSDK::HeightGridHandle& heightHandle,
        float worldToGridConvertor,
        uint32_t borderColorRGBA) {
        if (!device || !walkHandle.Valid()) {
            Release();
            return false;
        }

        const int bytesPerRow = walkHandle.Width() / 2;
        MapEdgeDetector detector(walkHandle.Data(), walkHandle.SizeBytes(), bytesPerRow);
        const int imgW = detector.Width();
        const int imgH = detector.TotalRows();

        if (imgW <= 0 || imgH <= 0 || static_cast<int64_t>(imgW) * imgH > 100000000) {
            Release();
            return false;
        }

        std::vector<uint32_t> pixels(static_cast<size_t>(imgW) * static_cast<size_t>(imgH), 0);
        const float heightMul = (worldToGridConvertor > 0.0001f) ? (worldToGridConvertor * 2.0f) : 21.73914f;
        const bool hasHeight = heightHandle.Valid() && heightHandle.Data() != nullptr;
        const int hW = hasHeight ? heightHandle.Width() : 0;
        const int hH = hasHeight ? heightHandle.Height() : 0;
        const float* hData = hasHeight ? heightHandle.Data() : nullptr;

        for (int y = 0; y < imgH; ++y) {
            for (int x = 1; x < imgW - 1; ++x) {
                if (!detector.IsBorder(x, y)) {
                    continue;
                }

                int heightOffset = 0;
                if (hasHeight && x < hW && y < hH) {
                    heightOffset = static_cast<int>(hData[static_cast<size_t>(y) * hW + x] / heightMul);
                }

                const int imageX = x - heightOffset;
                const int imageY = y - heightOffset;
                if (detector.IsInsideMapBoundary(imageX, imageY)) {
                    pixels[static_cast<size_t>(imageY) * imgW + imageX] = borderColorRGBA;
                }
            }
        }

        Release();

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(imgW);
        desc.Height = static_cast<UINT>(imgH);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA initData{};
        initData.pSysMem = pixels.data();
        initData.SysMemPitch = static_cast<UINT>(imgW * sizeof(uint32_t));

        ID3D11Texture2D* tex = nullptr;
        if (FAILED(device->CreateTexture2D(&desc, &initData, &tex)) || !tex) {
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = desc.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        const HRESULT hr = device->CreateShaderResourceView(tex, &srvDesc, &m_srv);
        tex->Release();

        if (FAILED(hr) || !m_srv) {
            Release();
            return false;
        }

        m_width = imgW;
        m_height = imgH;
        m_lastWalkablePtr = walkHandle.Data();
        return true;
    }

private:
    ID3D11ShaderResourceView* m_srv = nullptr;
    int m_width = 0;
    int m_height = 0;
    const uint8_t* m_lastWalkablePtr = nullptr;
};

} // namespace PathRadar
