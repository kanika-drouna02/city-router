#pragma once
#include "osm.hpp"

namespace city {
enum class Objective {Distance,Time};
struct CarProfile {double width_m=1.8,height_m=1.6,weight_t=1.5;};
struct CarArc {
    std::size_t from;Edge edge;bool allowed=true;std::string reason;
    bool profile_allowed=true,closed=false;
    double base_speed_kph=0,speed_kph=0,time_s=0,requested_speed_kph=0;
    std::string speed_source;
};
struct RulePattern {std::uint64_t relation;bool only;std::vector<std::size_t> arcs;};
struct RuleReport {std::uint64_t id;std::string status,detail;std::size_t patterns=0;};
struct CarRouter {
    Graph states;
    std::vector<std::size_t> physical;
    std::vector<CarArc> arcs;
    std::vector<RulePattern> patterns;
    std::vector<RuleReport> reports;
    std::vector<std::string> node_reasons;
    std::size_t barrier_nodes=0,blocked_nodes=0,blocked_arcs=0,applied_rules=0,excepted_rules=0;
    CarProfile profile;
    Objective objective=Objective::Distance;
    double heuristic_per_m=1.0;
    bool scenario_applied=false;
    std::size_t closure_arcs=0,speed_arcs=0,clamped_speed_arcs=0;
};
CarRouter prepare_car(const OsmMap& map,const CarProfile& profile={});
Result search_car(const CarRouter& car,std::size_t start,std::size_t goal,bool astar);
// Independent route replay against patterns and policies, outside timed search.
bool valid_car_route(const CarRouter& car,const Result& route,std::size_t start,std::size_t goal);
}
