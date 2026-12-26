#include "routing.hpp"
#include "osm.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <utility>

int main(int argc,char** argv) {
    try {
        std::size_t side=60,queries=100,repeats=5;
        std::uint32_t seed=42;
        std::string directory="results";
        std::string osm_file;std::size_t node_limit=5000;
        city::Point from{0,0},to{5900,5900},from_geo{},to_geo{};
        bool custom_to=false,custom_from=false,geo_from=false,geo_to=false,custom_side=false,custom_nodes=false;
        for (int i=1;i<argc;++i) {
            std::string key=argv[i];
            if (key=="--help") {
                std::cout<<"city-router [--side 2..500] [--seed uint32] [--queries 1..10000]\n"
                           "            [--repeats 1..100] [--from x,y] [--to x,y] [--out directory]\n"
                           "OSM mode:   --osm data/jaipur.osm [--nodes 2..250000|all] (default 5000)\n"
                           "            [--from-latlon lat,lon] [--to-latlon lat,lon]\n";
                return 0;
            }
            if (i+1==argc) throw std::invalid_argument("missing value for "+key);
            std::string value=argv[++i];
            if (key=="--side") {side=city::parse_uint(value);custom_side=true;}
            else if (key=="--seed") seed=city::parse_uint(value);
            else if (key=="--queries") queries=city::parse_uint(value);
            else if (key=="--repeats") repeats=city::parse_uint(value);
            else if (key=="--from") {from=city::parse_point(value);custom_from=true;}
            else if (key=="--to") {to=city::parse_point(value);custom_to=true;}
            else if (key=="--osm") osm_file=value;
            else if (key=="--nodes") {
                node_limit=value=="all"?0:city::parse_uint(value);custom_nodes=true;
                if (node_limit==0&&value!="all") throw std::invalid_argument("use --nodes all, or a node cap of 2..250000");
            }
            else if (key=="--from-latlon") {from_geo=city::parse_point(value);geo_from=true;}
            else if (key=="--to-latlon") {to_geo=city::parse_point(value);geo_to=true;}
            else if (key=="--out") directory=value;
            else throw std::invalid_argument("unknown option: "+key);
        }
        if (queries<1||queries>10000||repeats<1||repeats>100)
            throw std::invalid_argument("queries must be 1..10000; repeats 1..100");
        const bool real_map=!osm_file.empty();city::OsmMap imported;city::Graph graph;
        if ((!real_map&&(geo_from||geo_to||custom_nodes))||(real_map&&custom_side))
            throw std::invalid_argument("--nodes and --*-latlon require --osm; --side is for generated maps");
        if ((custom_from&&geo_from)||(custom_to&&geo_to))
            throw std::invalid_argument("use either meter or latitude/longitude input per endpoint");
        if (real_map) {
            std::ifstream input(osm_file);if (!input) throw std::runtime_error("cannot read "+osm_file);
            imported=city::read_osm(input,node_limit);graph=std::move(imported.graph);
            if (!custom_from) from=imported.project(geo_from?from_geo:city::Point{26.9113,75.8194});
            if (!custom_to) to=imported.project(geo_to?to_geo:city::Point{26.9239,75.8267});
            std::cout<<"OSM map: "<<graph.points.size()<<" vertices selected from "<<imported.road_nodes
                     <<" road vertices (largest weak component: "<<imported.component_nodes<<")\n";
        } else {
            graph=city::generate(side,seed);
            if (!custom_to) to={100.0*(side-1),100.0*(side-1)};
        }
        auto start=city::nearest(graph,from),goal=city::nearest(graph,to);
        auto route=city::search(graph,start,goal,true);
        std::filesystem::create_directories(directory);
        auto path=[&](const char* name) {return (std::filesystem::path(directory)/name).string();};
        std::ofstream csv(path("benchmark.csv"));
        csv.exceptions(std::ios::badbit|std::ios::failbit);
        csv<<std::setprecision(17)<<"query,start,goal,dijkstra_us,astar_us,distance,dijkstra_settled,astar_settled,dijkstra_relaxed,astar_relaxed,dijkstra_pushes,astar_pushes,found\n";
        city::Random random(seed ^ 0x9e3779b9U);
        std::vector<std::pair<std::size_t,std::size_t>> pairs;
        for (std::size_t q=0;q<queries;++q)
            pairs.push_back({random.next()%graph.points.size(),random.next()%graph.points.size()});
        // Warm both code paths on the exact workload before collecting samples.
        auto agree=[](const city::Result& d,const city::Result& a) {
            return d.found==a.found&&(!d.found||std::abs(d.distance-a.distance)<=1e-8*std::max(1.0,d.distance));
        };
        for (auto pair:pairs) {
            auto d=city::search(graph,pair.first,pair.second,false);
            auto a=city::search(graph,pair.first,pair.second,true);
            if (!agree(d,a))
                throw std::runtime_error("algorithms disagree during warmup");
        }
        std::vector<double> dt,at;std::size_t reachable=0;
        for (std::size_t q=0;q<queries;++q) {
            std::vector<double> samples[2]; city::Result results[2];
            auto run=[&](int which) {
                auto begin=std::chrono::steady_clock::now();
                auto r=city::search(graph,pairs[q].first,pairs[q].second,which==1);
                auto end=std::chrono::steady_clock::now();
                samples[which].push_back(std::chrono::duration<double,std::micro>(end-begin).count());
                results[which]=std::move(r);
            };
            for (std::size_t rep=0;rep<repeats;++rep) {
                int first=static_cast<int>((q+rep)%2);run(first);run(1-first);
                if (!agree(results[0],results[1]))
                    throw std::runtime_error("benchmark distance mismatch");
            }
            for (auto& s:samples) std::sort(s.begin(),s.end());
            auto median=[](const std::vector<double>& s) {auto n=s.size();return n%2?s[n/2]:(s[n/2-1]+s[n/2])/2;};
            dt.push_back(median(samples[0])); at.push_back(median(samples[1]));
            if (results[0].found) ++reachable;
            csv<<q<<','<<pairs[q].first<<','<<pairs[q].second<<','<<dt.back()<<','<<at.back()<<',';
            if (results[0].found) csv<<results[0].distance;
            csv<<','<<results[0].settled<<','<<results[1].settled<<','<<results[0].relaxed<<','<<results[1].relaxed<<','<<results[0].pushed<<','<<results[1].pushed<<','<<results[0].found<<'\n';
        }
        csv.close();
        city::route_svg(path("route.svg"),graph,route,real_map);
        city::chart_svg(path("benchmark.svg"),dt,at);
        std::ofstream coordinates(path("route.csv"));coordinates.exceptions(std::ios::badbit|std::ios::failbit);
        coordinates<<std::setprecision(17)<<"node,x_m,y_m"<<(real_map?",osm_node_id,latitude,longitude":"")<<'\n';
        for (auto id:route.path) {
            coordinates<<id<<','<<graph.points[id].x<<','<<graph.points[id].y;
            if (real_map) coordinates<<','<<imported.osm_ids[id]<<','<<imported.latlon[id].x<<','<<imported.latlon[id].y;
            coordinates<<'\n';
        }
        coordinates.close();
        double total_d=0,total_a=0;for (double t:dt) total_d+=t;for (double t:at) total_a+=t;
        std::size_t edge_count=0;for (const auto& e:graph.edges) edge_count+=e.size();
        std::ofstream summary(path("summary.txt"));summary.exceptions(std::ios::badbit|std::ios::failbit);
        summary<<std::setprecision(12)<<"City Router v1.2\nSeed: "<<seed<<" (zero maps to RNG state 1)\n";
        if (real_map) {
            summary<<"Dataset: "<<osm_file<<"\nSource OSM nodes: "<<imported.source_nodes<<"\nSource OSM ways: "<<imported.source_ways
                   <<"\nSource accepted road vertices: "<<imported.road_nodes<<"\nLargest weak component: "<<imported.component_nodes
                   <<"\nRequested node cap: "<<(node_limit==0?"all":std::to_string(node_limit))
                   <<"\nSelection: "<<(node_limit==0?"all supported road vertices, including disconnected components":"road-distance subset of largest weak component")
                   <<"\nProjection origin lat,lon: "<<imported.origin.x<<','<<imported.origin.y
                   <<"\nCoordinates: x east, y north, approximate local meters\nRoad directions: OSM oneway and roundabout tags\n"
                   <<"Attribution: (c) OpenStreetMap contributors, ODbL 1.0, https://www.openstreetmap.org/copyright\n";
        } else summary<<"Dataset: generated\nGrid side: "<<side<<"\nUndirected edges: "<<edge_count/2<<'\n';
        summary<<"Nodes: "<<graph.points.size()<<"\nDirected arcs: "<<edge_count
               <<"\nQueries: "<<queries<<"\nRepeats per query: "<<repeats
               <<"\nReachable benchmark queries: "<<reachable<<"\nUnreachable benchmark queries: "<<queries-reachable
               <<"\nRequested start: "<<from.x<<','<<from.y<<"\nRequested goal: "<<to.x<<','<<to.y
               <<"\nSnapped start node: "<<start<<" ("<<graph.points[start].x<<','<<graph.points[start].y<<")"
               <<"\nSnapped goal node: "<<goal<<" ("<<graph.points[goal].x<<','<<graph.points[goal].y<<")"
               <<"\nStart snap gap (m): "<<city::distance(from,graph.points[start])
               <<"\nGoal snap gap (m): "<<city::distance(to,graph.points[goal])
               <<"\nRoute found: "<<route.found<<"\nRoute distance (m, between snapped nodes): "<<route.distance
               <<"\nRoute nodes: "<<route.path.size()<<"\nDijkstra mean of query medians (us): "<<total_d/queries
               <<"\nA* mean of query medians (us): "<<total_a/queries
               <<"\nCompiler: "
#ifdef _MSC_VER
               <<"MSVC "<<_MSC_VER
#else
               <<__VERSION__
#endif
               <<"\nTiming includes search allocations and path reconstruction.\n";
        if (real_map) {
            auto lo=imported.latlon[0],hi=lo;
            for (auto p:imported.latlon) {lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);}
            summary<<"Selected latitude range: "<<lo.x<<" .. "<<hi.x<<"\nSelected longitude range: "<<lo.y<<" .. "<<hi.y
                   <<"\nSnapped start lat,lon: "<<imported.latlon[start].x<<','<<imported.latlon[start].y
                   <<"\nSnapped goal lat,lon: "<<imported.latlon[goal].x<<','<<imported.latlon[goal].y<<'\n';
        }
        summary.close();
        if (route.found) std::cout<<"Route: "<<route.distance<<" m, "<<route.path.size()<<" nodes\n";
        else std::cout<<"No directed route between the snapped endpoints.\n";
        std::cout
                 <<"Dijkstra: "<<total_d/queries<<" us; A*: "<<total_a/queries<<" us (mean query medians)\n"
                 <<"Wrote summary.txt, route.csv, route.svg, benchmark.csv, benchmark.svg to "<<directory<<'\n';
        return 0;
    } catch (const std::exception& e) {std::cerr<<"Error: "<<e.what()<<'\n';return 1;}
}
