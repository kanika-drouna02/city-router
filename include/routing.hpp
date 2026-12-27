#pragma once
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace city {
struct Point { double x, y; };
constexpr std::size_t no_arc=std::numeric_limits<std::size_t>::max();
struct Edge {
    std::size_t to; double weight;
    std::uint64_t way=0;
    std::size_t segment=0;
    bool forward=true;
    std::size_t id=no_arc;
};
struct Graph {
    std::vector<Point> points;
    std::vector<std::vector<Edge>> edges;
    void connect(std::size_t a, std::size_t b);
};
// Fixed algorithm and conversion, independent of standard-library distributions.
struct Random {
    std::uint32_t state;
    explicit Random(std::uint32_t seed) : state(seed ? seed : 1) {}
    std::uint32_t next();
    double unit();
};
struct Entry { double priority, distance; std::size_t node; };
class Heap {
    std::vector<Entry> data;
    static bool before(const Entry& a, const Entry& b);
public:
    bool empty() const { return data.empty(); }
    void push(Entry entry);
    Entry pop();
};
struct Result {
    bool found = false;
    double distance = 0;
    double cost = 0, duration_s = 0;
    std::vector<std::size_t> path;
    std::vector<std::size_t> arcs;
    std::size_t settled = 0, relaxed = 0, pushed = 0;
};
double distance(Point a, Point b);
Graph generate(std::size_t side, std::uint32_t seed);
std::size_t nearest(const Graph& graph, Point point);
Result search(const Graph& graph, std::size_t start, std::size_t goal, bool astar);
Result search_states(const Graph& graph, const std::vector<std::size_t>& physical,
                     std::size_t start, std::size_t goal, bool astar, double heuristic_per_m=1.0);
std::uint32_t parse_uint(const std::string& text);
Point parse_point(const std::string& text);
void route_svg(const std::string& file, const Graph& graph, const Result& route, bool osm=false, bool fastest=false);
void chart_svg(const std::string& file, const std::vector<double>& dijkstra,
               const std::vector<double>& astar);
}
