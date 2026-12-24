#include "routing.hpp"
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
        city::Point from{0,0},to{5900,5900}; bool custom_to=false;
        for (int i=1;i<argc;++i) {
            std::string key=argv[i];
            if (key=="--help") {
                std::cout<<"city-router [--side 2..500] [--seed uint32] [--queries 1..10000]\n"
                           "            [--repeats 1..100] [--from x,y] [--to x,y] [--out directory]\n";
                return 0;
            }
            if (i+1==argc) throw std::invalid_argument("missing value for "+key);
            std::string value=argv[++i];
            if (key=="--side") side=city::parse_uint(value);
            else if (key=="--seed") seed=city::parse_uint(value);
            else if (key=="--queries") queries=city::parse_uint(value);
            else if (key=="--repeats") repeats=city::parse_uint(value);
            else if (key=="--from") from=city::parse_point(value);
            else if (key=="--to") {to=city::parse_point(value);custom_to=true;}
            else if (key=="--out") directory=value;
            else throw std::invalid_argument("unknown option: "+key);
        }
        if (queries<1||queries>10000||repeats<1||repeats>100)
            throw std::invalid_argument("queries must be 1..10000; repeats 1..100");
        auto graph=city::generate(side,seed);
        if (!custom_to) to={100.0*(side-1),100.0*(side-1)};
        auto start=city::nearest(graph,from),goal=city::nearest(graph,to);
        auto route=city::search(graph,start,goal,true);
        std::filesystem::create_directories(directory);
        auto path=[&](const char* name) {return (std::filesystem::path(directory)/name).string();};
        std::ofstream csv(path("benchmark.csv"));
        csv.exceptions(std::ios::badbit|std::ios::failbit);
        csv<<std::setprecision(17)<<"query,start,goal,dijkstra_us,astar_us,distance,dijkstra_settled,astar_settled,dijkstra_relaxed,astar_relaxed,dijkstra_pushes,astar_pushes\n";
        city::Random random(seed ^ 0x9e3779b9U);
        std::vector<std::pair<std::size_t,std::size_t>> pairs;
        for (std::size_t q=0;q<queries;++q)
            pairs.push_back({random.next()%graph.points.size(),random.next()%graph.points.size()});
        // Warm both code paths on the exact workload before collecting samples.
        for (auto pair:pairs) {
            auto d=city::search(graph,pair.first,pair.second,false);
            auto a=city::search(graph,pair.first,pair.second,true);
            if (!d.found||!a.found||std::abs(d.distance-a.distance)>1e-8*std::max(1.0,d.distance))
                throw std::runtime_error("algorithms disagree during warmup");
        }
        std::vector<double> dt,at;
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
                if (!results[0].found||!results[1].found||std::abs(results[0].distance-results[1].distance)>1e-8*std::max(1.0,results[0].distance))
                    throw std::runtime_error("benchmark distance mismatch");
            }
            for (auto& s:samples) std::sort(s.begin(),s.end());
            auto median=[](const std::vector<double>& s) {auto n=s.size();return n%2?s[n/2]:(s[n/2-1]+s[n/2])/2;};
            dt.push_back(median(samples[0])); at.push_back(median(samples[1]));
            csv<<q<<','<<pairs[q].first<<','<<pairs[q].second<<','<<dt.back()<<','<<at.back()<<','<<results[0].distance<<','<<results[0].settled<<','<<results[1].settled<<','<<results[0].relaxed<<','<<results[1].relaxed<<','<<results[0].pushed<<','<<results[1].pushed<<'\n';
        }
        csv.close();
        city::route_svg(path("route.svg"),graph,route);
        city::chart_svg(path("benchmark.svg"),dt,at);
        std::ofstream coordinates(path("route.csv"));coordinates.exceptions(std::ios::badbit|std::ios::failbit);
        coordinates<<std::setprecision(17)<<"node,x_m,y_m\n";
        for (auto id:route.path) coordinates<<id<<','<<graph.points[id].x<<','<<graph.points[id].y<<'\n';
        coordinates.close();
        double total_d=0,total_a=0;for (double t:dt) total_d+=t;for (double t:at) total_a+=t;
        std::size_t edge_count=0;for (const auto& e:graph.edges) edge_count+=e.size();
        std::ofstream summary(path("summary.txt"));summary.exceptions(std::ios::badbit|std::ios::failbit);
        summary<<std::setprecision(12)<<"City Router v1.0\nSeed: "<<seed<<" (zero maps to RNG state 1)\nGrid side: "<<side
               <<"\nNodes: "<<graph.points.size()<<"\nUndirected edges: "<<edge_count/2
               <<"\nQueries: "<<queries<<"\nRepeats per query: "<<repeats
               <<"\nRequested start: "<<from.x<<','<<from.y<<"\nRequested goal: "<<to.x<<','<<to.y
               <<"\nSnapped start node: "<<start<<" ("<<graph.points[start].x<<','<<graph.points[start].y<<")"
               <<"\nSnapped goal node: "<<goal<<" ("<<graph.points[goal].x<<','<<graph.points[goal].y<<")"
               <<"\nRoute distance (m, between snapped nodes): "<<route.distance
               <<"\nRoute nodes: "<<route.path.size()<<"\nDijkstra mean of query medians (us): "<<total_d/queries
               <<"\nA* mean of query medians (us): "<<total_a/queries
               <<"\nCompiler: "
#ifdef _MSC_VER
               <<"MSVC "<<_MSC_VER
#else
               <<__VERSION__
#endif
               <<"\nTiming includes search allocations and path reconstruction.\n";
        summary.close();
        std::cout<<"Route: "<<route.distance<<" m, "<<route.path.size()<<" nodes\n"
                 <<"Dijkstra: "<<total_d/queries<<" us; A*: "<<total_a/queries<<" us (mean query medians)\n"
                 <<"Wrote summary.txt, route.csv, route.svg, benchmark.csv, benchmark.svg to "<<directory<<'\n';
        return 0;
    } catch (const std::exception& e) {std::cerr<<"Error: "<<e.what()<<'\n';return 1;}
}
