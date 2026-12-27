#include "osm.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

static void check(bool condition,const char* message) {if (!condition) throw std::runtime_error(message);}
template<class F> static void rejects(F f) {bool threw=false;try {f();}catch (const std::exception&) {threw=true;}check(threw,"expected invalid OSM rejection");}
static city::OsmMap parse(const std::string& s,std::size_t cap=5000) {std::istringstream input(s);return city::read_osm(input,cap);}
static std::size_t index(const city::OsmMap& map,std::uint64_t id) {
    auto it=std::find(map.osm_ids.begin(),map.osm_ids.end(),id);check(it!=map.osm_ids.end(),"missing fixture node");
    return static_cast<std::size_t>(it-map.osm_ids.begin());
}
static bool arc(const city::OsmMap& map,std::uint64_t from,std::uint64_t to) {
    auto a=index(map,from),b=index(map,to);
    for (auto e:map.graph.edges[a]) if (e.to==b) return true;
    return false;
}
static void oracle(const city::Graph& g) {
    auto n=g.points.size();std::vector<double> d(n*n,std::numeric_limits<double>::infinity());
    for (std::size_t i=0;i<n;++i) {d[i*n+i]=0;for (auto e:g.edges[i]) d[i*n+e.to]=e.weight;}
    for (std::size_t k=0;k<n;++k) for (std::size_t i=0;i<n;++i) for (std::size_t j=0;j<n;++j)
        d[i*n+j]=std::min(d[i*n+j],d[i*n+k]+d[k*n+j]);
    for (std::size_t i=0;i<n;++i) for (std::size_t j=0;j<n;++j) for (bool a:{false,true}) {
        auto r=city::search(g,i,j,a);check(r.found==std::isfinite(d[i*n+j]),"directed oracle reachability");
        if (r.found) check(std::abs(r.distance-d[i*n+j])<1e-8,"directed oracle distance");
    }
}
int main(int argc,char** argv) {
    try {
        const std::string fixture=R"(<?xml version='1.0'?>
<osm version='0.6'><!-- ways before nodes; both quotation styles -->
<way id='101'><nd ref='1'/><nd ref='2'/><tag k='oneway' v='yes'/><tag k='highway' v='residential'/></way>
<way id='102'><nd ref='2'/><nd ref='3'/><tag k='highway' v='primary'/><tag k='oneway' v='-1'/></way>
<way id='103'><nd ref='2'/><nd ref='4'/><tag k='highway' v='service'/><tag k='access' v='no'/><tag k='motorcar' v='yes'/></way>
<way id='104'><nd ref='4'/><nd ref='5'/><nd ref='6'/><nd ref='4'/><tag k='highway' v='residential'/><tag k='junction' v='roundabout'/></way>
<way id='105'><nd ref='2'/><nd ref='7'/><tag k='highway' v='service'/><tag k='access' v='private'/></way>
<way id='106'><nd ref='2'/><nd ref='8'/><tag k='highway' v='footway'/></way>
<way id='107'><nd ref='2'/><nd ref='9'/><tag k='highway' v='residential'/><tag k='area' v='yes'/></way>
<way id='108'><nd ref='20'/><nd ref='21'/><tag k='highway' v='residential'/></way>
<way id='109'><nd ref='2'/><nd ref='4'/><tag k='highway' v='service'/></way>
<node id='1' lat='26.919' lon='75.818'/><node id='2' lat='26.919' lon='75.819'/>
<node id='3' lat='26.919' lon='75.820'/><node id='4' lat='26.920' lon='75.819'/>
<node id='5' lat='26.921' lon='75.819'/><node id='6' lat='26.920' lon='75.820'/>
<node id='7' lat='26.918' lon='75.819'/><node id='8' lat='26.917' lon='75.819'/>
<node id='9' lat='26.916' lon='75.819'/><node id='20' lat='26.919' lon='75.81801'/>
<node id='21' lat='26.919' lon='75.81802'/></osm>)";
        auto map=parse(fixture);
        check(map.graph.points.size()==6&&map.source_nodes==11&&map.source_ways==9,"filtering and largest component");
        check(map.component_nodes==6,"largest component ignores closer disconnected road");
        check(arc(map,1,2)&&!arc(map,2,1),"forward one-way");
        check(arc(map,3,2)&&!arc(map,2,3),"reverse one-way");
        check(arc(map,2,4)&&arc(map,4,2),"specific motorcar permission");
        check(arc(map,4,5)&&!arc(map,5,4)&&arc(map,6,4),"roundabout direction");
        check(map.graph.edges[index(map,2)].size()==2,"parallel way identities preserved");
        oracle(map.graph);
        auto all=parse(fixture,0);
        check(all.graph.points.size()==8&&all.road_nodes==8&&all.component_nodes==6,"all mode keeps every road component");
        check(arc(all,20,21)&&arc(all,21,20),"all mode preserves disconnected roads");
        check(!city::search(all.graph,index(all,1),index(all,20),false).found,"components remain disconnected");
        check(arc(all,1,2)&&!arc(all,2,1),"all mode preserves one-way direction");
        oracle(all.graph);
        check(parse(fixture,8).graph.points.size()==6,"numeric caps still use largest component");
        auto limited=parse(fixture,3),again=parse(fixture,3);
        check(limited.graph.points.size()==3&&limited.osm_ids==again.osm_ids,"deterministic cap");
        check(limited.osm_ids==std::vector<std::uint64_t>({1,2,3}),"road-distance nearest subset");
        auto east=map.project({26.919,75.819}),north=map.project({26.920,75.818});
        check(east.x>90&&east.x<110&&std::abs(east.y)<1e-9&&north.y>110&&north.y<112,"local projection orientation and scale");
        auto explicit_no=fixture;auto pos=explicit_no.find("v='roundabout'/>");
        explicit_no.insert(pos+std::string("v='roundabout'/>").size(),"<tag k='oneway' v='no'/>");
        check(arc(parse(explicit_no),5,4),"explicit two-way overrides roundabout");
        const std::string prefix="<osm version='0.6'>",suffix="</osm>";
        for (const auto& bad:{std::string(),std::string("<html/>"),prefix,
            prefix+"<node id='1' lat='91' lon='0'/>"+suffix,
            prefix+"<node id='18446744073709551616' lat='0' lon='0'/>"+suffix,
            prefix+"<node id='1' lat='0'/>"+suffix,
            prefix+"<node id='1' lat='0' lon='0'/><node id='1' lat='0' lon='0'/>"+suffix,
            prefix+"<way id='1'><nd ref='1'/><nd ref='2'/><tag k='highway' v='residential'/></way>"+suffix,
            prefix+"<remark>runtime error</remark>"+suffix,
            std::string("<!DOCTYPE osm SYSTEM 'file:///ignored'>")+prefix+suffix,
            prefix+"<node id='1' lat='0' lon='0'></way>"+suffix}) rejects([&]{parse(bad);});
        rejects([&]{parse(fixture,1);});rejects([&]{map.project({26.9,181});});
        if (argc==2) {
            std::ifstream data(argv[1]);check(static_cast<bool>(data),"cannot open bundled Jaipur data");
            auto jaipur=city::read_osm(data);
            check(jaipur.graph.points.size()==5000,"Jaipur must contain exactly 5000 selected vertices");
            auto start=city::nearest(jaipur.graph,jaipur.project({26.9113,75.8194}));
            auto goal=city::nearest(jaipur.graph,jaipur.project({26.9239,75.8267}));
            auto d=city::search(jaipur.graph,start,goal,false),a=city::search(jaipur.graph,start,goal,true);
            check(d.found&&a.found&&std::abs(d.distance-a.distance)<1e-8,"Jaipur landmark route");
            check(city::distance(jaipur.graph.points[start],jaipur.project({26.9113,75.8194}))<200,"start outside selected Jaipur area");
            check(city::distance(jaipur.graph.points[goal],jaipur.project({26.9239,75.8267}))<200,"goal outside selected Jaipur area");
            for (std::size_t i=0;i<jaipur.graph.points.size();++i) for (auto e:jaipur.graph.edges[i])
                check(e.to<jaipur.graph.points.size()&&e.weight>0&&std::isfinite(e.weight),"Jaipur invalid edge");
            std::cout<<"Jaipur: 5000 vertices; landmark route "<<d.distance<<" m\n";
            data.clear();data.seekg(0);check(static_cast<bool>(data),"cannot rewind bundled data");
            auto full=city::read_osm(data,0);
            check(full.graph.points.size()==31929&&full.road_nodes==31929,"all Jaipur road vertices retained");
            check(full.component_nodes==31623,"full graph largest component metadata");
            check(full.osm_ids.size()==31929&&full.latlon.size()==31929,"full graph metadata alignment");
            auto fs=city::nearest(full.graph,full.project({26.9113,75.8194}));
            auto fg=city::nearest(full.graph,full.project({26.9239,75.8267}));
            auto fd=city::search(full.graph,fs,fg,false),fa=city::search(full.graph,fs,fg,true);
            check(fd.found&&fa.found&&std::abs(fd.distance-fa.distance)<1e-8,"full Jaipur route algorithms agree");
            for (std::size_t i=0;i<full.graph.points.size();++i) for (auto e:full.graph.edges[i])
                check(e.to<full.graph.points.size()&&e.weight>0&&std::isfinite(e.weight),"full Jaipur invalid edge");
            std::cout<<"Jaipur full graph: "<<full.graph.points.size()<<" vertices\n";
        }
        std::cout<<"OSM import, direction, projection, cap, rejection and directed oracle tests passed.\n";
        return 0;
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
