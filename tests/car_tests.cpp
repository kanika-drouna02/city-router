#include "car.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>

static void check(bool ok,const char* message) {if (!ok) throw std::runtime_error(message);}
template<class F> static void rejects(F f) {bool thrown=false;try {f();}catch(const std::exception&) {thrown=true;}check(thrown,"expected car rule rejection");}
static std::size_t node(const city::OsmMap& map,std::uint64_t id) {
    auto it=std::find(map.osm_ids.begin(),map.osm_ids.end(),id);check(it!=map.osm_ids.end(),"fixture node missing");
    return static_cast<std::size_t>(it-map.osm_ids.begin());
}
static const std::string nodes=R"(
<node id='1' lat='26.919' lon='75.818'/><node id='2' lat='26.919' lon='75.819'/>
<node id='3' lat='26.919' lon='75.820'>NODETAGS</node>
<node id='4' lat='26.921' lon='75.819'/><node id='5' lat='26.919' lon='75.821'/>
<node id='6' lat='26.920' lon='75.821'/>)";
static const std::string ways=R"(
<way id='10'><nd ref='1'/><nd ref='2'/><tag k='highway' v='residential'/><tag k='oneway' v='yes'/></way>
<way id='20'><nd ref='2'/><nd ref='3'/><nd ref='5'/><tag k='highway' v='residential'/><tag k='oneway' v='yes'/></way>
<way id='30'><nd ref='5'/><nd ref='6'/><tag k='highway' v='residential'/><tag k='oneway' v='yes'/></way>
<way id='40'><nd ref='2'/><nd ref='4'/><nd ref='6'/><tag k='highway' v='residential'/><tag k='oneway' v='yes'/></way>
<way id='50'><nd ref='3'/><nd ref='4'/><tag k='highway' v='residential'/><tag k='oneway' v='yes'/></way>)";
static std::string rule(const std::string& kind,const std::string& via,const std::string& extra="",std::uint64_t from=10,std::uint64_t to=30) {
    return "<relation id='99'><member type='way' role='from' ref='"+std::to_string(from)+"'/>"+via+
        "<member type='way' role='to' ref='"+std::to_string(to)+"'/><tag k='type' v='restriction'/><tag k='restriction' v='"+kind+"'/>"+extra+"</relation>";
}
static city::OsmMap fixture(const std::string& restriction="",const std::string& node_tags="",const std::string& road_ways=ways) {
    auto ns=nodes;ns.replace(ns.find("NODETAGS"),8,node_tags);
    std::istringstream input("<osm version='0.6'>"+ns+road_ways+restriction+"</osm>");return city::read_osm(input,0);
}
static city::Result route(const city::OsmMap& map,const city::CarRouter& car,std::uint64_t a,std::uint64_t b,bool astar=true) {
    auto s=node(map,a),t=node(map,b);auto r=city::search_car(car,s,t,astar);
    check(city::valid_car_route(car,r,s,t),"car route replay failed");return r;
}
// Independent finite-history oracle: enumerate bounded suffixes and solve by
// repeated Bellman-Ford relaxation, without the production prefix automaton/heap.
static void oracle(const city::OsmMap& map,const city::CarRouter& car) {
    std::size_t keep=0;for (const auto& p:car.patterns) keep=std::max(keep,p.arcs.size()-1);
    using Key=std::pair<std::size_t,std::vector<std::size_t>>;
    std::map<Key,std::size_t> ids;std::vector<Key> states;std::vector<std::vector<std::pair<std::size_t,double>>> edges;
    auto add=[&](const Key& key) {auto it=ids.find(key);if (it!=ids.end()) return it->second;auto id=states.size();ids.emplace(key,id);states.push_back(key);edges.emplace_back();return id;};
    auto n=map.graph.points.size();for (std::size_t i=0;i<n;++i) add({i,{}});
    auto legal=[&](const std::vector<std::size_t>& history,std::size_t next) {
        std::map<std::pair<std::uint64_t,std::vector<std::size_t>>,std::vector<std::size_t>> choices;
        for (const auto& p:car.patterns) {
            auto length=p.arcs.size();
            if (!p.only) {
                if (p.arcs.back()==next&&history.size()+1>=length&&std::equal(p.arcs.begin(),p.arcs.end()-1,history.end()-static_cast<std::ptrdiff_t>(length-1))) return false;
            } else for (std::size_t k=1;k<length&&k<=history.size();++k)
                if (std::equal(p.arcs.begin(),p.arcs.begin()+static_cast<std::ptrdiff_t>(k),history.end()-static_cast<std::ptrdiff_t>(k))) {
                    std::vector<std::size_t> prefix(p.arcs.begin(),p.arcs.begin()+static_cast<std::ptrdiff_t>(k));choices[{p.relation,prefix}].push_back(p.arcs[k]);
                }
        }
        for (const auto& item:choices) if (std::find(item.second.begin(),item.second.end(),next)==item.second.end()) return false;
        return true;
    };
    for (std::size_t s=0;s<states.size();++s) {
        auto key=states[s];
        for (auto e:map.graph.edges[key.first]) if (car.arcs[e.id].allowed&&legal(key.second,e.id)) {
            auto history=key.second;history.push_back(e.id);if (history.size()>keep) history.erase(history.begin());
            auto next=add({e.to,history});edges[s].push_back({next,e.weight});
        }
        check(states.size()<10000,"oracle fixture exploded");
    }
    for (std::size_t source=0;source<n;++source) {
        std::vector<double> d(states.size(),std::numeric_limits<double>::infinity());d[source]=0;
        for (std::size_t pass=0;pass<states.size();++pass) {
            bool changed=false;
            for (std::size_t s=0;s<states.size();++s) for (auto e:edges[s]) if (d[s]+e.second<d[e.first]) {d[e.first]=d[s]+e.second;changed=true;}
            if (!changed) break;
        }
        for (std::size_t goal=0;goal<n;++goal) for (bool astar:{false,true}) {
            double expected=std::numeric_limits<double>::infinity();
            for (std::size_t s=0;s<states.size();++s) if (states[s].first==goal) expected=std::min(expected,d[s]);
            if (!car.node_reasons[source].empty()||!car.node_reasons[goal].empty()) expected=std::numeric_limits<double>::infinity();
            auto actual=city::search_car(car,source,goal,astar);
            check(actual.found==std::isfinite(expected),"history oracle reachability");
            if (actual.found) check(std::abs(actual.distance-expected)<1e-8,"history oracle shortest distance");
            check(city::valid_car_route(car,actual,source,goal),"oracle route replay");
        }
    }
}
int main(int argc,char** argv) {
    try {
        const std::string via_node="<member type='node' ref='2' role='via'/>";
        const std::string via_way="<member type='way' ref='20' role='via'/>";
        auto base=fixture();auto simple=city::prepare_car(base);auto baseline=route(base,simple,1,6);
        check(baseline.found&&baseline.path==std::vector<std::size_t>({node(base,1),node(base,2),node(base,3),node(base,5),node(base,6)}),"fixture baseline");
        auto forbidden=fixture(rule("no_right_turn",via_node,"",10,20));auto no=city::prepare_car(forbidden);
        auto detour=route(forbidden,no,1,6);check(detour.found&&detour.distance>baseline.distance,"via-node prohibited turn detour");oracle(forbidden,no);
        auto only_map=fixture(rule("only_straight_on",via_node,"",10,20));auto only=city::prepare_car(only_map);
        auto forced=route(only_map,only,1,4);check(forced.found&&forced.path.size()==4,"only turn rejects cheaper exit");oracle(only_map,only);
        auto overlapping=rule("no_right_turn","<member type='node' ref='3' role='via'/>","",20,50);
        overlapping.replace(overlapping.find("id='99'"),std::string("id='99'").size(),"id='100'");
        auto overlap_map=fixture(rule("only_straight_on",via_node,"",10,20)+overlapping);
        auto overlap=city::prepare_car(overlap_map);
        check(!route(overlap_map,overlap,1,4).found,"overlapping restriction failure link retains second rule");oracle(overlap_map,overlap);
        auto long_map=fixture(rule("no_right_turn",via_way));auto long_no=city::prepare_car(long_map);
        check(route(long_map,long_no,1,6).distance>baseline.distance,"via-way sequence blocked");
        check(route(long_map,long_no,3,6).found,"via-way restriction remembers entry history");oracle(long_map,long_no);
        auto long_only_map=fixture(rule("only_right_turn",via_way));auto long_only=city::prepare_car(long_only_map);
        check(!route(long_only_map,long_only,1,4).found,"via-way only rule prevents early exit");oracle(long_only_map,long_only);
        auto split=ways;auto middle=split.find("<nd ref='3'/><nd ref='5'/>");
        split.replace(middle,std::string("<nd ref='3'/><nd ref='5'/>").size(),"<nd ref='3'/>");
        split+="<way id='21'><nd ref='3'/><nd ref='5'/><tag k='highway' v='residential'/><tag k='oneway' v='yes'/></way>";
        auto multi_map=fixture(rule("no_right_turn",via_way+"<member type='way' role='via' ref='21'/>"),"",split);
        auto multi=city::prepare_car(multi_map);check(route(multi_map,multi,1,6).distance>baseline.distance,"multiple via ways");oracle(multi_map,multi);
        auto except_map=fixture(rule("no_right_turn",via_way,"<tag k='except' v='bus; motorcar'/>"));auto except=city::prepare_car(except_map);
        check(except.excepted_rules==1&&route(except_map,except,1,6).distance==baseline.distance,"car restriction exception");
        auto mode_rule=rule("only_straight_on",via_node,"<tag k='restriction:motorcar' v='no_right_turn'/>",10,20);
        auto mode_map=fixture(mode_rule);auto mode=city::prepare_car(mode_map);
        check(route(mode_map,mode,1,6).distance>baseline.distance,"car-specific restriction overrides generic restriction");
        auto deprecated=rule("no_right_turn",via_node,"",10,20);
        deprecated.replace(deprecated.find("v='restriction'"),std::string("v='restriction'").size(),"v='restriction:motorcar'");
        auto deprecated_map=fixture(deprecated);auto deprecated_car=city::prepare_car(deprecated_map);
        check(route(deprecated_map,deprecated_car,1,6).distance>baseline.distance,"deprecated car relation type is still enforced");
        auto parallel_ways=ways+"<way id='11'><nd ref='1'/><nd ref='2'/><tag k='highway' v='residential'/><tag k='oneway' v='yes'/></way>";
        auto parallel_map=fixture(rule("no_right_turn",via_node,"",10,20),"",parallel_ways);auto parallel=city::prepare_car(parallel_map);
        auto alternate=route(parallel_map,parallel,1,6);check(parallel.arcs[alternate.arcs[0]].edge.way==11,"parallel way identity affects turn legality");oracle(parallel_map,parallel);
        for (const auto& tags:{std::string("<tag k='barrier' v='bollard'/>"),std::string("<tag k='barrier' v='gate'/>"),
            std::string("<tag k='barrier' v='gate'/><tag k='access' v='private'/>"),
            std::string("<tag k='barrier' v='gate'/><tag k='access' v='yes'/><tag k='locked' v='yes'/>"),
            std::string("<tag k='maxwidth' v='1.7 m'/>"),std::string("<tag k='maxheight' v='1.5'/>"),std::string("<tag k='maxweight' v='1.0 t'/>"),
            std::string("<tag k='maxheight' v='6 feet'/>"),std::string("<tag k='access:conditional' v='no @ (Mo-Fr)'/>")}) {
            auto map=fixture("",tags);auto car=city::prepare_car(map);
            check(car.blocked_nodes==1&&route(map,car,1,6).distance>baseline.distance,"barrier or dimension blocks passage");
            check(!route(map,car,3,3).found,"blocked start/goal including same-node query");oracle(map,car);
        }
        auto open_map=fixture("","<tag k='barrier' v='gate'/><tag k='access' v='no'/><tag k='motorcar' v='yes'/>");
        auto open=city::prepare_car(open_map);check(open.blocked_nodes==0&&route(open_map,open,1,6).distance==baseline.distance,"specific car permission opens gate");
        auto sized_map=fixture("","<tag k='maxwidth' v='2.0'/>");
        auto sized=city::prepare_car(sized_map);auto wide=city::prepare_car(sized_map,{2.1,1.6,1.5});
        check(sized.blocked_nodes==0&&wide.blocked_nodes==1,"configurable car width");
        for (const auto& tag:{std::string("<tag k='access' v='destination'/>"),std::string("<tag k='motorcar:forward' v='no'/>")}) {
            auto tagged=ways;auto start=tagged.find("<way id='20'>");tagged.insert(start+std::string("<way id='20'>").size(),tag);
            auto map=fixture("","",tagged);auto car=city::prepare_car(map);
            check(map.graph.points.size()==6&&car.blocked_arcs==2&&route(map,car,1,6).distance>baseline.distance,"way-level car access retains geometry and blocks movement");oracle(map,car);
        }
        auto overrides=ways;auto oneway=overrides.find("<tag k='oneway' v='yes'/>");
        overrides.insert(oneway,"<tag k='oneway:motorcar' v='no'/>");
        auto override_map=fixture("","",overrides);auto override_car=city::prepare_car(override_map);
        check(route(override_map,override_car,2,1).found,"car-specific two-way override");
        auto incomplete=ways;auto from20=incomplete.find("<way id='20'>");
        incomplete.insert(from20+std::string("<way id='20'>").size(),"<tag k='access' v='private'/>");
        rejects([&]{city::prepare_car(fixture(rule("only_straight_on",via_node,"",10,20),"",incomplete));});
        rejects([&]{city::prepare_car(base,{0,1.6,1.5});});
        rejects([&]{city::prepare_car(fixture(rule("no_right_turn",via_node,"<tag k='restriction:conditional' v='no_right_turn @ (Mo-Fr)'/>",10,20)));});
        rejects([&]{city::prepare_car(fixture(rule("no_right_turn",via_node,"",10,999)));});
        auto uways=std::string("<way id='10'><nd ref='1'/><nd ref='2'/><nd ref='3'/><tag k='highway' v='residential'/></way>");
        for (const auto& type:{"no_u_turn","only_straight_on"}) {
            auto umap=fixture(rule(type,via_node,"",10,10),"",uways);auto u=city::prepare_car(umap);
            check(route(umap,u,1,3).found,"same-way restriction allows forward travel");oracle(umap,u);
        }
        if (argc==3) {
            std::ifstream roads(argv[1]),restrictions(argv[2]);check(roads.good()&&restrictions.good(),"missing real-data inputs");
            auto map=city::read_osm(roads,0,{26.919,75.818},&restrictions);auto car=city::prepare_car(map);
            check(map.graph.points.size()==31929&&map.restrictions.size()==29,"pinned full Jaipur inputs");
            check(car.applied_rules==28&&car.reports.size()==29&&car.barrier_nodes==228&&car.blocked_nodes==58&&car.blocked_arcs==174,"pinned real rules and barriers applied");
            auto s=city::nearest(map.graph,map.project({26.9113,75.8194})),t=city::nearest(map.graph,map.project({26.9239,75.8267}));
            auto d=city::search_car(car,s,t,false),a=city::search_car(car,s,t,true);
            check(d.found&&a.found&&std::abs(d.distance-a.distance)<1e-8,"full Jaipur car landmark route");
            check(city::valid_car_route(car,d,s,t)&&city::valid_car_route(car,a,s,t),"full Jaipur landmark route replay");
            city::Random random(42^0x9e3779b9U);std::size_t reachable=0;
            for (std::size_t q=0;q<100;++q) {
                s=random.next()%map.graph.points.size();t=random.next()%map.graph.points.size();
                d=city::search_car(car,s,t,false);a=city::search_car(car,s,t,true);
                check(d.found==a.found&&(!d.found||std::abs(d.distance-a.distance)<1e-8),"full Jaipur paired car queries");
                check(city::valid_car_route(car,d,s,t)&&city::valid_car_route(car,a,s,t),"full Jaipur query rule replay");
                if (d.found) ++reachable;
            }
            std::size_t witnesses=0;
            for (const auto& p:car.patterns) {
                s=car.arcs[p.arcs.front()].from;t=car.arcs[p.arcs.back()].edge.to;
                auto geometry=city::search(map.graph,s,t,false);
                if (geometry.found&&!city::valid_car_route(car,geometry,s,t)) {
                    auto legal=city::search_car(car,s,t,true);
                    check(city::valid_car_route(car,legal,s,t),"real restriction detour replay");
                    if (legal.found) check(legal.distance+1e-8>=geometry.distance,"legal detour cannot beat unconstrained distance");
                    ++witnesses;
                }
            }
            check(witnesses>0,"no real-data rule enforcement witness");
            std::cout<<"Jaipur car: "<<map.graph.points.size()<<" nodes, "<<car.applied_rules<<" restrictions, "<<car.blocked_nodes
                     <<" blocked nodes, "<<reachable<<"/100 reachable, "<<witnesses<<" rule-enforcement witnesses\n";
        }
        std::cout<<"Car profile, barriers, turn rules, history oracle and route replay passed.\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
