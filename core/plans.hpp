// plans.hpp -- town and room plans (docs/plans.md): where a town's walls, streets and building plots go, and where a
// room's furniture and its people's spots (anchors) go. Plans live in `<data dir>/plans/*.json`, format `town_plan` or
// `room_plan`. Plan space: metres, x across and z deep, [0, w] x [0, d]; a plot is the axis-aligned rectangle
// [x, x + w] x [z, z + d] (its `facing` says which way its front looks: 0 = -z, 90 = +x, 180 = +z, 270 = -x).
// A pick is deterministic on every platform: FNV-1a over fixed bytes, never std::hash.
#pragma once
#include "core/catalog.hpp"
#include "core/result.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace kitbash {

// `opens_at`: the town level (1..3) from which the element exists -- a town grows in place (default 1).
struct PlacedKit { std::string kit; double x = 0, z = 0, rotation = 0; int opens_at = 1; };
struct Street { std::string kit; std::vector<std::array<double, 2>> points; double width = 0; int opens_at = 1; };   // kit may be ""
struct Plot { std::string id, size, baseline; double x = 0, z = 0, w = 0, d = 0; int facing = 0; int opens_at = 1; };   // baseline may be ""
struct Anchor { std::string id, kind; double x = 0, z = 0; int facing = 0; };

struct TownPlan {
    std::string id;
    int level = 1;
    std::vector<std::string> styles;   // empty = any style
    double w = 0, d = 0;
    std::vector<PlacedKit> walls;
    std::vector<Street> streets;
    std::vector<Plot> plots;
};

struct RoomPlan {
    std::string id, building;
    std::vector<std::string> styles;   // empty = any style
    double w = 0, d = 0;
    std::vector<PlacedKit> pieces;
    std::vector<Anchor> anchors;
};

/// A def -> a plan, validated: format/version, ids, every placement inside the bounds, plots that do not overlap
/// (touching edges is fine), known plot sizes / anchor kinds / facings, unique plot and anchor ids, and every kit it
/// names present in `catalog`. The error is named: `plan core:x: plots[1] (inn): overlaps plots[0] (market)`.
Result<TownPlan> parse_town_plan(const nlohmann::json &def, const Catalog &catalog);
Result<RoomPlan> parse_room_plan(const nlohmann::json &def, const Catalog &catalog);

// A town LAYOUT (format `town_layout`, docs/plans.md) keeps a town's intent -- the square, the gates, rings of growth,
// the baseline buildings and where they like to be -- and `grow_town` (core/town_layout.hpp) makes the geometry from
// it, a site and a seed. Bearings are degrees in the `facing` sense: 0 = -z, 90 = +x, 180 = +z, 270 = -x.
struct LayoutRing {
    int opens_at = 1;            // the level this ring of the town belongs to
    double radius = 0;           // metres from the square's centre
    double irregularity = 0;     // 0..0.5: how far the ring's edge wanders, as a share of the radius
    bool wall = false;           // a wall runs round it
    int free_min = 0, free_max = 0;   // free plots (no baseline) that open at this level
};
struct LayoutBaseline {
    std::string id, baseline, size, near;   // near: square, gate, back or "" (anywhere, nearest the square first)
    double w = 0, d = 0;                    // frontage and depth; 0 = the layout's size for `size`
    int opens_at = 1;
    bool yard = false;                      // the keep's walled yard (town_layout.hpp GrownTown::yard); `back` only
};
struct TownLayout {
    std::string id;
    std::vector<std::string> styles;   // empty = any style
    double w = 0, d = 0;
    double square_x = 0, square_z = 0, square_r = 0;
    double back = 0;                   // bearing of the back of the town (the keep's side) unless the site has a rise
    std::vector<double> gates;         // bearings, used when the site brings no roads
    std::vector<LayoutRing> rings;     // opens_at and radius ascending
    double spill = 0;                  // how far houses spill outside the last ring along the roads
    std::string wall_kit, tower_kit, gate_kit;   // tower_kit, gate_kit may be ""
    double wall_length = 4, tower_every = 30, wall_thickness = 2;
    std::string street_kit, bridge_kit;          // may be ""
    double main_width = 6, lane_width = 3.5, density = 1;
    std::array<double, 2> small{{6, 7}}, medium{{9, 10}}, large{{14, 12}};   // frontage, depth
    std::array<double, 3> mix{{0.7, 0.25, 0.05}};   // shares of small, medium, large free plots
    double gap = 1, setback = 0.5;
    std::vector<LayoutBaseline> baselines;
};

struct Plans {
    std::vector<TownPlan> towns;   // sorted by id
    std::vector<RoomPlan> rooms;   // sorted by id
    std::vector<TownLayout> layouts;   // sorted by id
    std::vector<std::string> errors;   // one per refused plan (it is left out)
};
/// A `town_layout` def -> its intent, validated (format/version, size, square inside, rings ascending, kits exist,
/// baseline ids unique, sizes and nears known); the error is named like a plan's.
Result<TownLayout> parse_town_layout(const nlohmann::json &def, const Catalog &catalog);

/// Every plan in `catalog.plans`, validated.
Plans load_plans(const Catalog &catalog);

/// The plan's plots of `size` (small, medium, large), in plan order.
std::vector<const Plot *> plots_by_size(const TownPlan &plan, const std::string &size);
/// The room's anchors of `kind` (seat, stand, counter, bed), in plan order.
std::vector<const Anchor *> anchors(const RoomPlan &room, const std::string &kind);

/// One plan among those of `level` (town) or `building` (room) that suit `style` (a plan with no styles suits all; an
/// empty `style` matches every plan), chosen by `seed`; nullptr when none fits. The same seed and candidates give the
/// same pick on every platform, whatever order `plans` is in (rendezvous: the candidate whose FNV-1a of
/// "<id>#<seed>" is highest wins, so adding a plan only takes the seeds it wins).
const TownPlan *pick_plan(const std::vector<TownPlan> &plans, int level, const std::string &style, uint64_t seed);
const RoomPlan *pick_plan(const std::vector<RoomPlan> &plans, const std::string &building, const std::string &style,
                          uint64_t seed);

/// 64-bit FNV-1a with a murmur3 finaliser (FNV alone barely moves its high bits for a change in the last byte).
uint64_t plan_hash(const std::string &bytes);

} // namespace kitbash
