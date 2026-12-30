#include "directions.hpp"
#include "scenario.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <numeric>
#include <stdexcept>

static void check(bool ok,const char* message) {if(!ok) throw std::runtime_error(message);}
template<class F> static void rejects(F f) {bool thrown=false;try {f();}catch(const std::exception&) {thrown=true;}check(thrown,"expected invalid directions rejection");}
static bool close(double a,double b) {return std::abs(a-b)<1e-7*std::max(1.,std::abs(a));}
static city::OsmMap map_with(std::vector<city::Point> points) {
    city::OsmMap m;m.graph.points=std::move(points);m.graph.edges.resize(m.graph.points.size());
    m.node_tags.resize(m.graph.points.size());m.road_nodes=m.graph.points.size();
    for(std::size_t i=0;i<m.graph.points.size();++i) {m.osm_ids.push_back(i+1);m.latlon.push_back({26.9+m.graph.points[i].y/111195,75.8+m.graph.points[i].x/99000});}
    return m;
}
static void link(city::OsmMap& m,std::size_t a,std::size_t b,std::uint64_t way,const std::string& name="",bool round=false) {
    auto& tags=m.way_tags[way];tags["highway"]="residential";tags["oneway"]="yes";
    if(!name.empty()) tags["name"]=name;if(round) tags["junction"]="roundabout";
    std::size_t segment=0;for(const auto& edges:m.graph.edges) for(auto e:edges) if(e.way==way) ++segment;
    m.graph.edges[a].push_back({b,city::distance(m.graph.points[a],m.graph.points[b]),way,segment,true});
}
static void number(city::OsmMap& m) {std::size_t id=0;for(auto& edges:m.graph.edges) for(auto& e:edges) e.id=id++;}
static bool warning(const city::Directions& d,const std::string& code) {
    return std::any_of(d.warnings.begin(),d.warnings.end(),[&](const city::DirectionWarning& w){return w.code==code;});
}
static const city::Maneuver& kind(const city::Directions& d,const std::string& k) {
    auto it=std::find_if(d.maneuvers.begin(),d.maneuvers.end(),[&](const city::Maneuver& m){return m.kind==k;});
    if(it==d.maneuvers.end()) throw std::runtime_error("missing maneuver: "+k);return *it;
}
static void totals(const city::Directions& d,const city::Result& r) {
    double meters=0,seconds=0;std::size_t previous=0;
    for(const auto& m:d.maneuvers) {
        check(m.route_index>=previous&&m.route_index<r.path.size(),"instruction order/index");previous=m.route_index;
        check(m.node==r.path[m.route_index]&&m.distance_m>=0,"instruction physical node/distance");
        meters+=m.distance_m;seconds+=m.duration_s;
    }
    check(close(meters,r.distance)&&close(d.distance_m,r.distance),"instruction distances must partition route");
    if(d.has_time) check(close(seconds,r.duration_s)&&close(d.duration_s,r.duration_s),"instruction times must partition route");
    check(d.maneuvers.back().kind=="ARRIVE"&&d.maneuvers.back().distance_m==0,"arrival has zero remaining distance");
}
static city::OsmMap ring() {
    auto m=map_with({{-100,0},{0,0},{100,0},{100,100},{0,100},{200,0},{200,100}});
    link(m,0,1,1,"Approach");link(m,1,2,10,"Circle",true);link(m,2,3,10,"Circle",true);
    link(m,3,4,10,"Circle",true);link(m,4,1,10,"Circle",true);
    link(m,2,5,20,"First exit");link(m,3,6,30,"Second exit");number(m);return m;
}
static std::string read(const std::filesystem::path& p) {
    std::ifstream f(p);check(f.good(),"expected output missing");return std::string(std::istreambuf_iterator<char>(f),{});
}
static void exports(const city::Graph& g,const city::Result& r,const city::Directions& d) {
    auto dir=std::filesystem::temp_directory_path()/("city-directions-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(dir);
    city::route_svg((dir/"route.svg").string(),g,r,d.geographical,d.has_time);
    auto original=read(dir/"route.svg");city::write_directions(dir.string(),d);
    check(original==read(dir/"route.svg"),"directions must not alter the original route map");
    auto svg=read(dir/"directions.svg"),text=read(dir/"directions.txt"),csv=read(dir/"directions.csv");
    check(svg.find("id=\"directions-layer\"")!=std::string::npos,"separate direction list in SVG");
    check(svg.find("id=\"maneuver-marker-layer\"")!=std::string::npos,"numbered SVG marker layer");
    check(text.find("no live location")!=std::string::npos,"no-location scope explicit");
    if(d.found) {check(csv.find("ARRIVE")!=std::string::npos,"arrival export");check(svg.find("data-step=\"1\"")!=std::string::npos,"step numbering");}
    else check(csv.find("ARRIVE")==std::string::npos,"no false arrival for unreachable route");
    check(!read(dir/"directions_warnings.csv").empty(),"warning CSV exists");
    if(text.find("Beta <\"East\">")!=std::string::npos) {
        check(svg.find("Beta &lt;&quot;East&quot;&gt;")!=std::string::npos,"XML-safe labels");
        check(csv.find("Beta <\"\"East\"\">")!=std::string::npos,"CSV quoted road name");
        check(text.find("Alpha & West")!=std::string::npos,"XML character references decoded for humans");
    }
    std::filesystem::remove_all(dir);
}
int main(int argc,char** argv) {
    try {
        if(argc==3) {
            std::ifstream osm(argv[1]),rules(argv[2]);check(osm.good()&&rules.good(),"Jaipur inputs missing");
            auto m=city::read_osm(osm,0,{26.919,75.818},&rules);auto car=city::with_scenario(city::prepare_car(m),{},city::Objective::Time);
            auto start=city::nearest(m.graph,m.project({26.8900,75.7800})),goal=city::nearest(m.graph,m.project({26.9450,75.8400}));
            auto r=city::search_car(car,start,goal,true);check(r.found&&m.graph.points.size()==31929,"all Jaipur road nodes");
            // Production moves the graph out of OsmMap before creating directions.
            auto g=std::move(m.graph);auto d=city::make_directions(g,r,&m,&car);totals(d,r);
            check(d.maneuvers.size()<r.path.size()&&d.maneuvers.size()>2,"readable grouped Jaipur directions");
            exports(g,r,d);
            std::cout<<"Jaipur directions: "<<g.points.size()<<" nodes, "<<r.path.size()<<" route vertices, "<<d.maneuvers.size()<<" instructions, "<<d.warnings.size()<<" reports.\n";return 0;
        }
        check(city::turn_kind(0)=="CONTINUE"&&city::turn_kind(19.99)=="CONTINUE","straight angle threshold");
        for(double sign:{1.,-1.}) {
            auto side=sign>0?"LEFT":"RIGHT";
            check(city::turn_kind(sign*20)==std::string("SLIGHT_")+side,"slight angle threshold");
            check(city::turn_kind(sign*45)==side&&city::turn_kind(sign*124.99)==side,"turn threshold");
            check(city::turn_kind(sign*125)==std::string("SHARP_")+side,"sharp threshold");
            check(city::turn_kind(sign*165)=="U_TURN"&&city::turn_kind(sign*180)=="U_TURN","U-turn threshold");
        }
        rejects([]{city::turn_kind(181);});
        auto m=map_with({{0,0},{100,0},{200,0},{200,100},{300,0},{200,200}});
        link(m,0,1,10,"Alpha &amp; West");link(m,1,2,11,"Alpha &amp; West");
        link(m,2,3,20,"Beta &lt;&quot;East&quot;&gt;");link(m,3,5,20,"Beta &lt;&quot;East&quot;&gt;");link(m,2,4,30,"Other");number(m);
        auto car=city::prepare_car(m);auto r=city::search_car(car,0,5,true);auto d=city::make_directions(m.graph,r,&m,&car);
        check(d.maneuvers.size()==3&&kind(d,"LEFT").route_index==2,"same-name way splits merge and left junction turn survives");
        check(close(kind(d,"LEFT").angle_deg,90),"east to north is LEFT in north-up coordinates");totals(d,r);exports(m.graph,r,d);
        m.way_tags[20].erase("name");m.way_tags[20]["ref"]="NH 48";d=city::make_directions(m.graph,r,&m,&car);
        check(kind(d,"LEFT").road=="NH 48"&&warning(d,"MISSING_NAME_USING_REF"),"road reference fallback");
        m.way_tags[20].erase("ref");d=city::make_directions(m.graph,r,&m,&car);
        check(kind(d,"LEFT").road.find("unnamed residential")!=std::string::npos&&warning(d,"MISSING_ROAD_NAME"),"unnamed road fallback reported");
        auto bend=map_with({{0,0},{100,0},{100,100}});link(bend,0,1,10,"Same");link(bend,1,2,10,"Same");number(bend);
        auto br=city::search(bend.graph,0,2,true);auto bd=city::make_directions(bend.graph,br,&bend);
        check(bd.maneuvers.size()==2,"a forced same-road bend is not a junction turn");totals(bd,br);
        auto single=city::search(bend.graph,0,0,true);auto sd=city::make_directions(bend.graph,single,&bend);
        check(sd.maneuvers.size()==1&&sd.maneuvers[0].kind=="ARRIVE","same snapped node yields one arrival");exports(bend.graph,single,sd);
        auto none=city::search(bend.graph,2,0,true);auto nd=city::make_directions(bend.graph,none,&bend);
        check(!nd.found&&nd.maneuvers.empty()&&warning(nd,"NO_ROUTE"),"unreachable route has no instructions");exports(bend.graph,none,nd);
        auto bad=br;bad.distance+=10;rejects([&]{city::make_directions(bend.graph,bad,&bend);});
        auto u=map_with({{0,0},{100,0}});link(u,0,1,10,"Road");link(u,1,0,10,"Road");number(u);
        city::Result ur;ur.found=true;ur.path={0,1,0};ur.distance=200;
        check(kind(city::make_directions(u.graph,ur,&u),"U_TURN").route_index==1,"explicit reversal recognized");
        auto rm=ring();auto rc=city::prepare_car(rm);auto rr=city::search_car(rc,0,6,true);
        auto rd=city::make_directions(rm.graph,rr,&rm,&rc);totals(rd,rr);
        check(kind(rd,"ENTER_ROUNDABOUT").exit_number==2&&kind(rd,"EXIT_ROUNDABOUT").road=="Second exit","roundabout second available exit");
        city::Scenario closure;closure.closures.push_back({{20,city::no_arc,"both"},"test exit closure",2});
        auto closed=city::with_scenario(rc,closure,city::Objective::Distance);auto cr=city::search_car(closed,0,6,true);
        check(kind(city::make_directions(rm.graph,cr,&rm,&closed),"ENTER_ROUNDABOUT").exit_number==1,"closed exits excluded from available-exit count");
        auto restricted=rm;
        restricted.restrictions.push_back({99,{{"way","from",10},{"node","via",3},{"way","to",20}},{{"type","restriction"},{"restriction","no_right_turn"}}});
        auto restricted_car=city::prepare_car(restricted);auto restricted_route=city::search_car(restricted_car,0,6,true);
        check(kind(city::make_directions(restricted.graph,restricted_route,&restricted,&restricted_car),"ENTER_ROUNDABOUT").exit_number==1,"turn-restricted exits excluded using route history");
        rm.road_nodes+=1;auto cropped=city::make_directions(rm.graph,rr,&rm,&rc);
        check(!kind(cropped,"ENTER_ROUNDABOUT").exit_number&&warning(cropped,"ROUNDABOUT_EXIT_UNNUMBERED"),"cropped map must not guess exit count");rm.road_nodes-=1;
        auto start_ring=city::search_car(rc,1,6,true);check(kind(city::make_directions(rm.graph,start_ring,&rm,&rc),"START_ROUNDABOUT").exit_number==0,"start inside roundabout has no invented entry ordinal");
        auto end_ring=city::search_car(rc,0,3,true);auto ed=city::make_directions(rm.graph,end_ring,&rm,&rc);
        check(!kind(ed,"ENTER_ROUNDABOUT").exit_number,"destination on roundabout has no exit ordinal");
        check(kind(ed,"ENTER_ROUNDABOUT").instruction.find("continue to the snapped destination")!=std::string::npos,"no exit instruction for destination on ring");totals(ed,end_ring);
        auto unresolved=rc;unresolved.reports.push_back({999,"inactive","test missing relation",0});
        check(kind(city::make_directions(rm.graph,rr,&rm,&unresolved),"ENTER_ROUNDABOUT").exit_number==0,"unsupported rules suppress ordinals");
        auto split=ring();link(split,2,6,25,"Split exit");number(split);
        auto split_car=city::prepare_car(split);auto split_route=city::search_car(split_car,0,6,true);
        check(kind(city::make_directions(split.graph,split_route,&split,&split_car),"ENTER_ROUNDABOUT").exit_number==0,"multiple outgoing exit branches on one node are unnumbered");
        auto mini=bend;mini.node_tags[1]["highway"]="mini_roundabout";
        check(warning(city::make_directions(mini.graph,br,&mini),"UNSUPPORTED_MINI_ROUNDABOUT"),"mini-roundabout limitation reported");
        auto generated=city::generate(4,42);auto gr=city::search(generated,0,15,true);auto gd=city::make_directions(generated,gr);
        check(warning(gd,"NO_OSM_METADATA"),"generated map explicit metadata limitation");totals(gd,gr);
        auto screen_map=map_with({{0,0},{100,0},{100,100},{200,0}});
        link(screen_map,0,1,10);link(screen_map,1,2,10);link(screen_map,1,3,20);number(screen_map);
        auto screen_route=city::search(screen_map.graph,0,2,true);
        check(kind(city::make_directions(screen_map.graph,screen_route),"RIGHT").route_index==1,"generated-map turns agree with downward-positive SVG y");
        auto parallel=map_with({{0,0},{100,0}});link(parallel,0,1,10,"Wrong parallel way");link(parallel,0,1,20,"Exact selected way");number(parallel);
        city::Result pr;pr.found=true;pr.path={0,1};pr.arcs={parallel.graph.edges[0][1].id};pr.distance=100;
        check(city::make_directions(parallel.graph,pr,&parallel).maneuvers[0].road=="Exact selected way","geometry profile directions use exact arc identity on parallel ways");
        std::cout<<"Turn directions: angle thresholds, grouping, naming/escaping, distances, U-turns, roundabouts, restrictions, closures, incomplete data, no-route and SVG exports passed.\n";
        return 0;
    }catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
