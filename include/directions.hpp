#pragma once
#include "car.hpp"

namespace city {
struct Maneuver {
    std::size_t number=0, route_index=0, node=0;
    std::uint64_t way=0, osm_node=0;
    std::string kind, road, instruction, detail;
    double at_m=0, distance_m=0, duration_s=0, angle_deg=0;
    Point latlon{};
    unsigned exit_number=0;
};
struct DirectionWarning {
    std::string code, detail;
    std::size_t route_index=no_arc;
};
struct Directions {
    bool found=false, has_time=false, geographical=false;
    double distance_m=0, duration_s=0;
    std::vector<Maneuver> maneuvers;
    std::vector<DirectionWarning> warnings;
};
// Positive angles mean left, negative angles right, in east/north coordinates.
std::string turn_kind(double angle_degrees);
// Post-processing only: never changes a route or runs inside benchmark timing.
Directions make_directions(const Graph& graph,const Result& route,
                           const OsmMap* map=nullptr,const CarRouter* car=nullptr);
// Writes directions.txt/.csv, directions_warnings.csv, and directions.svg.
// Reads the existing route.svg to preserve its map projection and appearance.
void write_directions(const std::string& directory,const Directions& directions);
}
