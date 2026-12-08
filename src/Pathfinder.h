#pragma once

#include <cmath>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <queue>
#include <unordered_set>
#include <vector>
#include <algorithm>

namespace PathRadar {

struct GridPos {
    float x = 0.0f;
    float y = 0.0f;
};

using DoorOverrideSet = std::unordered_set<uint64_t>;

inline uint64_t PackGridKey(int x, int y) {
    return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) |
           static_cast<uint32_t>(y);
}

inline void MarkDoorArea(DoorOverrideSet& overrides, int gx, int gy, int radius = 2) {
    for (int dx = -radius; dx <= radius; ++dx) {
        for (int dy = -radius; dy <= radius; ++dy) {
            overrides.insert(PackGridKey(gx + dx, gy + dy));
        }
    }
}

struct WalkGridView {
    const uint8_t* data = nullptr;
    size_t sizeBytes = 0;
    int width = 0;
    int height = 0;
    int bytesPerRow = 0;

    bool IsValid() const {
        return data != nullptr && width > 0 && height > 0 && bytesPerRow > 0;
    }

    bool IsWalkable(int x, int y, const DoorOverrideSet* doorOverrides = nullptr) const {
        if (x < 0 || x >= width || y < 0 || y >= height) {
            return false;
        }
        if (doorOverrides && !doorOverrides->empty() &&
            doorOverrides->find(PackGridKey(x, y)) != doorOverrides->end()) {
            return true;
        }
        const size_t byteIndex = static_cast<size_t>(y) * bytesPerRow + (x / 2);
        if (byteIndex >= sizeBytes) {
            return false;
        }
        const int shift = ((x & 1) == 0) ? 0 : 4;
        return ((data[byteIndex] >> shift) & 0xF) != 0;
    }
};

class Pathfinder {
public:
    static constexpr int DefaultMaxIterations = 1000000;
    static constexpr float DefaultMaxDistance = 2500.0f;

    static bool CheckLineClear(
        const WalkGridView& grid,
        int x0, int y0,
        int x1, int y1,
        const DoorOverrideSet* doorOverrides = nullptr) {
        const int dx = std::abs(x1 - x0);
        const int dy = std::abs(y1 - y0);
        const int sx = (x0 < x1) ? 1 : -1;
        const int sy = (y0 < y1) ? 1 : -1;
        int err = dx - dy;

        int x = x0;
        int y = y0;

        while (true) {
            if (!grid.IsWalkable(x, y, doorOverrides)) {
                return false;
            }
            if (x == x1 && y == y1) {
                break;
            }
            const int e2 = err * 2;
            if (e2 > -dy) {
                err -= dy;
                x += sx;
            }
            if (e2 < dx) {
                err += dx;
                y += sy;
            }
        }
        return true;
    }

    static bool CheckLineClear(
        const WalkGridView& grid,
        GridPos start,
        GridPos end,
        const DoorOverrideSet* doorOverrides = nullptr) {
        return CheckLineClear(
            grid,
            static_cast<int>(std::lround(start.x)),
            static_cast<int>(std::lround(start.y)),
            static_cast<int>(std::lround(end.x)),
            static_cast<int>(std::lround(end.y)),
            doorOverrides);
    }

    static std::vector<GridPos> FindPath(
        const WalkGridView& grid,
        GridPos start,
        GridPos end,
        const DoorOverrideSet* doorOverrides = nullptr,
        int maxIterations = DefaultMaxIterations) {
        if (!grid.IsValid()) {
            return {};
        }

        int startX = static_cast<int>(std::lround(start.x));
        int startY = static_cast<int>(std::lround(start.y));
        int endX = static_cast<int>(std::lround(end.x));
        int endY = static_cast<int>(std::lround(end.y));

        if (!grid.IsWalkable(startX, startY, doorOverrides)) {
            if (!TryFindNearestWalkable(grid, startX, startY, doorOverrides, startX, startY)) {
                return {};
            }
        }

        const float straightDist = std::hypot(
            static_cast<float>(endX - startX),
            static_cast<float>(endY - startY));
        if (straightDist > DefaultMaxDistance) {
            return {};
        }

        if (!grid.IsWalkable(endX, endY, doorOverrides)) {
            if (!TryFindNearestWalkable(grid, endX, endY, doorOverrides, endX, endY)) {
                return {};
            }
        }

        if (startX == endX && startY == endY) {
            return { GridPos{ static_cast<float>(startX), static_cast<float>(startY) } };
        }

        const int w = grid.width;
        const int h = grid.height;
        const size_t totalCells = static_cast<size_t>(w) * static_cast<size_t>(h);

        constexpr float kInf = std::numeric_limits<float>::infinity();
        std::vector<float> gScore(totalCells, kInf);
        std::vector<int32_t> cameFrom(totalCells, -1);

        struct Node {
            int32_t idx;
            float f;
            bool operator>(const Node& other) const { return f > other.f; }
        };

        auto heuristic = [endX, endY](int x, int y) -> float {
            const float dx = static_cast<float>(endX - x);
            const float dy = static_cast<float>(endY - y);
            return std::sqrt(dx * dx + dy * dy);
        };

        const int32_t startIdx = startY * w + startX;
        const int32_t goalIdx = endY * w + endX;

        gScore[startIdx] = 0.0f;
        std::priority_queue<Node, std::vector<Node>, std::greater<Node>> openSet;
        openSet.push({ startIdx, heuristic(startX, startY) });

        static constexpr int kDx[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
        static constexpr int kDy[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
        static constexpr float kCost[8] = {
            1.0f, 1.41421356f, 1.0f, 1.41421356f,
            1.0f, 1.41421356f, 1.0f, 1.41421356f
        };

        int iterations = 0;
        while (!openSet.empty() && iterations < maxIterations) {
            ++iterations;
            const Node current = openSet.top();
            openSet.pop();

            if (current.idx == goalIdx) {
                auto rawPath = ReconstructPath(cameFrom, goalIdx, startIdx, w);
                return SmoothPath(grid, rawPath, doorOverrides);
            }

            const float currentG = gScore[current.idx];
            if (current.f > currentG + heuristic(current.idx % w, current.idx / w) + 0.01f) {
                continue;
            }

            const int cx = current.idx % w;
            const int cy = current.idx / w;

            for (int i = 0; i < 8; ++i) {
                const int dx = kDx[i];
                const int dy = kDy[i];
                const int nx = cx + dx;
                const int ny = cy + dy;

                if (!grid.IsWalkable(nx, ny, doorOverrides)) {
                    continue;
                }

                // Prevent diagonal corner-cutting
                if (dx != 0 && dy != 0) {
                    if (!grid.IsWalkable(cx + dx, cy, doorOverrides) ||
                        !grid.IsWalkable(cx, cy + dy, doorOverrides)) {
                        continue;
                    }
                }

                const int32_t neighborIdx = ny * w + nx;
                const float tentativeG = currentG + kCost[i];

                if (tentativeG < gScore[neighborIdx]) {
                    cameFrom[neighborIdx] = current.idx;
                    gScore[neighborIdx] = tentativeG;
                    openSet.push({ neighborIdx, tentativeG + heuristic(nx, ny) });
                }
            }
        }

        return {};
    }

    static std::vector<GridPos> ComputePath(
        const WalkGridView& grid,
        GridPos playerPos,
        GridPos targetPos,
        const DoorOverrideSet* doorOverrides,
        const std::vector<GridPos>* previousPath,
        int segments) {
        if (segments <= 0 || !previousPath ||
            previousPath->size() <= static_cast<size_t>(segments + 1)) {
            if (CheckLineClear(grid, playerPos, targetPos, doorOverrides)) {
                return { playerPos, targetPos };
            }
            return FindPath(grid, playerPos, targetPos, doorOverrides);
        }

        const GridPos splicePoint = (*previousPath)[segments];
        std::vector<GridPos> partialPath = FindPath(grid, playerPos, splicePoint, doorOverrides);

        if (partialPath.empty()) {
            if (CheckLineClear(grid, playerPos, targetPos, doorOverrides)) {
                return { playerPos, targetPos };
            }
            return FindPath(grid, playerPos, targetPos, doorOverrides);
        }

        std::vector<GridPos> result;
        result.reserve(partialPath.size() + previousPath->size() - segments);
        result.insert(result.end(), partialPath.begin(), partialPath.end());
        for (size_t i = static_cast<size_t>(segments) + 1; i < previousPath->size(); ++i) {
            result.push_back((*previousPath)[i]);
        }
        return result;
    }
/*
private:
    static bool TryFindNearestWalkable(
        const WalkGridView& grid,
        int x, int y,
        const DoorOverrideSet* doorOverrides,
        int& outX, int& outY,
        int maxRadius = 75) {
        if (grid.IsWalkable(x, y, doorOverrides)) {
            outX = x;
            outY = y;
            return true;
        }

        for (int r = 1; r <= maxRadius; ++r) {
            for (int dx = -r; dx <= r; ++dx) {
                if (grid.IsWalkable(x + dx, y - r, doorOverrides)) {
                    outX = x + dx;
                    outY = y - r;
                    return true;
                }
                if (grid.IsWalkable(x + dx, y + r, doorOverrides)) {
                    outX = x + dx;
                    outY = y + r;
                    return true;
                }
            }
            for (int dy = -r + 1; dy <= r - 1; ++dy) {
                if (grid.IsWalkable(x - r, y + dy, doorOverrides)) {
                    outX = x - r;
                    outY = y + dy;
                    return true;
                }
                if (grid.IsWalkable(x + r, y + dy, doorOverrides)) {
outX = x + r;
outY = y + dy;
return true;
}
}
}
return false;
}
static std::vector ReconstructPath(
const std::vector<int32_t>& cameFrom,
int32_t current,
int32_t start,
int width) {
std::vector path;
path.push_back({ static_cast(current % width), static_cast(current / width) });
while (current != start && current >= 0) {
current = cameFrom[current];
if (current < 0) break;
path.push_back({ static_cast(current % width), static_cast(current / width) });
}
std::reverse(path.begin(), path.end());
return path;
}
static std::vector SmoothPath(
const WalkGridView& grid,
const std::vector& rawPath,
const DoorOverrideSet* doorOverrides) {
if (rawPath.size() <= 2) {
return rawPath;
}
std::vector result;
result.push_back(rawPath[0]);
size_t currentIdx = 0;
while (currentIdx < rawPath.size() - 1) {
size_t farthest = currentIdx + 1;
for (size_t i = rawPath.size() - 1; i > currentIdx; --i) {
if (CheckLineClear(grid, rawPath[currentIdx], rawPath[i], doorOverrides)) {
farthest = i;
break;
}
}
currentIdx = farthest;
result.push_back(rawPath[currentIdx]);
}
return result;
}
};
} // namespace PathRadar

*/

private:
    static bool TryFindNearestWalkable(
        const WalkGridView& grid,
        int x, int y,
        const DoorOverrideSet* doorOverrides,
        int& outX, int& outY,
        int maxRadius = 75) {
        if (grid.IsWalkable(x, y, doorOverrides)) {
            outX = x;
            outY = y;
            return true;
        }

        for (int r = 1; r <= maxRadius; ++r) {
            for (int dx = -r; dx <= r; ++dx) {
                if (grid.IsWalkable(x + dx, y - r, doorOverrides)) {
                    outX = x + dx;
                    outY = y - r;
                    return true;
                }
                if (grid.IsWalkable(x + dx, y + r, doorOverrides)) {
                    outX = x + dx;
                    outY = y + r;
                    return true;
                }
            }
            for (int dy = -r + 1; dy <= r - 1; ++dy) {
                if (grid.IsWalkable(x - r, y + dy, doorOverrides)) {
                    outX = x - r;
                    outY = y + dy;
                    return true;
                }
                if (grid.IsWalkable(x + r, y + dy, doorOverrides)) {
                    outX = x + r;
                    outY = y + dy;
                    return true;
                }
            }
        }
        return false;
    }

    static std::vector<GridPos> ReconstructPath(
        const std::vector<int32_t>& cameFrom,
        int32_t current,
        int32_t start,
        int width) {
        std::vector<GridPos> path;
        path.push_back({ static_cast<float>(current % width), static_cast<float>(current / width) });
        while (current != start && current >= 0) {
            current = cameFrom[current];
            if (current < 0) break;
            path.push_back({ static_cast<float>(current % width), static_cast<float>(current / width) });
        }
        std::reverse(path.begin(), path.end());
        return path;
    }

    static std::vector<GridPos> SmoothPath(
        const WalkGridView& grid,
        const std::vector<GridPos>& rawPath,
        const DoorOverrideSet* doorOverrides) {
        if (rawPath.size() <= 2) {
            return rawPath;
        }

        std::vector<GridPos> result;
        result.push_back(rawPath[0]);
        size_t currentIdx = 0;

        while (currentIdx < rawPath.size() - 1) {
            size_t farthest = currentIdx + 1;
            for (size_t i = rawPath.size() - 1; i > currentIdx; --i) {
                if (CheckLineClear(grid, rawPath[currentIdx], rawPath[i], doorOverrides)) {
                    farthest = i;
                    break;
                }
            }
            currentIdx = farthest;
            result.push_back(rawPath[currentIdx]);
        }
        return result;
    }
};

} // namespace PathRadar
