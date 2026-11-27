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

struct PlacedKit { std::string kit; double x = 0, z = 0, rotation = 0; };
struct Street { std::string kit; std::vector<std::array<double, 2>> points; double width = 0; };   // kit may be ""
struct Plot { std::string id, size, baseline; double x = 0, z = 0, w = 0, d = 0; int facing = 0; };   // baseline may be ""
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

struct Plans {
    std::vector<TownPlan> towns;   // sorted by id
    std::vector<RoomPlan> rooms;   // sorted by id
    std::vector<std::string> errors;   // one per refused plan (it is left out)
};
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
