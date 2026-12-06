#include "WalkingGeometry.h"

#include <array>
#include <fstream>

namespace gameplay {
namespace {
using gameplaymath::Dot;
using gameplaymath::Finite;
using gameplaymath::Hit;
using gameplaymath::Length;

constexpr uint32_t FloorTriangle = 1;
constexpr uint32_t ObstacleTriangle = 2;
constexpr float Epsilon = .00001f;

struct FileTriangle {
    Vec3 a, b, c;
    uint32_t flags;
};
static_assert(sizeof(FileTriangle) == 40);

Vec3 Cross(Vec3 a, Vec3 b) {
    return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}

float Component(Vec3 point, int axis) {
    if (axis == 0) return point.x;
    if (axis == 1) return point.y;
    return point.z;
}

bool InsideTriangle(Vec3 point, Vec3 a, Vec3 b, Vec3 c, Vec3 normal) {
    return Dot(Cross(b - a, point - a), normal) >= -Epsilon &&
           Dot(Cross(c - b, point - b), normal) >= -Epsilon &&
           Dot(Cross(a - c, point - c), normal) >= -Epsilon;
}

// Solve |origin + direction * t| = radius, including an initial overlap
// only when the movement is approaching the surface.
float FirstContact(Vec3 origin, Vec3 direction, float radius, float maximum) {
    const float a = Dot(direction, direction);
    const float b = Dot(origin, direction);
    const float c = Dot(origin, origin) - radius * radius;
    const float discriminant = b * b - a * c;
    if (a <= Epsilon || b >= 0.f || discriminant < 0.f) return maximum;
    if (c <= 0.f) return 0.f;
    return std::min(maximum, c / (-b + std::sqrt(discriminant)));
}
}

void WalkingGeometry::Bounds::Include(Vec3 point) {
    minimum = {std::min(minimum.x, point.x), std::min(minimum.y, point.y), std::min(minimum.z, point.z)};
    maximum = {std::max(maximum.x, point.x), std::max(maximum.y, point.y), std::max(maximum.z, point.z)};
}

void WalkingGeometry::Bounds::Include(const Bounds& bounds) {
    Include(bounds.minimum);
    Include(bounds.maximum);
}

bool WalkingGeometry::Bounds::Intersects(const Bounds& other) const {
    return minimum.x <= other.maximum.x && maximum.x >= other.minimum.x &&
           minimum.y <= other.maximum.y && maximum.y >= other.minimum.y &&
           minimum.z <= other.maximum.z && maximum.z >= other.minimum.z;
}

bool WalkingGeometry::Load(const std::filesystem::path& file) {
    constexpr std::array<char, 8> magic{'A', 'Z', 'W', 'A', 'L', 'K', '1', '\0'};
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream) return false;
    const auto size = stream.tellg();
    stream.seekg(0);
    std::array<char, 8> header{};
    uint32_t count{};
    if (!stream.read(header.data(), header.size()) ||
        !stream.read(reinterpret_cast<char*>(&count), sizeof(count)) || header != magic ||
        !count || count > 8000000 ||
        size != static_cast<std::streamoff>(header.size() + sizeof(count) + uint64_t{count} * sizeof(FileTriangle)))
        return false;

    WalkingGeometry loaded;
    loaded.triangles.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        FileTriangle source{};
        if (!stream.read(reinterpret_cast<char*>(&source), sizeof(source)) ||
            !Finite(source.a) || !Finite(source.b) || !Finite(source.c) ||
            !source.flags || source.flags > (FloorTriangle | ObstacleTriangle))
            return false;
        const auto normal = Cross(source.b - source.a, source.c - source.a);
        const auto length = Length(normal);
        if (!std::isfinite(length) || length <= Epsilon * Epsilon) return false;
        Bounds bounds{source.a, source.a};
        bounds.Include(source.b);
        bounds.Include(source.c);
        loaded.triangles.push_back({source.a, source.b, source.c, normal * (1.f / length), bounds, source.flags});
    }
    loaded.nodes.reserve(count / 2);
    loaded.Build(0, count);
    *this = std::move(loaded);
    return true;
}

uint32_t WalkingGeometry::Build(uint32_t first, uint32_t count) {
    Node node{triangles[first].bounds, 0, first, count, 0};
    for (uint32_t i = first; i < first + count; ++i) {
        node.bounds.Include(triangles[i].bounds);
        node.flags |= triangles[i].flags;
    }
    const auto index = static_cast<uint32_t>(nodes.size());
    nodes.push_back(node);
    if (count <= 8) return index;

    const auto span = node.bounds.maximum - node.bounds.minimum;
    int axis = span.x < span.y ? 1 : 0;
    if (span.z > Component(span, axis)) axis = 2;
    const uint32_t leftCount = count / 2;
    const auto begin = triangles.begin() + first;
    std::nth_element(begin, begin + leftCount, begin + count, [axis](const Triangle& lhs, const Triangle& rhs) {
        return Component(lhs.bounds.minimum + lhs.bounds.maximum, axis) <
               Component(rhs.bounds.minimum + rhs.bounds.maximum, axis);
    });
    const auto left = Build(first, leftCount);
    const auto right = Build(first + leftCount, count - leftCount);
    nodes[index] = {node.bounds, node.flags, left, 0, right};
    return index;
}

bool WalkingGeometry::Floor(Vec3 start, float distance, gameplaymath::FloorRange range,
                            float slopeCos, Hit& hit) const {
    if (!Ready()) return false;
    float nearest = distance;
    auto visit = [&](const Triangle& triangle) {
        const auto normal = triangle.normal;
        if (normal.y < slopeCos) return;
        const float height = triangle.a.y -
            (normal.x * (start.x - triangle.a.x) + normal.z * (start.z - triangle.a.z)) / normal.y;
        const Vec3 point{start.x, height, start.z};
        const Hit candidate{start.y - height, point, normal};
        if (!gameplaymath::IsWalkableFloor(candidate, nearest, slopeCos, range) ||
            !InsideTriangle(point, triangle.a, triangle.b, triangle.c, normal))
            return;
        nearest = candidate.distance;
        hit = candidate;
    };
    const Bounds ray{{start.x - Epsilon, std::max(start.y - distance, range.minimumY), start.z - Epsilon},
                     {start.x + Epsilon, std::min(start.y, range.maximumY), start.z + Epsilon}};
    Query(0, ray, FloorTriangle, visit);
    return nearest < distance;
}

bool WalkingGeometry::Sweep(Vec3 start, float radius, Vec3 direction, float distance, Hit& hit) const {
    if (!Ready()) return false;
    float nearest = distance;
    auto tryContact = [&](float time, Vec3 point, Vec3 normal) {
        if (time >= nearest || Dot(direction, normal) >= -Epsilon) return;
        nearest = time;
        hit = {time, point, normal};
    };
    auto visit = [&](const Triangle& triangle) {
        const auto normal = triangle.normal;
        const float signedDistance = Dot(start - triangle.a, normal);
        const auto towardStart = signedDistance >= 0.f ? normal : normal * -1.f;
        const auto rate = Dot(direction, towardStart);
        if (rate < -Epsilon) {
            const auto time = std::max(0.f, (radius - std::abs(signedDistance)) / rate);
            if (time < nearest) {
                const auto center = start + direction * time;
                const auto point = center - normal * Dot(center - triangle.a, normal);
                if (InsideTriangle(point, triangle.a, triangle.b, triangle.c, normal))
                    tryContact(time, point, towardStart);
            }
        }

        const Vec3 vertices[]{triangle.a, triangle.b, triangle.c};
        for (int i = 0; i < 3; ++i) {
            const auto origin = start - vertices[i];
            const float time = FirstContact(origin, direction, radius, nearest);
            if (time < nearest) {
                const auto separation = origin + direction * time;
                const auto length = Length(separation);
                if (length > Epsilon) tryContact(time, vertices[i], separation * (1.f / length));
            }

            const auto edge = vertices[(i + 1) % 3] - vertices[i];
            const auto edgeLength = Length(edge);
            if (edgeLength <= Epsilon) continue;
            const auto edgeDirection = edge * (1.f / edgeLength);
            const float along = Dot(origin, edgeDirection);
            const float speed = Dot(direction, edgeDirection);
            const auto radial = origin - edgeDirection * along;
            const auto velocity = direction - edgeDirection * speed;
            const auto edgeTime = FirstContact(radial, velocity, radius, nearest);
            if (edgeTime >= nearest) continue;
            const auto location = along + edgeTime * speed;
            if (location < 0.f || location > edgeLength) continue;
            const auto separation = radial + velocity * edgeTime;
            const auto length = Length(separation);
            if (length > Epsilon)
                tryContact(edgeTime, vertices[i] + edgeDirection * location, separation * (1.f / length));
        }
    };
    Bounds region{start, start};
    region.Include(start + direction * distance);
    const Vec3 padding{radius, radius, radius};
    region.minimum = region.minimum - padding;
    region.maximum = region.maximum + padding;
    Query(0, region, ObstacleTriangle, visit);
    return nearest < distance;
}

}
