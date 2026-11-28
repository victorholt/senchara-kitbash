// town_layout.hpp -- grow a town from a layout (its intent, core/plans.hpp `TownLayout`), a site (what the world says
// about the place: arriving roads, a river or a coast, a rise) and a seed: lopsided polygon walls, wandering streets
// from the gates to the square, plots packed along the streets and facing them at any angle (docs/plans.md).
// Deterministic for (layout, site, seed) on every platform: a fixed PRNG, own sin/cos/atan2 from + - * / and sqrt
// (libm's differ in the last bit between platforms), no FP contraction (CMakeLists), no unordered containers.
#pragma once
#include "core/plans.hpp"

namespace kitbash {

using Point = std::array<double, 2>;   // [x, z] metres

/// What the world says about a town's place. Bearings in the `facing` sense (0 = -z, 90 = +x, 180 = +z, 270 = -x).
struct Site {
    std::vector<double> roads;   // bearings roads arrive from; each gets a gate (none: the layout's gates)
    std::vector<Point> river;    // a polyline crossing the plan (empty: none)
    double river_width = 0;
    std::vector<Point> coast;    // a shoreline polyline (empty: none) ...
    double coast_water = 0;      // ... and the bearing of the sea's side
    bool has_rise = false;
    double rise = 0;             // the uphill bearing: the keep's side
};

struct Bridge { std::string kit; Point a{}, b{}; double width = 0; int opens_at = 1; };   // a main street over the river, a -> b

/// A plot grown along a street: its centre, `w` along the street (frontage), `d` back from it, and `facing` in degrees
/// (any angle; 0 = its front looks toward -z, 90 = +x) -- the front looks at its street.
struct GrownPlot {
    std::string id, size, baseline;   // baseline "" = a free plot; "harbour" = a quay plot on a coast's water side
    double x = 0, z = 0, w = 0, d = 0, facing = 0;
    int opens_at = 1;
    std::array<Point, 4> corners() const;   // front-left, front-right, back-right, back-left
};

/// A walled ring the generator could not close (it would leave the plan, or come within 8 m of the ring inside):
/// left out whole, never a fragment, and said so here.
struct DroppedRing { int opens_at = 1; std::string reason; };

struct GrownTown {
    std::string id;
    double w = 0, d = 0;
    double square_x = 0, square_z = 0, square_r = 0;   // the square may move off the water (site)
    std::vector<PlacedKit> walls;    // segments / gates: origin at the piece's start, local +x along the wall
                                     // (rotation about +Y, degrees); towers centred on a joint
    std::vector<PlacedKit> yard;     // the keep's yard wall (a `yard` baseline), like `walls`, opening with the keep:
                                     // a closed rectangle round the keep's plot 8 m inside the core wall, or, where it
                                     // would come closer, its sides run on back to the core wall and share that run
    bool yard_merged = false;        // the second form
    std::vector<Street> streets;     // main streets first (each arriving road), then wall fragments, radials, lanes, quays
    std::vector<Bridge> bridges;
    std::vector<GrownPlot> plots;    // baselines first, then the free and harbour plots by opens_at
    std::vector<std::string> missing;   // ids of the layout's baselines that found no room (left out)
    std::vector<DroppedRing> dropped_rings;   // walled rings left out whole
};

/// A site JSON -> a Site: `{ "roads": [180, 75], "river": { "points": [[x, z], ...], "width": 10 },
/// "coast": { "points": [[x, z], ...], "water": 90 }, "rise": 0 }`, every key optional.
Result<Site> parse_site(const nlohmann::json &def);

/// The town grown from `layout` on `site` with `seed`.
GrownTown grow_town(const TownLayout &layout, const Site &site, uint64_t seed);

/// The grown town as JSON (numbers rounded to millimetres; the same bytes for the same inputs on every platform).
nlohmann::json town_json(const GrownTown &town);

} // namespace kitbash
