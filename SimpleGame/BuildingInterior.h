#pragma once

#include "BuildingDoors.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace BuildingInterior {
using ModularBuildings::Point;

namespace Detail {
constexpr float CellSize = .20f;
constexpr float PlayerRadius = .30f;
constexpr float MaxStep = .25f;

inline float Edge(Point a, Point b, Point p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

inline bool CoversCentre(Point a, Point b, Point c, Point p) {
    const float ab = Edge(a, b, p), bc = Edge(b, c, p), ca = Edge(c, a, p);
    constexpr float tolerance = .00001f;
    return (ab >= -tolerance && bc >= -tolerance && ca >= -tolerance) ||
        (ab <= tolerance && bc <= tolerance && ca <= tolerance);
}

// The raster's bounding box already handles the grid axes. Test the remaining
// separating axes, including projected edges of vertical faces.
inline bool TouchesCell(Point a, Point b, Point c, Point p) {
    const Point vertices[] = {a, b, c, a};
    const float winding = Edge(a, b, c);
    constexpr float tolerance = .00001f;
    for (int i = 0; i < 3; ++i) {
        const Point start = vertices[i], finish = vertices[i + 1];
        const float margin = CellSize * .5f *
            (std::abs(finish.x - start.x) + std::abs(finish.y - start.y));
        const float side = Edge(start, finish, p);
        if (winding > tolerance && side < -margin) return false;
        if (winding < -tolerance && side > margin) return false;
        if (std::abs(winding) <= tolerance && std::abs(side) > margin + tolerance) return false;
    }
    return true;
}

inline int Clip(const Point* input, int count, Point* output, float Point::*axis, float plane, bool above) {
    int result = 0;
    if (!count) return result;
    Point previous = input[count - 1];
    bool previousInside = above ? previous.*axis >= plane : previous.*axis <= plane;
    for (int i = 0; i < count; ++i) {
        const Point current = input[i];
        const bool inside = above ? current.*axis >= plane : current.*axis <= plane;
        if (inside != previousInside) {
            const float t = (plane - previous.*axis) / (current.*axis - previous.*axis);
            output[result++] = {previous.x + (current.x - previous.x) * t,
                previous.y + (current.y - previous.y) * t, previous.z + (current.z - previous.z) * t};
            output[result - 1].*axis = plane;
        }
        if (inside) output[result++] = current;
        previous = current;
        previousInside = inside;
    }
    return result;
}
} // namespace Detail

struct Layout {
    Point entry{};

    bool TryMove(float localX, float localY, float currentHeight, float& nextHeight,
        float doorProgress, int* activeFloor = nullptr, bool includeExteriorGround = false) const {
        using namespace Detail;
        if (!std::isfinite(localX) || !std::isfinite(localY) || !std::isfinite(currentHeight)) return false;
        const int column = Column(localX), row = Row(localY);
        if (column < 0 || column >= m_Width || row < 0 || row >= m_Depth) return false;
        const auto cell = Index(column, row);
        const Surface* selected = nullptr;
        for (size_t i = m_CellOffsets[cell]; i < m_CellOffsets[cell + 1]; ++i) {
            const auto& surface = m_Surfaces[i];
            if ((!includeExteriorGround && (surface.flags & Ground)) ||
                !CanStep(currentHeight, surface.height, localX, localY, includeExteriorGround) ||
                (selected && !Prefer(surface, *selected, currentHeight))) continue;
            selected = &surface;
        }
        if (!selected || !Fits(localX, localY, *selected, includeExteriorGround) ||
            BuildingDoors::Intersects(m_Model,{localX,localY,selected->height},doorProgress,PlayerRadius)) return false;
        nextHeight = selected->height;
        if (activeFloor) *activeFloor = selected->floor;
        return true;
    }

    bool BlocksConversation(Point feet,float doorProgress) const {
        const int x=Column(feet.x), y=Row(feet.y);
        if(x<0 || x>=m_Width || y<0 || y>=m_Depth) return true;
        const size_t cell=Index(x,y);
        const float voiceHeight=feet.z+1.5f;
        for(size_t i=m_ObstacleOffsets[cell];i<m_ObstacleOffsets[cell+1];++i) {
            const auto& obstacle=m_Obstacles[i];
            if(obstacle.low<=voiceHeight && voiceHeight<=obstacle.high) return true;
        }
        feet.z=voiceHeight;
        return BuildingDoors::Intersects(m_Model,feet,doorProgress,.05f,.05f);
    }

    bool IsFlatInteriorSpot(Point feet,int floor) const {
        // Check the permanent floor with the front door closed, away from its swing and threshold.
        if((floor==0 && NearThreshold(feet.x,feet.y)) || BuildingDoors::Sweeps(m_Model,feet,0.f,1.f))
            return false;
        float height;
        int supportedFloor;
        if(!TryMove(feet.x,feet.y,feet.z,height,0.f,&supportedFloor) ||
           supportedFloor!=floor || std::abs(feet.z-height)>.06f) return false;
        const size_t cell=Index(Column(feet.x),Row(feet.y));
        for(size_t i=m_CellOffsets[cell];i<m_CellOffsets[cell+1];++i) {
            const auto& surface=m_Surfaces[i];
            if(surface.floor==floor && std::abs(surface.height-height)<.02f && !(surface.flags & (Ground|Tread)))
                return true;
        }
        return false;
    }

    bool CanWalk(float localX, float localY) const {
        float height;
        return TryMove(localX, localY, entry.z, height, 0.f);
    }

    float FloorHeightAt(float localX, float localY) const {
        float height = entry.z;
        TryMove(localX, localY, entry.z, height, 0.f);
        return height;
    }

private:
    friend const Layout* Get(int model);
    enum SurfaceFlags : uint8_t { Ground = 1, Tread = 2 };
    enum class ObstacleKind : uint8_t { Structure, Slab, Sill, Object };
    struct Surface { float height; int16_t floor; uint8_t flags; };
    struct Sample { size_t cell; Surface surface; };
    struct Obstacle { float low, high; ObstacleKind kind; };
    struct ObstacleSample { size_t cell; Obstacle obstacle; };

    int Column(float x) const { return int(std::floor((x - m_X) / Detail::CellSize)); }
    int Row(float y) const { return int(std::floor((y - m_Y) / Detail::CellSize)); }
    size_t Index(int x, int y) const { return size_t(y) * m_Width + x; }
    Point Centre(int x, int y) const {
        return {m_X + (x + .5f) * Detail::CellSize, m_Y + (y + .5f) * Detail::CellSize, 0};
    }

    bool NearThreshold(float x, float y) const {
        return std::abs(x - m_Door.position.x) <= m_Door.width * .5f + Detail::CellSize &&
            std::abs(y - m_Door.position.y) <= .65f;
    }

    bool CanStep(float previous, float next, float x, float y, bool exterior) const {
        if (std::abs(previous - next) <= Detail::MaxStep) return true;
        // Some models have only a raised foundation at the door. Permit
        // stepping between terrain and that sill without granting a general
        // height jump or bypassing any stair flights.
        return exterior && m_Door.position.z <= .66f && NearThreshold(x, y) &&
            ((std::abs(previous) < .03f && std::abs(next - m_Door.position.z) < .08f) ||
             (std::abs(next) < .03f && std::abs(previous - m_Door.position.z) < .08f));
    }

    static bool Prefer(const Surface& candidate, const Surface& previous, float height) {
        if ((candidate.flags & Ground) != (previous.flags & Ground)) return !(candidate.flags & Ground);
        // A tread projects over the floor below it; enter the tread rather
        // than continuing to treat the lower floor as the actor's support.
        if ((candidate.flags & Tread) != (previous.flags & Tread) &&
            std::abs(candidate.height - previous.height) > .02f)
            return candidate.flags & Tread;
        if (std::abs(candidate.height - height) != std::abs(previous.height - height))
            return std::abs(candidate.height - height) < std::abs(previous.height - height);
        return candidate.height > previous.height;
    }

    bool Fits(float localX, float localY, const Surface& surface, bool exterior) const {
        using namespace Detail;
        const int x0 = Column(localX - PlayerRadius), x1 = Column(localX + PlayerRadius);
        const int y0 = Row(localY - PlayerRadius), y1 = Row(localY + PlayerRadius);
        if (x0 < 0 || y0 < 0 || x1 >= m_Width || y1 >= m_Depth) return false;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const Point centre = Centre(x, y);
                const float dx = (std::max)(0.f, std::abs(centre.x - localX) - CellSize * .5f);
                const float dy = (std::max)(0.f, std::abs(centre.y - localY) - CellSize * .5f);
                if (dx * dx + dy * dy > PlayerRadius * PlayerRadius) continue;
                const auto cell = Index(x, y);
                bool supported = false;
                for (size_t i = m_CellOffsets[cell]; i < m_CellOffsets[cell + 1]; ++i) {
                    const auto& sample = m_Surfaces[i];
                    if (!exterior && (sample.flags & Ground)) continue;
                    const bool stepped = (surface.flags | sample.flags) & Tread;
                    if (std::abs(sample.height - surface.height) <= (stepped ? .44f : MaxStep) ||
                        CanStep(surface.height, sample.height, localX, localY, exterior)) {
                        supported = true;
                        break;
                    }
                }
                if (!supported) return false;
                // Test the actor's height even when the edge of the footprint
                // overlaps an adjacent step or floor finish at another height.
                for (size_t i = m_ObstacleOffsets[cell]; i < m_ObstacleOffsets[cell + 1]; ++i) {
                    const auto& obstacle = m_Obstacles[i];
                    if ((surface.flags & Ground) && obstacle.kind == ObstacleKind::Sill &&
                        NearThreshold(centre.x, centre.y)) continue;
                    float clearance = obstacle.kind == ObstacleKind::Object ? .06f : MaxStep;
                    // The leading edge of the footprint can reach a landing
                    // while the actor's centre is still on a lower tread.
                    if ((surface.flags & Tread) && obstacle.kind == ObstacleKind::Slab) clearance = .44f;
                    if (obstacle.high > surface.height + clearance && obstacle.low <= surface.height + 1.70f)
                        return false;
                }
            }
        }
        return true;
    }

    template<class Visit>
    void VisitCells(Point a, Point b, Point c, Visit visit) const {
        const int x0 = (std::max)(0, Column((std::min)({a.x, b.x, c.x})));
        const int x1 = (std::min)(m_Width - 1, Column((std::max)({a.x, b.x, c.x})));
        const int y0 = (std::max)(0, Row((std::min)({a.y, b.y, c.y})));
        const int y1 = (std::min)(m_Depth - 1, Row((std::max)({a.y, b.y, c.y})));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                visit(Index(x, y), Centre(x, y));
    }

    static bool IsTread(const ModularBuildings::Part& part) {
        if (part.role != ModularBuildings::Floor && part.role != ModularBuildings::Structural) return false;
        return part.name.find("stair_tread") != std::string::npos ||
            part.name.find("entry_step") != std::string::npos ||
            part.name.find("_step_") != std::string::npos ||
            part.name.find("civic_stair") != std::string::npos ||
            part.name.find("approach_ramp") != std::string::npos ||
            part.name.find("entry_ramp") != std::string::npos;
    }

    static bool IsThreshold(const ModularBuildings::Part& part, const ModularBuildings::Entry& door) {
        if (part.role != ModularBuildings::Structural || part.bounds.maximum.z > door.position.z + .04f ||
            part.bounds.minimum.y > door.position.y + .03f || part.bounds.maximum.y < door.position.y - .65f ||
            part.bounds.minimum.x > door.position.x || part.bounds.maximum.x < door.position.x) return false;
        return part.name.find("landing") != std::string::npos || part.name.find("threshold") != std::string::npos;
    }

    static bool IsTreadFinish(const ModularBuildings::Part& part) {
        if (part.role != ModularBuildings::Detail) return false;
        const auto& name = part.name;
        return name.find("step_nosing") != std::string::npos || name.find("step_marker") != std::string::npos ||
            name.find("ramp_guide_inlay") != std::string::npos || name.find("ramp_traction_rib") != std::string::npos;
    }

    void CollectSurfaces(const ModularBuildings::Model& model) {
        std::vector<Sample> samples;
        for (const auto& part : model.parts) {
            if (part.visualOnly) continue;
            const bool tread = IsTread(part) || IsThreshold(part, m_Door);
            if (part.roofAttached || (part.role != ModularBuildings::Floor && !tread)) continue;
            const int16_t floor = int16_t((std::max)(part.floor, 0));
            for (unsigned i = part.first; i < part.first + part.count; i += 3) {
                const auto& v = model.Corner(part,i);
                const auto& w = model.Corner(part,i + 1);
                const auto& u = model.Corner(part,i + 2);
                if (v.nz < .70f || w.nz < .70f || u.nz < .70f) continue;
                const Point a{v.x, v.y, v.z}, b{w.x, w.y, w.z}, c{u.x, u.y, u.z};
                const float area = Detail::Edge(a, b, c);
                if (std::abs(area) < .00001f) continue;
                VisitCells(a, b, c, [&](size_t cell, Point centre) {
                    if (!Detail::CoversCentre(a, b, c, centre)) return;
                    const float height = (Detail::Edge(b, c, centre) * a.z + Detail::Edge(c, a, centre) * b.z +
                        Detail::Edge(a, b, centre) * c.z) / area;
                    samples.push_back({cell, {height, floor, uint8_t(tread ? Tread : 0)}});
                });
            }
        }

        // Support the area of existing terrain immediately in front of the
        // threshold. The world validates actual exterior terrain separately.
        const int firstX = (std::max)(0, Column(m_Door.position.x - m_Door.width * .5f - .5f));
        const int lastX = (std::min)(m_Width - 1, Column(m_Door.position.x + m_Door.width * .5f + .5f));
        const int firstY = (std::max)(0, Row(m_Door.position.y - 5.5f));
        const int lastY = (std::min)(m_Depth - 1, Row(m_Door.position.y + .20f));
        for (int y = firstY; y <= lastY; ++y)
            for (int x = firstX; x <= lastX; ++x)
                samples.push_back({Index(x, y), {0.f, 0, Ground}});

        std::sort(samples.begin(), samples.end(), [](const Sample& a, const Sample& b) {
            if (a.cell != b.cell) return a.cell < b.cell;
            return a.surface.height < b.surface.height;
        });
        m_CellOffsets.resize(size_t(m_Width) * m_Depth + 1);
        size_t sample = 0;
        for (size_t cell = 0; cell + 1 < m_CellOffsets.size(); ++cell) {
            m_CellOffsets[cell] = m_Surfaces.size();
            while (sample < samples.size() && samples[sample].cell == cell) {
                const Surface surface = samples[sample++].surface;
                if (m_Surfaces.size() == m_CellOffsets[cell] ||
                    std::abs(m_Surfaces.back().height - surface.height) > .012f ||
                    (m_Surfaces.back().flags & Ground) != (surface.flags & Ground)) {
                    m_Surfaces.push_back(surface);
                } else {
                    auto& combined = m_Surfaces.back();
                    combined.height = surface.height;
                    combined.floor = (std::max)(combined.floor, surface.floor);
                    combined.flags |= surface.flags;
                }
            }
        }
        m_CellOffsets.back() = m_Surfaces.size();
    }

    // A facade between two supported floor cells is a partition. Do not
    // erase exterior edges, stair openings or the moving entrance leaves.
    bool SharedFloor(float x,float y,float low,float high) const {
        auto heightAt=[&](float px,float py) {
            int col=Column(px),row=Row(py);
            if(col<0 || col>=m_Width || row<0 || row>=m_Depth) return -1000.f;
            size_t cell=Index(col,row);
            for(size_t i=m_CellOffsets[cell];i<m_CellOffsets[cell+1];++i) {
                const auto& s=m_Surfaces[i];
                if(!(s.flags&(Ground|Tread)) && s.height+.06f<high && s.height+2.4f>low) return s.height;
            }
            return -1000.f;
        };
        const float z=heightAt(x,y);
        if(z< -100.f) return false;
        auto level=[&](float px,float py) {return std::abs(heightAt(px,py)-z)<.25f;};
        return level(x-.62f,y) && level(x+.62f,y) && level(x,y-.62f) && level(x,y+.62f);
    }

    void CollectObstacles(int id, const ModularBuildings::Model& model) {
        std::vector<ObstacleSample> samples;
        for (size_t partIndex = 0; partIndex < model.parts.size(); ++partIndex) {
            const auto& part = model.parts[partIndex];
            if (part.visualOnly || ModularBuildings::SealedBay(part) || part.roofAttached || part.role == ModularBuildings::Roof ||
                part.role == ModularBuildings::Canopy || IsTread(part) ||
                IsThreshold(part, m_Door) || IsTreadFinish(part) ||
                BuildingDoors::IsMovingPart(id,partIndex)) continue;
            auto kind = ObstacleKind::Structure;
            if (part.role == ModularBuildings::Floor) kind = ObstacleKind::Slab;
            if (part.role == ModularBuildings::Equipment || part.role == ModularBuildings::Detail)
                kind = ObstacleKind::Object;
            const bool foundationEdge = part.role == ModularBuildings::Floor ||
                (part.role == ModularBuildings::Structural && (part.name.find("base_armour") != std::string::npos ||
                    part.name.find("foundation_cassette") != std::string::npos));
            const bool fixedDoorTrim = ModularBuildings::IsOperableMainDoorPart(id,part);
            for (unsigned i = part.first; i < part.first + part.count; i += 3) {
                const auto& v = model.Corner(part,i);
                const auto& w = model.Corner(part,i + 1);
                const auto& u = model.Corner(part,i + 2);
                const Point triangle[] = {{v.x, v.y, v.z}, {w.x, w.y, w.z}, {u.x, u.y, u.z}};
                const float minZ = (std::min)({v.z, w.z, u.z}), maxZ = (std::max)({v.z, w.z, u.z});
                const bool sill = (foundationEdge && maxZ <= m_Door.position.z + .04f) ||
                    (fixedDoorTrim && maxZ <= m_Door.position.z + .12f);
                const auto triangleKind = sill && m_Door.position.z <= .66f ? ObstacleKind::Sill : kind;
                VisitCells(triangle[0], triangle[1], triangle[2], [&](size_t cell, Point centre) {
                    const size_t first = m_CellOffsets[cell], last = m_CellOffsets[cell + 1];
                    if (first == last || maxZ < m_Surfaces[first].height - .70f ||
                        minZ > m_Surfaces[last - 1].height + 2.40f ||
                        !Detail::TouchesCell(triangle[0], triangle[1], triangle[2], centre)) return;
                    // Clip to this cell so a sloping face contributes only
                    // the heights it actually occupies at this location.
                    constexpr float half = Detail::CellSize * .5f;
                    Point a[8], b[8];
                    int count = Detail::Clip(triangle, 3, a, &Point::x, centre.x - half, true);
                    count = Detail::Clip(a, count, b, &Point::x, centre.x + half, false);
                    count = Detail::Clip(b, count, a, &Point::y, centre.y - half, true);
                    count = Detail::Clip(a, count, b, &Point::y, centre.y + half, false);
                    if (!count) return;
                    float low = b[0].z, high = b[0].z;
                    for (int k = 1; k < count; ++k) {
                        low = (std::min)(low, b[k].z);
                        high = (std::max)(high, b[k].z);
                    }
                    // Drop redundant facade panels between joined wings only. Authored
                    // collision proxies deliberately have no matching render surface.
                    if(!part.collisionOnly && ModularBuildings::ShellPart(part) &&
                       SharedFloor(centre.x,centre.y,low,high)) return;
                    samples.push_back({cell, {low, high, triangleKind}});
                });
            }
        }

        std::sort(samples.begin(), samples.end(), [](const ObstacleSample& a, const ObstacleSample& b) {
            if (a.cell != b.cell) return a.cell < b.cell;
            if (a.obstacle.kind != b.obstacle.kind) return a.obstacle.kind < b.obstacle.kind;
            return a.obstacle.low < b.obstacle.low;
        });
        m_ObstacleOffsets.resize(m_CellOffsets.size());
        size_t sample = 0;
        for (size_t cell = 0; cell + 1 < m_ObstacleOffsets.size(); ++cell) {
            m_ObstacleOffsets[cell] = m_Obstacles.size();
            while (sample < samples.size() && samples[sample].cell == cell) {
                const auto obstacle = samples[sample++].obstacle;
                if (m_Obstacles.size() == m_ObstacleOffsets[cell] ||
                    m_Obstacles.back().kind != obstacle.kind || m_Obstacles.back().high + .005f < obstacle.low) {
                    m_Obstacles.push_back(obstacle);
                } else {
                    m_Obstacles.back().high = (std::max)(m_Obstacles.back().high, obstacle.high);
                }
            }
        }
        m_ObstacleOffsets.back() = m_Obstacles.size();
    }

    static std::unique_ptr<Layout> Build(int id, const ModularBuildings::Model& model) {
        using namespace Detail;
        auto layout = std::make_unique<Layout>();
        layout->m_Model = id;
        layout->m_Door = ModularBuildings::MainEntry(id);
        const auto& door = layout->m_Door;
        layout->entry = door.position;
        layout->m_X = model.bounds.minimum.x - PlayerRadius;
        layout->m_Y = (std::min)(model.bounds.minimum.y, door.position.y - 5.5f) - PlayerRadius;
        layout->m_Width = layout->Column(model.bounds.maximum.x + PlayerRadius) + 1;
        layout->m_Depth = layout->Row(model.bounds.maximum.y + PlayerRadius) + 1;
        layout->CollectSurfaces(model);
        layout->CollectObstacles(id, model);

        const auto& end = ModularBuildings::MainPassageEnd(id);
        auto selectEntry = [&](float x, float y) {
            float height;
            if (!layout->TryMove(x, y, door.position.z, height, 0.f) &&
                !layout->TryMove(x, y, door.position.z, height, 1.f)) return false;
            layout->entry = {x, y, height};
            return true;
        };
        for (float depth : {0.f, CellSize, 2.f * CellSize})
            if (selectEntry(end.x, end.y + depth)) return layout;
        for (float depth = .55f; depth <= 2.4f; depth += CellSize)
            for (float offset = 0; offset <= door.width * .5f - PlayerRadius; offset += CellSize)
                if (selectEntry(door.position.x + offset, door.position.y + depth) ||
                    selectEntry(door.position.x - offset, door.position.y + depth)) return layout;
        return nullptr;
    }

    ModularBuildings::Entry m_Door{};
    int m_Model = -1;
    float m_X = 0, m_Y = 0;
    int m_Width = 0, m_Depth = 0;
    std::vector<size_t> m_CellOffsets;
    std::vector<Surface> m_Surfaces;
    std::vector<size_t> m_ObstacleOffsets;
    std::vector<Obstacle> m_Obstacles;
};

inline const Layout* Get(int model) {
    if (model < 0 || model >= ModularBuildings::ModelCount) return nullptr;
    static std::array<std::unique_ptr<Layout>, ModularBuildings::ModelCount> layouts;
    static std::array<std::once_flag, ModularBuildings::ModelCount> prepared;
    std::call_once(prepared[model], [model] {
        if (const auto* geometry = ModularBuildings::Get(model)) layouts[model] = Layout::Build(model, *geometry);
    });
    return layouts[model].get();
}
} // namespace BuildingInterior
