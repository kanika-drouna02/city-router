#pragma once
#include "routing.hpp"
#include <istream>

namespace city {
// Geographical inputs use Point{x=latitude, y=longitude}, in degrees.
struct OsmMap {
    Graph graph;
    std::vector<std::uint64_t> osm_ids;
    std::vector<Point> latlon;
    Point origin{26.919,75.818};
    std::size_t source_nodes=0, source_ways=0, road_nodes=0, component_nodes=0;
    Point project(Point coordinate) const;
};
// OSM 0.6 XML node/way subset, not PBF. No network calls.
// Retains up to node_limit vertices nearest the centre by undirected road distance
// within the largest weak component. Original road directions are preserved.
// node_limit=0 retains every supported road vertex, including other components.
OsmMap read_osm(std::istream& input, std::size_t node_limit=5000,
                Point centre={26.919,75.818});
}
