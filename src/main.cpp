#include "routing.hpp"
#include "osm.hpp"
#include "car.hpp"
#include "scenario.hpp"
#include "directions.hpp"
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
        std::string profile_name="car",restriction_file;bool custom_profile=false;
        std::string closures_file,traffic_file,objective_name="distance";city::Scenario scenario;
        city::CarProfile profile;
        city::Point from{0,0},to{5900,5900},from_geo{},to_geo{};
        bool custom_to=false,custom_from=false,geo_from=false,geo_to=false,custom_side=false,custom_nodes=false;
        for (int i=1;i<argc;++i) {
            std::string key=argv[i];
            if (key=="--help") {
                std::cout<<"city-router [--side 2..500] [--seed uint32] [--queries 1..10000]\n"
                           "            [--repeats 1..100] [--from x,y] [--to x,y] [--out directory]\n"
                           "OSM mode:   --osm data/jaipur.osm [--nodes 2..250000|all] (default 5000)\n"
                           "            [--from-latlon lat,lon] [--to-latlon lat,lon]\n";
                std::cout<<"            [--profile car|geometry] [--restrictions relations.osm]\n"
                           "            [--car-width meters] [--car-height meters] [--car-weight tonnes]\n";
                std::cout<<"Static car scenarios: [--closures file.csv] [--traffic file.csv]\n"
                           "                      [--objective distance|time] (default distance)\n";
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
            else if (key=="--profile") {profile_name=value;custom_profile=true;}
            else if (key=="--restrictions") restriction_file=value;
            else if (key=="--closures") closures_file=value;
            else if (key=="--traffic") traffic_file=value;
            else if (key=="--objective") objective_name=value;
            else if (key=="--car-width") {profile.width_m=city::parse_point(value+",0").x;custom_profile=true;}
            else if (key=="--car-height") {profile.height_m=city::parse_point(value+",0").x;custom_profile=true;}
            else if (key=="--car-weight") {profile.weight_t=city::parse_point(value+",0").x;custom_profile=true;}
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
        const bool real_map=!osm_file.empty();city::OsmMap imported;city::Graph graph;city::CarRouter car;
        if (profile_name!="car"&&profile_name!="geometry") throw std::invalid_argument("profile must be car or geometry");
        if (!real_map&&(custom_profile||!restriction_file.empty())) throw std::invalid_argument("car profile and restriction options require --osm");
        const bool car_mode=real_map&&profile_name=="car";
        if (objective_name!="distance"&&objective_name!="time") throw std::invalid_argument("objective must be distance or time");
        const auto objective=objective_name=="time"?city::Objective::Time:city::Objective::Distance;
        if (!car_mode&&(!closures_file.empty()||!traffic_file.empty()||objective==city::Objective::Time))
            throw std::invalid_argument("closures, traffic and the time objective require --osm and --profile car");
        if (!closures_file.empty()) {
            std::ifstream file(closures_file);if (!file) throw std::runtime_error("cannot read "+closures_file);
            scenario.closures=city::read_closures(file);
        }
        if (!traffic_file.empty()) {
            std::ifstream file(traffic_file);if (!file) throw std::runtime_error("cannot read "+traffic_file);
            scenario.traffic=city::read_traffic(file);
        }
        if ((!real_map&&(geo_from||geo_to||custom_nodes))||(real_map&&custom_side))
            throw std::invalid_argument("--nodes and --*-latlon require --osm; --side is for generated maps");
        if ((custom_from&&geo_from)||(custom_to&&geo_to))
            throw std::invalid_argument("use either meter or latitude/longitude input per endpoint");
        if (real_map) {
            std::ifstream input(osm_file);if (!input) throw std::runtime_error("cannot read "+osm_file);
            if (restriction_file.empty()&&std::filesystem::path(osm_file).filename()=="jaipur.osm") {
                auto sibling=std::filesystem::path(osm_file).parent_path()/"jaipur-restrictions.osm";
                if (!std::filesystem::exists(sibling)&&car_mode)
                    throw std::runtime_error("Jaipur car mode requires the bundled jaipur-restrictions.osm supplement");
                if (std::filesystem::exists(sibling)) restriction_file=sibling.string();
            }
            std::ifstream restrictions;
            if (!restriction_file.empty()) {restrictions.open(restriction_file);if (!restrictions) throw std::runtime_error("cannot read "+restriction_file);}
            imported=city::read_osm(input,node_limit,{26.919,75.818},restriction_file.empty()?nullptr:&restrictions);
            if (car_mode) car=city::with_scenario(city::prepare_car(imported,profile),scenario,objective);
            graph=std::move(imported.graph);
            if (!custom_from) from=imported.project(geo_from?from_geo:city::Point{26.9113,75.8194});
            if (!custom_to) to=imported.project(geo_to?to_geo:city::Point{26.9239,75.8267});
            std::cout<<"OSM map: "<<graph.points.size()<<" vertices selected from "<<imported.road_nodes
                     <<" road vertices (largest weak component: "<<imported.component_nodes<<")\n";
            if (car_mode) std::cout<<"Car profile: "<<car.applied_rules<<" restrictions applied; "<<car.blocked_nodes
                                  <<" blocked nodes; "<<car.blocked_arcs<<" blocked directed arcs\n";
            if (car_mode) std::cout<<"Frozen scenario: "<<scenario.closures.size()<<" closure rows, "<<scenario.traffic.size()
                                  <<" traffic rows; objective "<<objective_name<<'\n';
        } else {
            graph=city::generate(side,seed);
            if (!custom_to) to={100.0*(side-1),100.0*(side-1)};
        }
        auto start=city::nearest(graph,from),goal=city::nearest(graph,to);
        auto find_route=[&](std::size_t s,std::size_t t,bool astar) {
            return car_mode?city::search_car(car,s,t,astar):city::search(graph,s,t,astar);
        };
        auto route=find_route(start,goal,true);
        if (car_mode&&!city::valid_scenario_route(car,route,start,goal)) throw std::runtime_error("invalid car/scenario route");
        std::filesystem::create_directories(directory);
        auto path=[&](const char* name) {return (std::filesystem::path(directory)/name).string();};
        std::ofstream csv(path("benchmark.csv"));
        csv.exceptions(std::ios::badbit|std::ios::failbit);
        csv<<std::setprecision(17)<<"query,start,goal,dijkstra_us,astar_us,distance,dijkstra_settled,astar_settled,dijkstra_relaxed,astar_relaxed,dijkstra_pushes,astar_pushes,found,cost,cost_unit,travel_time_s,astar_distance_m,astar_travel_time_s\n";
        city::Random random(seed ^ 0x9e3779b9U);
        std::vector<std::pair<std::size_t,std::size_t>> pairs;
        for (std::size_t q=0;q<queries;++q)
            pairs.push_back({random.next()%graph.points.size(),random.next()%graph.points.size()});
        // Warm both code paths on the exact workload before collecting samples.
        auto agree=[](const city::Result& d,const city::Result& a) {
            return d.found==a.found&&(!d.found||std::abs(d.cost-a.cost)<=1e-8*std::max(1.0,d.cost));
        };
        for (auto pair:pairs) {
            auto d=find_route(pair.first,pair.second,false);
            auto a=find_route(pair.first,pair.second,true);
            if (!agree(d,a))
                throw std::runtime_error("algorithms disagree during warmup");
            if (car_mode&&(!city::valid_scenario_route(car,d,pair.first,pair.second)||!city::valid_scenario_route(car,a,pair.first,pair.second)))
                throw std::runtime_error("warmup car route violates rules");
        }
        std::vector<double> dt,at;std::size_t reachable=0;
        for (std::size_t q=0;q<queries;++q) {
            std::vector<double> samples[2]; city::Result results[2];
            auto run=[&](int which) {
                auto begin=std::chrono::steady_clock::now();
                auto r=find_route(pairs[q].first,pairs[q].second,which==1);
                auto end=std::chrono::steady_clock::now();
                if (car_mode&&!city::valid_scenario_route(car,r,pairs[q].first,pairs[q].second))
                    throw std::runtime_error("measured car route violates rules");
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
            csv<<','<<results[0].settled<<','<<results[1].settled<<','<<results[0].relaxed<<','<<results[1].relaxed<<','<<results[0].pushed<<','<<results[1].pushed<<','<<results[0].found<<',';
            if (results[0].found) csv<<results[0].cost;
            csv<<','<<(objective==city::Objective::Time?"s":"m")<<',';
            if (results[0].found&&car_mode) csv<<results[0].duration_s;
            csv<<',';if (results[1].found) csv<<results[1].distance;
            csv<<',';if (results[1].found&&car_mode) csv<<results[1].duration_s;
            csv<<'\n';
        }
        csv.close();
        city::route_svg(path("route.svg"),graph,route,real_map,objective==city::Objective::Time);
        city::chart_svg(path("benchmark.svg"),dt,at);
        std::ofstream coordinates(path("route.csv"));coordinates.exceptions(std::ios::badbit|std::ios::failbit);
        coordinates<<std::setprecision(17)<<"node,x_m,y_m"<<(real_map?",osm_node_id,latitude,longitude":"")<<'\n';
        for (auto id:route.path) {
            coordinates<<id<<','<<graph.points[id].x<<','<<graph.points[id].y;
            if (real_map) coordinates<<','<<imported.osm_ids[id]<<','<<imported.latlon[id].x<<','<<imported.latlon[id].y;
            coordinates<<'\n';
        }
        coordinates.close();
        auto directions=city::make_directions(graph,route,real_map?&imported:nullptr,car_mode?&car:nullptr);
        city::write_directions(directory,directions);
        auto field=[](const std::string& text) {
            std::string quoted="\"";for (char c:text) {quoted+=c;if (c=='\"') quoted+='\"';}return quoted+'\"';
        };
        if (car_mode) {
            std::ofstream rules(path("rules.csv")),barriers(path("barriers.csv")),blocked(path("blocked_arcs.csv")),segments(path("route_edges.csv"));
            for (auto* stream:{&rules,&barriers,&blocked,&segments}) stream->exceptions(std::ios::badbit|std::ios::failbit);
            rules<<"relation_id,status,detail,patterns\n";
            for (const auto& report:car.reports) rules<<report.id<<','<<field(report.status)<<','<<field(report.detail)<<','<<report.patterns<<'\n';
            barriers<<"node,osm_node_id,barrier,allowed,reason\n";
            for (std::size_t i=0;i<graph.points.size();++i) {
                auto tag=imported.node_tags[i].find("barrier");
                if (tag!=imported.node_tags[i].end()||!car.node_reasons[i].empty())
                    barriers<<i<<','<<imported.osm_ids[i]<<','<<field(tag==imported.node_tags[i].end()?"":tag->second)<<','<<car.node_reasons[i].empty()<<','<<field(car.node_reasons[i])<<'\n';
            }
            blocked<<"arc_id,way_id,from_osm_node,to_osm_node,reason\n";
            for (const auto& arc:car.arcs) if (!arc.allowed)
                blocked<<arc.edge.id<<','<<arc.edge.way<<','<<imported.osm_ids[arc.from]<<','<<imported.osm_ids[arc.edge.to]<<','<<field(arc.reason)<<'\n';
            segments<<std::setprecision(17)<<"arc_id,way_id,segment,forward,from_osm_node,to_osm_node,length_m,base_speed_kph,effective_speed_kph,travel_time_s\n";
            for (auto id:route.arcs) {
                const auto& arc=car.arcs[id];
                segments<<id<<','<<arc.edge.way<<','<<arc.edge.segment<<','<<arc.edge.forward<<','<<imported.osm_ids[arc.from]<<','<<imported.osm_ids[arc.edge.to]<<','<<arc.edge.weight
                        <<','<<arc.base_speed_kph<<','<<arc.speed_kph<<','<<arc.time_s<<'\n';
            }
            for (auto* stream:{&rules,&barriers,&blocked,&segments}) stream->close();
            std::ofstream closure_snapshot(path("closures_snapshot.csv")),traffic_snapshot(path("traffic_snapshot.csv")),edges(path("scenario_edges.csv"));
            for (auto* stream:{&closure_snapshot,&traffic_snapshot,&edges}) {stream->exceptions(std::ios::badbit|std::ios::failbit);*stream<<std::setprecision(17);}
            closure_snapshot<<"way_id,segment,direction,reason\n";
            traffic_snapshot<<"way_id,segment,direction,speed_kph,reason\n";
            auto selector=[](const city::Selector& s) {return std::to_string(s.way)+","+(s.segment==city::no_arc?"*":std::to_string(s.segment))+","+s.direction;};
            for (const auto& row:scenario.closures) closure_snapshot<<selector(row.selector)<<','<<field(row.reason)<<'\n';
            for (const auto& row:scenario.traffic) traffic_snapshot<<selector(row.selector)<<','<<row.speed_kph<<','<<field(row.reason)<<'\n';
            edges<<"arc_id,way_id,segment,direction,from_osm_node,to_osm_node,profile_allowed,closed,allowed,length_m,base_speed_kph,requested_speed_kph,effective_speed_kph,travel_time_s,speed_source,blocked_reason\n";
            for (const auto& arc:car.arcs) {
                edges<<arc.edge.id<<','<<arc.edge.way<<','<<arc.edge.segment<<','<<(arc.edge.forward?"forward":"backward")<<','
                     <<imported.osm_ids[arc.from]<<','<<imported.osm_ids[arc.edge.to]<<','<<arc.profile_allowed<<','<<arc.closed<<','<<arc.allowed<<','
                     <<arc.edge.weight<<','<<arc.base_speed_kph<<',';
                if (arc.requested_speed_kph>0) edges<<arc.requested_speed_kph;
                edges<<','<<arc.speed_kph<<',';if (arc.allowed) edges<<arc.time_s;
                edges<<','<<field(arc.speed_source)<<','<<field(arc.reason)<<'\n';
            }
            for (auto* stream:{&closure_snapshot,&traffic_snapshot,&edges}) stream->close();
        }
        double total_d=0,total_a=0;for (double t:dt) total_d+=t;for (double t:at) total_a+=t;
        std::size_t edge_count=0;for (const auto& e:graph.edges) edge_count+=e.size();
        std::ofstream summary(path("summary.txt"));summary.exceptions(std::ios::badbit|std::ios::failbit);
        summary<<std::setprecision(12)<<"City Router v1.5\nSeed: "<<seed<<" (zero maps to RNG state 1)\n";
        summary<<"Direction instructions: "<<directions.maneuvers.size()<<"\nDirection reports: "<<directions.warnings.size()
               <<"\nDirections: static route; no live location, lane guidance or automatic rerouting\n";
        summary<<"Objective: "<<objective_name<<"\nCost unit: "<<(objective==city::Objective::Time?"seconds":"meters")<<'\n';
        if (real_map) {
            summary<<"Dataset: "<<osm_file<<"\nSource OSM nodes: "<<imported.source_nodes<<"\nSource OSM ways: "<<imported.source_ways
                   <<"\nSource accepted road vertices: "<<imported.road_nodes<<"\nLargest weak component: "<<imported.component_nodes
                   <<"\nRequested node cap: "<<(node_limit==0?"all":std::to_string(node_limit))
                   <<"\nSelection: "<<(node_limit==0?"all supported road vertices, including disconnected components":"road-distance subset of largest weak component")
                   <<"\nProjection origin lat,lon: "<<imported.origin.x<<','<<imported.origin.y
                   <<"\nCoordinates: x east, y north, approximate local meters\nRoad directions: OSM oneway and roundabout tags\n"
                   <<"Attribution: (c) OpenStreetMap contributors, ODbL 1.0, https://www.openstreetmap.org/copyright\n";
        } else summary<<"Dataset: generated\nGrid side: "<<side<<"\nUndirected edges: "<<edge_count/2<<'\n';
        if (real_map) summary<<"Profile: "<<profile_name<<"\nRestriction supplement: "<<(restriction_file.empty()?"none":restriction_file)
                             <<"\nSource restriction relations: "<<imported.restrictions.size()<<'\n';
        if (car_mode) summary<<"Car width/height/weight (m,m,t): "<<profile.width_m<<','<<profile.height_m<<','<<profile.weight_t
            <<"\nApplied restrictions: "<<car.applied_rules<<"\nCar-exempt restrictions: "<<car.excepted_rules
            <<"\nInactive restriction reports: "<<car.reports.size()-car.applied_rules-car.excepted_rules
            <<"\nRestriction patterns: "<<car.patterns.size()<<"\nRouting states: "<<car.states.points.size()
            <<"\nBarrier-tagged nodes: "<<car.barrier_nodes<<"\nBlocked nodes: "<<car.blocked_nodes<<"\nBlocked directed arcs: "<<car.blocked_arcs
            <<"\nAllowed directed arcs: "<<car.arcs.size()-car.blocked_arcs
            <<"\nPolicy: generic through-car; ambiguous barriers and unsupported access/dimensions are blocked\n";
        if (car_mode) summary<<"Scenario: static manual/simulated inputs; frozen before warmup\nClosures input: "<<(closures_file.empty()?"none":closures_file)
            <<"\nTraffic input: "<<(traffic_file.empty()?"none":traffic_file)<<"\nClosure rows: "<<scenario.closures.size()<<"\nTraffic rows: "<<scenario.traffic.size()
            <<"\nScenario-selected closed arcs: "<<car.closure_arcs<<"\nScenario-selected speed arcs: "<<car.speed_arcs
            <<"\nSpeed requests capped to baseline: "<<car.clamped_speed_arcs<<"\nA* heuristic cost per meter: "<<car.heuristic_per_m
            <<"\nTravel times use assumed class speeds capped by supported numeric OSM maxspeed; not live traffic.\n";
        summary<<"Nodes: "<<graph.points.size()<<"\nDirected arcs: "<<edge_count
               <<"\nQueries: "<<queries<<"\nRepeats per query: "<<repeats
               <<"\nReachable benchmark queries: "<<reachable<<"\nUnreachable benchmark queries: "<<queries-reachable
               <<"\nRequested start: "<<from.x<<','<<from.y<<"\nRequested goal: "<<to.x<<','<<to.y
               <<"\nSnapped start node: "<<start<<" ("<<graph.points[start].x<<','<<graph.points[start].y<<")"
               <<"\nSnapped goal node: "<<goal<<" ("<<graph.points[goal].x<<','<<graph.points[goal].y<<")"
               <<"\nStart snap gap (m): "<<city::distance(from,graph.points[start])
               <<"\nGoal snap gap (m): "<<city::distance(to,graph.points[goal])
               <<"\nRoute found: "<<route.found<<"\nRoute distance (m, between snapped nodes): "<<route.distance
               <<"\nRoute objective cost: "<<route.cost;
        if (car_mode) summary<<"\nRoute modeled travel time (s): "<<route.duration_s;
        summary
               <<"\nRoute nodes: "<<route.path.size()<<"\nDijkstra mean of query medians (us): "<<total_d/queries
               <<"\nA* mean of query medians (us): "<<total_a/queries
               <<"\nCompiler: "
#ifdef _MSC_VER
               <<"MSVC "<<_MSC_VER
#else
               <<__VERSION__
#endif
               <<"\nTiming includes search allocations and path reconstruction; excludes scenario preparation and route replay.\n";
        if (real_map) {
            auto lo=imported.latlon[0],hi=lo;
            for (auto p:imported.latlon) {lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);}
            summary<<"Selected latitude range: "<<lo.x<<" .. "<<hi.x<<"\nSelected longitude range: "<<lo.y<<" .. "<<hi.y
                   <<"\nSnapped start lat,lon: "<<imported.latlon[start].x<<','<<imported.latlon[start].y
                   <<"\nSnapped goal lat,lon: "<<imported.latlon[goal].x<<','<<imported.latlon[goal].y<<'\n';
        }
        summary.close();
        if (route.found) {
            std::cout<<"Route: "<<route.distance<<" m, "<<route.path.size()<<" nodes";
            if (car_mode) std::cout<<", "<<route.duration_s/60<<" modeled min";
            std::cout<<'\n';
        }
        else std::cout<<"No directed route between the snapped endpoints.\n";
        std::cout
                 <<"Dijkstra: "<<total_d/queries<<" us; A*: "<<total_a/queries<<" us (mean query medians)\n"
                 <<"Wrote summary.txt, route.csv, route.svg, benchmark.csv, benchmark.svg to "<<directory<<'\n';
        if (car_mode) std::cout<<"Car/scenario audits: rules.csv, barriers.csv, blocked_arcs.csv, route_edges.csv, scenario_edges.csv, closures_snapshot.csv, traffic_snapshot.csv\n";
        std::cout<<"Directions: directions.txt, directions.csv, directions.svg, directions_warnings.csv (no live location)\n";
        return 0;
    } catch (const std::exception& e) {std::cerr<<"Error: "<<e.what()<<'\n';return 1;}
}
