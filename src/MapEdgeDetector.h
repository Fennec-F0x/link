#pragma once
#include <cstdint>
#include <cstddef>

namespace PathRadar {

class MapEdgeDetector {
public:
    MapEdgeDetector(const uint8_t* data, size_t sizeBytes, int bytesPerRow)
        : m_data(data)
        , m_sizeBytes(sizeBytes)
        , m_bytesPerRow(bytesPerRow)
        , m_totalRows(bytesPerRow > 0 ? static_cast<int>(sizeBytes / bytesPerRow) : 0) {}

    int TotalRows() const { return m_totalRows; }
    int Width() const { return m_bytesPerRow * 2; }

    bool IsInsideMapBoundary(int x, int y) const {
        return x >= 0 && x < Width() && y >= 0 && y < m_totalRows;
    }

    bool IsBorder(int x, int y) const {
        if (!m_data || m_bytesPerRow <= 0) return false;

        const int index = (y * m_bytesPerRow) + (x / 2);
        const int oneIfFirst = (x % 2 == 0) ? 1 : 0;
        const int zeroIfFirst = 1 - oneIfFirst;
        const int shiftSecond = zeroIfFirst * 4;

        const int currentTile = GetTileValueAt(index, shiftSecond);
        if (currentTile != 1 && currentTile != 0) {
            return false;
        }

        if (GetTileValueAt(index + m_bytesPerRow, shiftSecond) != 0) return true;
        if (GetTileValueAt(index - m_bytesPerRow, shiftSecond) != 0) return true;

        const int shiftFirst = oneIfFirst * 4;
        if (GetTileValueAt(index - oneIfFirst, shiftFirst) != 0) return true;
        if (GetTileValueAt(index + zeroIfFirst, shiftFirst) != 0) return true;

        return false;
    }

private:
    int GetTileValueAt(int index, int shiftAmount) const {
        if (index < 0 || static_cast<size_t>(index) >= m_sizeBytes) {
            return 0;
        }
        return (m_data[index] >> shiftAmount) & 0xF;
    }

    const uint8_t* m_data;
    size_t m_sizeBytes;
    int m_bytesPerRow;
    int m_totalRows;
};

} // namespace PathRadar
