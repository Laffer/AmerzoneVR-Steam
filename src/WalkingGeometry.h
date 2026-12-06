#pragma once

#include "GameplayMath.h"
#include <filesystem>
#include <vector>

namespace gameplay {

// Static architecture extracted from the installed scene, queried outside Unity's physics scene.
class WalkingGeometry {
public:
    bool Load(const std::filesystem::path& file);
    bool Ready() const { return !nodes.empty(); }
    size_t TriangleCount() const { return triangles.size(); }
    bool Floor(Vec3 start, float distance, gameplaymath::FloorRange range,
               float slopeCos, gameplaymath::Hit& hit) const;
    bool Sweep(Vec3 start, float radius, Vec3 direction,
               float distance, gameplaymath::Hit& hit) const;

private:
    struct Bounds {
        Vec3 minimum;
        Vec3 maximum;
        void Include(Vec3 point);
        void Include(const Bounds& bounds);
        bool Intersects(const Bounds& other) const;
    };

    struct Triangle {
        Vec3 a, b, c;
        Vec3 normal;
        Bounds bounds;
        uint32_t flags;
    };

    struct Node {
        Bounds bounds;
        uint32_t flags;
        uint32_t first;
        uint32_t count;
        uint32_t right;
    };

    std::vector<Triangle> triangles;
    std::vector<Node> nodes;

    uint32_t Build(uint32_t first, uint32_t count);

    template<class Visit>
    void Query(uint32_t index, const Bounds& bounds, uint32_t flags, Visit& visit) const {
        const auto& node = nodes[index];
        if (!(node.flags & flags) || !node.bounds.Intersects(bounds)) return;
        if (!node.count) {
            Query(node.first, bounds, flags, visit);
            Query(node.right, bounds, flags, visit);
            return;
        }
        for (uint32_t i = node.first; i < node.first + node.count; ++i) {
            const auto& triangle = triangles[i];
            if ((triangle.flags & flags) && triangle.bounds.Intersects(bounds)) visit(triangle);
        }
    }
};

}
