#pragma once
#include "car.hpp"

namespace city {
struct Selector {
    std::uint64_t way=0;
    std::size_t segment=no_arc; // no_arc selects all segments of a way
    std::string direction="both";
};
struct Closure {Selector selector;std::string reason;std::size_t row=0;};
struct Traffic {Selector selector;double speed_kph=0;std::string reason;std::size_t row=0;};
struct Scenario {std::vector<Closure> closures;std::vector<Traffic> traffic;};
std::vector<Closure> read_closures(std::istream& input);
std::vector<Traffic> read_traffic(std::istream& input);
// Initialize fixed baseline class speeds, capped by supported numeric maxspeed.
void initialize_speed_model(CarRouter& car,const OsmMap& map);
// Compile once before warmup. An existing scenario cannot be applied twice.
CarRouter with_scenario(const CarRouter& baseline,const Scenario& scenario,Objective objective);
bool valid_scenario_route(const CarRouter& car,const Result& route,std::size_t start,std::size_t goal);
}
