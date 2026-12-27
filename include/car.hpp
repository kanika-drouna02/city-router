#pragma once
#include "osm.hpp"

namespace city {
struct CarProfile {double width_m=1.8,height_m=1.6,weight_t=1.5;};
struct CarArc {std::size_t from;Edge edge;bool allowed=true;std::string reason;};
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
};
CarRouter prepare_car(const OsmMap& map,const CarProfile& profile={});
Result search_car(const CarRouter& car,std::size_t start,std::size_t goal,bool astar);
// Independent route replay against patterns and policies, outside timed search.
bool valid_car_route(const CarRouter& car,const Result& route,std::size_t start,std::size_t goal);
}
