// plans_tests.cpp -- town and room plans: core's fixtures load and validate; each validation error is named; the
// queries; pick_plan is deterministic (same seed -> same plan whatever the input order; seeds spread over 3+ plans).
#include "core/plans.hpp"
#include "tests/test_main.hpp"

#include <algorithm>
#include <set>

using namespace kitbash;
using nlohmann::json;

namespace {
const std::string CORE = std::string(KITBASH_DATA_DIR) + "/core";

const json TOWN = json::parse(R"({ "format": "town_plan", "version": 1, "id": "t:town", "level": 1, "size": [20, 10],
  "walls": [ { "kit": "core:palisade", "x": 0, "z": 0 } ],
  "streets": [ { "kit": "core:dirt_road_edge", "points": [[0, 5], [20, 5]], "width": 2 } ],
  "plots": [ { "id": "a", "x": 0, "z": 0, "w": 5, "d": 4, "facing": 0, "size": "small" },
             { "id": "b", "x": 5, "z": 0, "w": 5, "d": 4, "facing": 90, "size": "large", "baseline": "tavern" } ] })");
const json ROOM = json::parse(R"({ "format": "room_plan", "version": 1, "id": "t:room", "building": "tavern",
  "size": [4, 4], "pieces": [ { "kit": "core:bench", "x": 1, "z": 1, "rotation": 90 } ],
  "anchors": [ { "id": "s1", "x": 1, "z": 1, "kind": "seat", "facing": 90 }, { "id": "c", "x": 3, "z": 3, "kind": "counter" } ] })");

void town_error(const Catalog &c, const char *pointer, const json &value, const std::string &expect) {
    json def = TOWN;
    def[json::json_pointer(pointer)] = value;
    auto r = parse_town_plan(def, c);
    CHECK(!r && r.error() == expect, std::string(pointer) + " -> " + (r ? "accepted" : r.error()) + " (want: " + expect + ")");
}
void room_error(const Catalog &c, const char *pointer, const json &value, const std::string &expect) {
    json def = ROOM;
    def[json::json_pointer(pointer)] = value;
    auto r = parse_room_plan(def, c);
    CHECK(!r && r.error() == expect, std::string(pointer) + " -> " + (r ? "accepted" : r.error()) + " (want: " + expect + ")");
}
} // namespace

int main() {
    auto cat = Catalog::load({CORE});
    CHECK(cat, "core loads: " + cat.error());
    if (!cat) return kbtest::finish();
    const Catalog &c = cat.value();

    Plans plans = load_plans(c);
    for (const auto &e : plans.errors) std::printf("plan error: %s\n", e.c_str());
    CHECK(plans.errors.empty(), "every core plan validates");
    CHECK(plans.towns.size() == 4 && plans.rooms.size() == 3, "core has 4 town plans and 3 room plans");

    auto town = parse_town_plan(TOWN, c);
    auto room = parse_room_plan(ROOM, c);
    CHECK(town, "the base town validates (touching plots are not overlapping): " + town.error());
    CHECK(room, "the base room validates: " + room.error());
    if (town) {
        CHECK(plots_by_size(town.value(), "small").size() == 1 && plots_by_size(town.value(), "small")[0]->id == "a",
              "plots_by_size small");
        CHECK(plots_by_size(town.value(), "medium").empty(), "plots_by_size medium: none");
        CHECK(town->plots[1].baseline == "tavern" && town->plots[0].baseline.empty(), "baseline is optional");
        CHECK(town->streets[0].points.size() == 2 && town->streets[0].width == 2, "a street's points and width");
    }
    if (room) {
        CHECK(anchors(room.value(), "seat").size() == 1 && anchors(room.value(), "counter")[0]->id == "c",
              "anchors by kind");
        CHECK(anchors(room.value(), "bed").empty() && room->anchors[1].facing == 0, "no bed; facing defaults to 0");
    }

    // every named error
    town_error(c, "/format", "kit", "plan t:town: format: must be town_plan");
    town_error(c, "/version", 2, "plan t:town: version: must be 1");
    town_error(c, "/level", 4, "plan t:town: level: must be 1, 2 or 3");
    town_error(c, "/size", json::array({20}), "plan t:town: size: must be [w, d], two positive numbers (metres)");
    town_error(c, "/walls/0/kit", "core:no_such", "plan t:town: walls[0].kit: unknown kit core:no_such");
    town_error(c, "/walls/0/x", 21, "plan t:town: walls[0]: (21, 0) is outside the plan's [0, 20] x [0, 10]");
    town_error(c, "/streets/0/kit", "core:nope", "plan t:town: streets[0].kit: unknown kit core:nope");
    town_error(c, "/streets/0/points/1", json::array({20, 11}),
               "plan t:town: streets[0].points[1]: (20, 11) is outside the plan's [0, 20] x [0, 10]");
    town_error(c, "/streets/0/width", 0, "plan t:town: streets[0].width: must be positive");
    town_error(c, "/plots/1/w", 16, "plan t:town: plots[1] (b): (21, 4) is outside the plan's [0, 20] x [0, 10]");
    town_error(c, "/plots/1/x", 4.5, "plan t:town: plots[1] (b): overlaps plots[0] (a)");
    town_error(c, "/plots/1/size", "huge", "plan t:town: plots[1] (b).size: unknown size huge (small, medium or large)");
    town_error(c, "/plots/1/facing", 45, "plan t:town: plots[1].facing: must be 0, 90, 180 or 270");
    town_error(c, "/plots/1/id", "a", "plan t:town: plots[1].id: duplicate id a (also plots[0])");
    town_error(c, "/plots/1/opens_at", 4, "plan t:town: plots[1].opens_at: must be 1, 2 or 3");
    town_error(c, "/walls/0/opens_at", 0, "plan t:town: walls[0].opens_at: must be 1, 2 or 3");
    {
        json def = TOWN;
        def["plots"][1]["opens_at"] = 3;
        def["streets"][0]["opens_at"] = 2;
        auto r = parse_town_plan(def, c);
        CHECK(r && r.value().plots[0].opens_at == 1 && r.value().plots[1].opens_at == 3 && r.value().streets[0].opens_at == 2 &&
                  r.value().walls[0].opens_at == 1,
              "opens_at is read (default 1)");
    }
    room_error(c, "/building", "", "plan t:room: building: must be a non-empty string");
    room_error(c, "/pieces/0/kit", "core:no_such", "plan t:room: pieces[0].kit: unknown kit core:no_such");
    room_error(c, "/pieces/0/z", -1, "plan t:room: pieces[0]: (1, -1) is outside the plan's [0, 4] x [0, 4]");
    room_error(c, "/anchors/1/x", 5, "plan t:room: anchors[1] (c): (5, 3) is outside the plan's [0, 4] x [0, 4]");
    room_error(c, "/anchors/1/kind", "dance", "plan t:room: anchors[1] (c).kind: unknown kind dance (seat, stand, counter or bed)");
    room_error(c, "/anchors/1/id", "s1", "plan t:room: anchors[1].id: duplicate id s1 (also anchors[0])");

    // determinism
    CHECK(plan_hash("a") == plan_hash("a") && plan_hash("a") != plan_hash("b"), "plan_hash is a function of its bytes");
    std::printf("plan_hash(\"a\") = %llu\n", (unsigned long long)plan_hash("a"));
    CHECK(plan_hash("a") == 9413272369427828315ull, "plan_hash is pinned (FNV-1a + fmix64, checked against Python; no std::hash)");
    std::vector<TownPlan> reversed(plans.towns.rbegin(), plans.towns.rend());
    std::set<std::string> picks;
    bool stable = true;
    for (uint64_t seed = 0; seed < 32; ++seed) {
        const TownPlan *p = pick_plan(plans.towns, 1, "", seed);
        const TownPlan *q = pick_plan(plans.towns, 1, "", seed);
        const TownPlan *r = pick_plan(reversed, 1, "", seed);
        stable &= p && q && r && p == q && p->id == r->id && p->level == 1;
        if (p) picks.insert(p->id);
    }
    CHECK(stable, "same seed -> same level-1 plan, whatever the input order");
    CHECK(picks.size() >= 2, "32 seeds over 3 level-1 plans pick at least two: " + std::to_string(picks.size()));
    const TownPlan *pinned = pick_plan(plans.towns, 1, "", 42);
    std::printf("seed 42 -> %s\n", pinned ? pinned->id.c_str() : "none");
    CHECK(pinned && pinned->id == "core:hamlet_river", "seed 42 picks the pinned plan on every platform");

    bool styled = true;
    for (uint64_t seed = 0; seed < 32; ++seed) {
        const TownPlan *p = pick_plan(plans.towns, 1, "core:plain_stone", seed);
        styled &= p && p->id != "core:hamlet_green";   // that one lists only core:plain_timber
    }
    CHECK(styled, "a style filters out plans that list other styles; a plan with no styles suits all");
    CHECK(pick_plan(plans.towns, 2, "core:plain_stone", 7) && pick_plan(plans.towns, 2, "core:plain_stone", 7)->id ==
              "core:town_walled", "level 2, stone: the walled town");
    CHECK(!pick_plan(plans.towns, 2, "core:plain_timber", 7), "no level-2 plan suits timber: nullptr");
    CHECK(!pick_plan(plans.towns, 3, "", 7), "no level-3 plan: nullptr");
    const RoomPlan *tr = pick_plan(plans.rooms, "tavern", "", 3);
    CHECK(tr && tr->building == "tavern", "a tavern room plan");
    CHECK(pick_plan(plans.rooms, "smithy", "", 3) && pick_plan(plans.rooms, "smithy", "", 3)->id == "core:smithy_floor",
          "the only smithy room");
    CHECK(!pick_plan(plans.rooms, "temple", "", 3), "no temple room: nullptr");
    return kbtest::finish();
}
