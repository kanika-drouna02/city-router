#include "scenario.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

static void check(bool ok,const char* text) {if (!ok) throw std::runtime_error(text);}
template<class F> static void rejects(F f) {bool thrown=false;try {f();}catch(const std::exception&) {thrown=true;}check(thrown,"expected scenario rejection");}
static bool close(double a,double b) {return std::abs(a-b)<=1e-8*std::max(1.0,std::max(a,b));}
static const std::string closure_header="way_id,segment,direction,reason\n";
static const std::string traffic_header="way_id,segment,direction,speed_kph,reason\n";
static city::Scenario scenario(const std::string& closure_rows="",const std::string& traffic_rows="") {
    std::istringstream c(closure_header+closure_rows),t(traffic_header+traffic_rows);
    return {city::read_closures(c),city::read_traffic(t)};
}
static city::OsmMap fixture(const std::string& node_tags="",const std::string& speed_tags="",bool restriction=false) {
    auto xml=std::string("<osm version='0.6'>")+
        "<node id='1' lat='26.919' lon='75.818'/><node id='2' lat='26.919' lon='75.819'>"+node_tags+"</node>"
        "<node id='3' lat='26.920' lon='75.819'/><node id='4' lat='26.919' lon='75.820'/>"
        "<way id='10'><nd ref='1'/><nd ref='2'/><nd ref='4'/><tag k='highway' v='residential'/>"+speed_tags+"</way>"
        "<way id='20'><nd ref='1'/><nd ref='3'/><nd ref='4'/><tag k='highway' v='primary'/></way>";
    if (restriction) xml+="<relation id='99'><member type='way' role='from' ref='10'/><member type='node' role='via' ref='2'/>"
        "<member type='way' role='to' ref='10'/><tag k='type' v='restriction'/><tag k='restriction' v='no_u_turn'/></relation>";
    std::istringstream input(xml+"</osm>");return city::read_osm(input,0);
}
static city::Result query(const city::CarRouter& car,std::size_t source=0,std::size_t goal=3) {
    auto d=city::search_car(car,source,goal,false),a=city::search_car(car,source,goal,true);
    check(d.found==a.found&&(!d.found||close(d.cost,a.cost)),"paired objective costs disagree");
    check(city::valid_scenario_route(car,d,source,goal)&&city::valid_scenario_route(car,a,source,goal),"scenario route replay");
    return a;
}
// Independent all-pairs oracle on the weighted history-state graph, including
// any history at the destination. No production heap or A* heuristic is used.
static void oracle(const city::CarRouter& car) {
    auto count=car.states.points.size(),physical=car.node_reasons.size();
    std::vector<double> d(count*count,std::numeric_limits<double>::infinity());
    for (std::size_t i=0;i<count;++i) {d[i*count+i]=0;for (auto e:car.states.edges[i]) d[i*count+e.to]=std::min(d[i*count+e.to],e.weight);}
    for (std::size_t k=0;k<count;++k) for (std::size_t i=0;i<count;++i) for (std::size_t j=0;j<count;++j)
        d[i*count+j]=std::min(d[i*count+j],d[i*count+k]+d[k*count+j]);
    for (std::size_t s=0;s<physical;++s) for (std::size_t t=0;t<physical;++t) {
        double expected=std::numeric_limits<double>::infinity();
        for (std::size_t state=0;state<count;++state) if (car.physical[state]==t) expected=std::min(expected,d[s*count+state]);
        if (!car.node_reasons[s].empty()||!car.node_reasons[t].empty()) expected=std::numeric_limits<double>::infinity();
        auto result=query(car,s,t);check(result.found==std::isfinite(expected),"weighted oracle reachability");
        if (result.found) check(close(result.cost,expected),"weighted oracle cost");
        for (std::size_t state=0;state<count;++state) for (auto e:car.states.edges[state]) {
            auto hs=car.heuristic_per_m*city::distance(car.states.points[state],car.states.points[t]);
            auto ht=car.heuristic_per_m*city::distance(car.states.points[e.to],car.states.points[t]);
            check(hs<=e.weight+ht+1e-8,"A* heuristic inconsistent with objective weights");
        }
    }
}
int main(int argc,char** argv) {
    try {
        auto map=fixture("","",true);auto base=city::prepare_car(map);
        auto shortest=city::with_scenario(base,{},city::Objective::Distance);
        auto fastest=city::with_scenario(base,{},city::Objective::Time);
        auto ds=query(shortest),ft=query(fastest);
        check(ds.found&&ft.found&&ds.distance<ft.distance&&ds.duration_s>ft.duration_s,"fastest must choose longer faster road");
        check(close(ds.duration_s,ds.distance/(25.0/3.6))&&close(ft.duration_s,ft.distance/(50.0/3.6)),"km/h to seconds conversion");
        check(close(ds.cost,ds.distance)&&close(ft.cost,ft.duration_s),"objective unit separation");oracle(shortest);oracle(fastest);
        auto slowed=city::with_scenario(base,scenario("","20,*,both,5,congestion\n"),city::Objective::Time);
        auto slow_route=query(slowed);check(slow_route.path==ds.path&&slow_route.cost>ft.cost,"traffic reroutes fastest path");oracle(slowed);
        auto distance_traffic=city::with_scenario(base,scenario("","20,*,both,5,congestion\n"),city::Objective::Distance);
        check(query(distance_traffic).arcs==ds.arcs,"traffic cannot change distance objective weights");
        auto closed=city::with_scenario(base,scenario("10,0,forward,works\n"),city::Objective::Distance);
        auto detour=query(closed);check(detour.distance>ds.distance&&closed.closure_arcs==1,"directed closure detour");
        check(query(closed,1,0).path.size()==2,"opposite direction remains open");
        for (const auto& edges:closed.states.edges) for (auto edge:edges) check(!closed.arcs[edge.id].closed,"closure leaked through a turn-history copy");oracle(closed);
        auto capped=city::with_scenario(base,scenario("10,0,forward,works\n","10,*,both,100,too fast\n"),city::Objective::Time);
        check(capped.clamped_speed_arcs==4&&capped.closure_arcs==1,"speed cap audit");
        for (const auto& arc:capped.arcs) check(arc.speed_kph<=arc.base_speed_kph&&(!arc.closed||!arc.allowed),"speed cap or closure precedence");oracle(capped);
        auto gate_map=fixture("<tag k='barrier' v='bollard'/>");auto gate_base=city::prepare_car(gate_map);
        auto gate=city::with_scenario(gate_base,scenario("","10,*,both,100,cannot reopen\n"),city::Objective::Time);
        check(query(gate).found&&gate.blocked_nodes==1&&!query(gate,1,1).found,"traffic cannot reopen profile-blocked node");oracle(gate);
        auto shut=city::with_scenario(base,scenario("10,*,both,closed\n20,*,both,closed\n"),city::Objective::Time);
        check(shut.heuristic_per_m==0&&!query(shut).found&&query(shut,0,0).cost==0,"all-closed and same-node handling");oracle(shut);
        check(!base.scenario_applied&&base.closure_arcs==0&&base.blocked_arcs==0,"scenario mutated baseline");
        check(query(city::with_scenario(base,{},city::Objective::Distance)).arcs==ds.arcs,"baseline must remain reusable");
        rejects([&]{city::with_scenario(closed,{},city::Objective::Distance);});
        auto limits=city::prepare_car(fixture("","<tag k='maxspeed:forward' v='10 mph'/><tag k='maxspeed:backward' v='12'/>",false));
        for (const auto& arc:limits.arcs) if (arc.edge.way==10) check(close(arc.base_speed_kph,arc.edge.forward?16.09344:12),"directional mph/maxspeed cap");
        std::istringstream quoted("\xef\xbb\xbf# simulated\r\n"+closure_header+"10,*,both,\"works, phase \"\"A\"\"\"\r\n");
        auto parsed=city::read_closures(quoted);check(parsed.size()==1&&parsed[0].reason=="works, phase \"A\"","handwritten CSV quotes/BOM/CRLF/comments");
        check(scenario().closures.empty()&&scenario().traffic.empty(),"header-only baseline files");
        for (const auto& text:{std::string(""),std::string("wrong,header\n"),closure_header+"10,-1,both,bad\n",closure_header+"0,*,both,bad\n",
            closure_header+"18446744073709551616,*,both,bad\n",closure_header+"10,*,sideways,bad\n",closure_header+"10,*,both,\"unfinished\n",
            closure_header+"10,*,both,\"text\"garbage\n",closure_header+"10,*,both,extra,column\n"})
            rejects([&]{std::istringstream input(text);city::read_closures(input);});
        for (const auto& speed:{"0","-1","nan","inf","301","1e2",""}) rejects([&]{scenario("",std::string("20,*,both,")+speed+",bad\n");});
        rejects([&]{city::with_scenario(base,scenario("999,*,both,missing\n"),city::Objective::Distance);});
        rejects([&]{city::with_scenario(base,scenario("10,999,both,missing\n"),city::Objective::Distance);});
        rejects([&]{city::with_scenario(base,scenario("10,*,both,a\n10,0,forward,b\n"),city::Objective::Distance);});
        rejects([&]{city::with_scenario(base,scenario("","20,*,both,5,a\n20,0,forward,6,b\n"),city::Objective::Time);});
        auto programmatic=scenario("","10,*,both,5,valid\n");programmatic.traffic[0].speed_kph=500;
        rejects([&]{city::with_scenario(base,programmatic,city::Objective::Time);});
        programmatic.traffic[0].speed_kph=5;programmatic.traffic[0].selector.direction="sideways";
        rejects([&]{city::with_scenario(base,programmatic,city::Objective::Time);});
        std::istringstream multiline(closure_header+"10,*,both,\"first line\nsecond line\"\n");
        check(city::read_closures(multiline).front().reason=="first line\nsecond line","quoted multiline reason");
        if (argc==5) {
            std::ifstream roads(argv[1]),restrictions(argv[2]),closures(argv[3]),traffic(argv[4]);
            check(roads.good()&&restrictions.good()&&closures.good()&&traffic.good(),"missing scenario integration data");
            auto jaipur=city::read_osm(roads,0,{26.919,75.818},&restrictions);check(jaipur.graph.points.size()==31929,"full Jaipur nodes");
            auto baseline=city::prepare_car(jaipur);city::Scenario sc{city::read_closures(closures),city::read_traffic(traffic)};
            auto bd=city::with_scenario(baseline,{},city::Objective::Distance),bt=city::with_scenario(baseline,{},city::Objective::Time);
            auto cd=city::with_scenario(baseline,sc,city::Objective::Distance),ct=city::with_scenario(baseline,sc,city::Objective::Time);
            check(cd.closure_arcs>0&&ct.speed_arcs>0&&ct.applied_rules==28&&ct.blocked_nodes==58,"scenario retains car rules and applies inputs");
            auto s=city::nearest(jaipur.graph,jaipur.project({26.8900,75.7800})),t=city::nearest(jaipur.graph,jaipur.project({26.9450,75.8400}));
            auto original=query(bd,s,t),changed=query(cd,s,t),time_base=query(bt,s,t),time_changed=query(ct,s,t);
            check(original.found&&changed.found&&time_base.found&&time_changed.found,"long Jaipur scenario route");
            check(changed.cost>=original.cost-1e-8&&time_changed.cost>=time_base.cost-1e-8,"closures/slowdowns cannot improve the same objective");
            check(changed.distance<=time_changed.distance+1e-8&&time_changed.duration_s<=changed.duration_s+1e-8,"shortest/fastest optimality tradeoff");
            city::Random random(42^0x9e3779b9U);std::size_t checked=0;
            for (std::size_t q=0;q<100;++q) {
                s=random.next()%jaipur.graph.points.size();t=random.next()%jaipur.graph.points.size();
                for (const auto* prepared:{&bd,&bt,&cd,&ct}) {query(*prepared,s,t);++checked;}
            }
            std::cout<<"Jaipur: "<<checked<<" paired scenario/objective queries validated on 31929 nodes; "<<ct.closure_arcs<<" closed arcs, "<<ct.speed_arcs<<" speed overrides\n";
        }
        std::cout<<"Static scenario parsing, closures, traffic, units, speed caps, independent oracle and immutability passed.\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
