#include "directions.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>

namespace city {
namespace {
std::string tag(const Tags& tags,const std::string& key) {
    auto it=tags.find(key);return it==tags.end()?"":it->second;
}
// The small OSM tokenizer retains attribute text verbatim. Decode character
// references here for human-readable labels, without resolving external entities.
std::string label_text(const std::string& raw) {
    std::string out;
    for (std::size_t i=0;i<raw.size();) {
        if (raw[i]!='&') {
            unsigned char c=static_cast<unsigned char>(raw[i++]);
            out+=c<32?' ':static_cast<char>(c);continue;
        }
        auto end=raw.find(';',i+1);
        if (end==std::string::npos||end-i>16) {out+=raw[i++];continue;}
        auto entity=raw.substr(i+1,end-i-1);std::uint32_t cp=0;
        if (entity=="amp") cp='&';else if (entity=="lt") cp='<';else if (entity=="gt") cp='>';
        else if (entity=="quot") cp='"';else if (entity=="apos") cp='\'';
        else if (!entity.empty()&&entity[0]=='#') {
            std::size_t k=1;unsigned base=10;
            if (k<entity.size()&&(entity[k]=='x'||entity[k]=='X')) {base=16;++k;}
            bool valid=k<entity.size();
            for (;k<entity.size();++k) {
                char c=entity[k];unsigned digit=c>='0'&&c<='9'?static_cast<unsigned>(c-'0'):
                    c>='a'&&c<='f'?static_cast<unsigned>(c-'a'+10):c>='A'&&c<='F'?static_cast<unsigned>(c-'A'+10):99;
                if (digit>=base||cp>(0x10ffff-digit)/base) {valid=false;break;}
                cp=cp*base+digit;
            }
            if (!valid||cp==0||(cp>=0xd800&&cp<=0xdfff)) cp=0;
        }
        if (!cp) {out+=raw.substr(i,end-i+1);i=end+1;continue;}
        if (cp<32) cp=' ';
        if (cp<0x80) out+=static_cast<char>(cp);
        else if (cp<0x800) {out+=static_cast<char>(0xc0|(cp>>6));out+=static_cast<char>(0x80|(cp&63));}
        else if (cp<0x10000) {out+=static_cast<char>(0xe0|(cp>>12));out+=static_cast<char>(0x80|((cp>>6)&63));out+=static_cast<char>(0x80|(cp&63));}
        else {out+=static_cast<char>(0xf0|(cp>>18));out+=static_cast<char>(0x80|((cp>>12)&63));out+=static_cast<char>(0x80|((cp>>6)&63));out+=static_cast<char>(0x80|(cp&63));}
        i=end+1;
    }
    return out;
}
std::string xml(const std::string& s) {
    std::string out;for (char c:s) {
        if (c=='&') out+="&amp;";else if(c=='<') out+="&lt;";else if(c=='>') out+="&gt;";
        else if(c=='"') out+="&quot;";else if(c=='\'') out+="&apos;";else out+=c;
    }return out;
}
std::string csv(const std::string& s) {
    std::string out="\"";for(char c:s) {out+=c;if(c=='"') out+='"';}return out+'"';
}
std::ofstream output(const std::filesystem::path& file) {
    std::ofstream f(file);if(!f) throw std::runtime_error("cannot write "+file.string());
    f.exceptions(std::ios::badbit|std::ios::failbit);return f;
}
std::string length(double meters) {
    std::ostringstream s;
    if(meters<1000) s<<std::fixed<<std::setprecision(0)<<meters<<" m";
    else s<<std::fixed<<std::setprecision(2)<<meters/1000<<" km";
    return s.str();
}
struct Road {
    Edge edge;
    std::string name,key,highway;
    bool roundabout=false,unnamed=false,ref_only=false;
    double time=0;
};
std::string action(const std::string& kind) {
    if(kind=="SLIGHT_LEFT") return "Bear slightly left";
    if(kind=="SLIGHT_RIGHT") return "Bear slightly right";
    if(kind=="LEFT") return "Turn left";
    if(kind=="RIGHT") return "Turn right";
    if(kind=="SHARP_LEFT") return "Turn sharply left";
    if(kind=="SHARP_RIGHT") return "Turn sharply right";
    if(kind=="U_TURN") return "Make a U-turn";
    return "Continue";
}
std::vector<std::string> wrap(const std::string& s) {
    std::istringstream input(s);std::vector<std::string> lines;std::string word,line;
    while(input>>word) {
        if(!line.empty()&&line.size()+word.size()+1>108) {lines.push_back(line);line.clear();}
        if(!line.empty()) line+=' ';
        line+=word;
    }
    if(!line.empty()) lines.push_back(line);
    return lines;
}
}

std::string turn_kind(double angle) {
    if(!std::isfinite(angle)||std::abs(angle)>180.000001) throw std::invalid_argument("invalid turn angle");
    auto a=std::abs(angle);std::string side=angle>=0?"LEFT":"RIGHT";
    if(a<20) return "CONTINUE";
    if(a<45) return "SLIGHT_"+side;
    if(a<125) return side;
    if(a<165) return "SHARP_"+side;
    return "U_TURN";
}

Directions make_directions(const Graph& g,const Result& r,const OsmMap* map,const CarRouter* car) {
    Directions out;out.found=r.found;out.has_time=car!=nullptr;out.geographical=map!=nullptr;
    auto warn=[&](const std::string& code,const std::string& detail,std::size_t index=no_arc) {
        out.warnings.push_back({code,detail,index});
    };
    if(!r.found) {warn("NO_ROUTE","No directed route was found; no arrival instruction generated.");return out;}
    if(r.path.empty()) throw std::invalid_argument("directions: found route has no vertices");
    for(auto node:r.path) if(node>=g.points.size()||node>=g.edges.size()) throw std::invalid_argument("directions: vertex out of range");
    if(map&&(map->osm_ids.size()!=g.points.size()||map->latlon.size()!=g.points.size()||map->node_tags.size()!=g.points.size()))
        throw std::invalid_argument("directions: map metadata mismatch");
    if(car&&!valid_car_route(*car,r,r.path.front(),r.path.back())) throw std::invalid_argument("directions: invalid car route");
    warn("GEOMETRIC_GUIDANCE","Static instructions for snapped endpoints; no GPS progress, voice, lane guidance or automatic rerouting. Turn angles are geometric estimates.");
    if(!map) warn("NO_OSM_METADATA","Generated map: road names, geographic coordinates and roundabout metadata are unavailable.");
    if(map&&!car) warn("GEOMETRY_PROFILE","Geometry profile does not enforce car turn restrictions or barriers.");
    const bool complete=map&&map->road_nodes==g.points.size();
    const bool known_rules=car&&car->reports.size()==car->applied_rules+car->excepted_rules;
    if(car&&!known_rules) warn("UNRESOLVED_CAR_RULES","Some imported restrictions are inactive or unsupported; see rules.csv. Roundabout exit numbers are suppressed.");
    std::vector<Road> roads;std::vector<double> meters(r.path.size(),0),seconds(r.path.size(),0);
    std::set<std::uint64_t> warned_names,warned_lanes;
    for(std::size_t i=0;i+1<r.path.size();++i) {
        Road road;bool found=false;
        if(car) {const auto& arc=car->arcs.at(r.arcs[i]);road.edge=arc.edge;road.time=arc.time_s;found=true;}
        else {
            bool identified=r.arcs.size()+1==r.path.size()&&r.arcs[i]!=no_arc;
            for(auto e:g.edges[r.path[i]]) if(e.to==r.path[i+1]&&(!identified||e.id==r.arcs[i])&&(!found||e.weight<road.edge.weight)) {road.edge=e;found=true;}
        }
        if(!found) throw std::invalid_argument("directions: route segment missing");
        const auto& edge=road.edge;
        if(!std::isfinite(edge.weight)||edge.weight<0) throw std::invalid_argument("directions: invalid segment length");
        if(map) {
            auto it=map->way_tags.find(edge.way);Tags tags=it==map->way_tags.end()?Tags{}:it->second;
            road.highway=tag(tags,"highway");road.roundabout=tag(tags,"junction")=="roundabout";
            auto name=tag(tags,"name:en");if(name.empty()) name=tag(tags,"name");
            auto ref=tag(tags,"ref");
            if(!name.empty()) {road.name=label_text(name);road.key="name:"+road.name;}
            else if(!ref.empty()) {road.name=label_text(ref);road.key="ref:"+road.name;road.ref_only=true;}
            else {road.unnamed=true;road.name="unnamed "+(road.highway.empty()?std::string("road"):road.highway+" road")+" (way "+std::to_string(edge.way)+")";road.key="way:"+std::to_string(edge.way);}
            if((road.unnamed||road.ref_only)&&warned_names.insert(edge.way).second)
                warn(road.ref_only?"MISSING_NAME_USING_REF":"MISSING_ROAD_NAME","Way "+std::to_string(edge.way)+": "+road.name,i);
            for(const auto& key:{"destination:lanes","turn:lanes","turn:lanes:forward","turn:lanes:backward"})
                if(!tag(tags,key).empty()) {
                    if(warned_lanes.insert(edge.way).second) warn("UNSUPPORTED_LANE_GUIDANCE","Lane tags exist on way "+std::to_string(edge.way)+"; no lane instruction is inferred.",i);
                    break;
                }
        } else {road.name="unnamed road";road.key="generated";}
        meters[i+1]=meters[i]+edge.weight;seconds[i+1]=seconds[i]+road.time;roads.push_back(road);
    }
    if(std::abs(meters.back()-r.distance)>1e-7*std::max(1.,meters.back())) throw std::invalid_argument("directions: distance mismatch");
    out.distance_m=meters.back();out.duration_s=seconds.back();
    if(map) for(std::size_t i=0;i<r.path.size();++i) {
        if(tag(map->node_tags.at(r.path[i]),"highway")=="mini_roundabout")
            warn("UNSUPPORTED_MINI_ROUNDABOUT","Mini-roundabout node: ordinary geometry instruction used; exit numbering unavailable.",i);
    }
    auto add=[&](std::size_t index,const std::string& kind,double angle=0.,unsigned exit=0) {
        Maneuver m;m.route_index=index;m.node=r.path[index];m.kind=kind;m.angle_deg=angle;m.exit_number=exit;m.at_m=meters[index];
        if(index<roads.size()) {m.road=roads[index].name;m.way=roads[index].edge.way;}
        if(map) {m.osm_node=map->osm_ids[m.node];m.latlon=map->latlon[m.node];}
        out.maneuvers.push_back(m);
    };
    auto round=[&](std::uint64_t way) {if(!map) return false;auto it=map->way_tags.find(way);return it!=map->way_tags.end()&&tag(it->second,"junction")=="roundabout";};
    auto usable=[&](std::size_t index,const Edge& edge) {
        if(!car) return true;
        if(edge.id>=car->arcs.size()||!car->arcs[edge.id].allowed) return false;
        Result prefix;prefix.found=true;
        prefix.path.assign(r.path.begin(),r.path.begin()+static_cast<std::ptrdiff_t>(index+1));prefix.path.push_back(edge.to);
        prefix.arcs.assign(r.arcs.begin(),r.arcs.begin()+static_cast<std::ptrdiff_t>(index));prefix.arcs.push_back(edge.id);
        prefix.distance=meters[index]+edge.weight;
        return valid_car_route(*car,prefix,r.path.front(),edge.to);
    };
    // Smooth short shape segments over at most 12 m of the same road; do not
    // smooth across a junction or a road-identity change.
    auto heading=[&](std::size_t index,bool incoming) {
        auto origin=g.points[r.path[index]],point=origin;double walked=0;auto k=index;
        while(incoming?k>0:k+1<r.path.size()) {
            auto next=incoming?k-1:k+1;auto segment=incoming?k-1:k;
            if(roads[segment].key!=roads[incoming?index-1:index].key) break;
            auto target=g.points[r.path[next]];auto step=distance(point,target);
            if(step>0&&walked+step>12) {auto t=(12-walked)/step;point={point.x+t*(target.x-point.x),point.y+t*(target.y-point.y)};break;}
            walked+=step;point=target;k=next;
            std::set<std::size_t> neighbors;for(auto e:g.edges[r.path[k]]) neighbors.insert(e.to);
            if(walked>=12||neighbors.size()>2) break;
        }
        return incoming?Point{origin.x-point.x,origin.y-point.y}:Point{point.x-origin.x,point.y-origin.y};
    };
    for(std::size_t i=0;i<roads.size();) {
        if(roads[i].roundabout) {
            auto end=i;while(end<roads.size()&&roads[end].roundabout) ++end;
            unsigned ordinal=0;bool reliable=i>0&&end<roads.size()&&complete&&known_rules;
            std::set<std::size_t> visited;
            for(auto k=i;k<=end;++k) if(!visited.insert(r.path[k]).second) reliable=false;
            if(reliable) for(auto k=i+1;k<=end;++k) {
                std::set<std::size_t> exits;
                for(auto e:g.edges[r.path[k]]) if(!round(e.way)&&e.to!=r.path[k-1]&&usable(k,e)) exits.insert(e.to);
                if(exits.size()>1) {reliable=false;break;} // No guess at split exits on one node.
                if(!exits.empty()) ++ordinal;
            }
            if(!ordinal) reliable=false;
            add(i,i==0?"START_ROUNDABOUT":"ENTER_ROUNDABOUT",0,reliable?ordinal:0);
            if(!reliable) warn("ROUNDABOUT_EXIT_UNNUMBERED","Exit ordinal withheld: requires complete map, supported car rules, an entry and exit, and unambiguous distinct exit nodes.",i);
            if(end<roads.size()) add(end,"EXIT_ROUNDABOUT");
            i=end;continue;
        }
        if(i==0) add(0,"START");
        else if(!roads[i-1].roundabout) {
            auto a=heading(i,true),b=heading(i,false);double angle=0;
            bool known=std::hypot(a.x,a.y)>.01&&std::hypot(b.x,b.y)>.01;
            if(known) {
                angle=std::atan2(a.x*b.y-a.y*b.x,a.x*b.x+a.y*b.y)*180/3.14159265358979323846;
                if(!map) angle=-angle; // Generated map SVG uses downward-positive y.
            }
            else warn("DEGENERATE_BEARING","Very short/coincident geometry; maneuver direction not guessed.",i);
            std::set<std::size_t> choices;
            for(auto e:g.edges[r.path[i]]) if(e.to!=r.path[i-1]&&usable(i,e)) choices.insert(e.to);
            auto kind=known?turn_kind(angle):"CONTINUE";
            bool changed=roads[i].key!=roads[i-1].key;
            bool real_turn=kind!="CONTINUE"&&(choices.size()>1||kind=="U_TURN");
            if(changed||real_turn) add(i,known?kind:"CONTINUE",angle);
        }
        ++i;
    }
    add(r.path.size()-1,"ARRIVE");
    for(std::size_t i=0;i<out.maneuvers.size();++i) {
        auto& m=out.maneuvers[i];m.number=i+1;
        auto end=i+1<out.maneuvers.size()?out.maneuvers[i+1].route_index:m.route_index;
        m.distance_m=meters[end]-meters[m.route_index];m.duration_s=seconds[end]-seconds[m.route_index];
        if(m.kind=="ARRIVE") m.instruction=roads.empty()?"Already at the snapped destination.":"Arrive at the snapped destination.";
        else if(m.kind=="START") m.instruction="Start on "+m.road+".";
        else if(m.kind=="ENTER_ROUNDABOUT") {
            bool ends_here=i+1<out.maneuvers.size()&&out.maneuvers[i+1].kind=="ARRIVE";
            m.instruction=ends_here?"Enter the roundabout; continue to the snapped destination.":m.exit_number?"Enter the roundabout; take exit "+std::to_string(m.exit_number)+".":"Enter the roundabout; follow the mapped route to its exit (exit number unavailable).";
        }
        else if(m.kind=="START_ROUNDABOUT") m.instruction="Start on the roundabout; follow the mapped route.";
        else if(m.kind=="EXIT_ROUNDABOUT") m.instruction="Exit the roundabout onto "+m.road+".";
        else m.instruction=action(m.kind)+" onto "+m.road+".";
        if(m.kind!="ARRIVE") m.instruction+=" Continue for "+length(m.distance_m)+".";
        if(m.kind=="ENTER_ROUNDABOUT"||m.kind=="START_ROUNDABOUT")
            m.detail=m.exit_number?"Exit nodes counted in travel order using legal outgoing arcs and route-history restrictions; excludes entry node.":"No reliable roundabout exit ordinal. See directions_warnings.csv.";
        else if(m.kind!="START"&&m.kind!="ARRIVE"&&m.kind!="EXIT_ROUNDABOUT") m.detail="Geometric bearing estimate; no lane-specific advice.";
    }
    return out;
}

void write_directions(const std::string& directory,const Directions& d) {
    auto path=[&](const char* name) {return std::filesystem::path(directory)/name;};
    auto text=output(path("directions.txt")),table=output(path("directions.csv")),warnings=output(path("directions_warnings.csv"));
    text<<"TURN-BY-TURN DIRECTIONS | static route, no live location\n";
    if(!d.found) text<<"No route found.\n";
    else {
        text<<"Total distance between snapped endpoints: "<<length(d.distance_m)<<'\n';
        if(d.has_time) text<<"Modeled travel time: "<<std::fixed<<std::setprecision(2)<<d.duration_s/60<<" min\n";
        text<<'\n';for(const auto& m:d.maneuvers) text<<m.number<<". [at "<<length(m.at_m)<<"] "<<m.instruction<<'\n';
    }
    table<<std::setprecision(17)<<"step,kind,route_index,node,osm_node_id,latitude,longitude,way_id,road,at_m,distance_m,modeled_time_s,turn_degrees,roundabout_exit,instruction,detail\n";
    for(const auto& m:d.maneuvers) {
        table<<m.number<<','<<m.kind<<','<<m.route_index<<','<<m.node<<',';
        if(d.geographical) table<<m.osm_node;
        table<<',';
        if(d.geographical) table<<m.latlon.x;
        table<<',';
        if(d.geographical) table<<m.latlon.y;
        table<<','<<m.way<<','<<csv(m.road)<<','<<m.at_m<<','<<m.distance_m<<',';
        if(d.has_time) table<<m.duration_s;
        table<<','<<m.angle_deg<<',';if(m.exit_number) table<<m.exit_number;
        table<<','<<csv(m.instruction)<<','<<csv(m.detail)<<'\n';
    }
    warnings<<"code,route_index,detail\n";text<<"\nReports and limitations:\n";
    for(const auto& w:d.warnings) {
        warnings<<w.code<<',';if(w.route_index!=no_arc) warnings<<w.route_index;warnings<<','<<csv(w.detail)<<'\n';
        text<<"- "<<w.code<<": "<<w.detail<<'\n';
    }
    text.close();table.close();warnings.close();
    std::ifstream input(path("route.svg"));if(!input) throw std::runtime_error("directions: route.svg missing");
    std::string svg(std::istreambuf_iterator<char>(input),{});std::vector<Point> points;
    auto pos=svg.find("id=\"route-path\"");
    if(pos!=std::string::npos) {
        auto end=svg.find("/>",pos),start=svg.find("points=\"",pos);
        if(start==std::string::npos||start>end) throw std::runtime_error("directions: SVG route points missing");
        start+=8;auto close=svg.find('"',start);std::istringstream coords(svg.substr(start,close-start));Point p{};char comma;
        while(coords>>p.x>>comma>>p.y) {if(comma!=','||!std::isfinite(p.x)||!std::isfinite(p.y)) throw std::runtime_error("directions: invalid SVG coordinates");points.push_back(p);}
    }
    std::ostringstream markers,body;double y=1136;
    markers<<"<g id=\"maneuver-marker-layer\" font-family=\"sans-serif\" text-anchor=\"middle\">\n";
    body<<"<g id=\"directions-layer\" font-family=\"sans-serif\" fill=\"#e2e8f0\">\n"
        <<"<text x=\"48\" y=\""<<y<<"\" font-size=\"22\">TURN-BY-TURN | no live location</text>\n";
    y+=28;body<<"<text x=\"48\" y=\""<<y<<"\" font-size=\"14\">"<<(d.found?xml("Distance: "+length(d.distance_m)+" | numbered markers match the instructions below"):"NO ROUTE FOUND")<<"</text>\n";y+=30;
    for(const auto& m:d.maneuvers) {
        if(m.route_index>=points.size()) throw std::runtime_error("directions: SVG maneuver point missing");
        auto p=points[m.route_index];double x=std::min(1143.,p.x+12),cy=std::max(121.,p.y-12);
        markers<<"<g data-step=\""<<m.number<<"\"><title>"<<xml(m.instruction)<<"</title>"
            <<"<path d=\"M "<<p.x<<' '<<p.y<<" L "<<x<<' '<<cy<<"\" stroke=\"#e2e8f0\" stroke-width=\"0.6\"/>"
            <<"<circle cx=\""<<x<<"\" cy=\""<<cy<<"\" r=\"8\" fill=\"#e2e8f0\" stroke=\"#101827\"/>"
            <<"<text x=\""<<x<<"\" y=\""<<cy+3<<"\" font-size=\"9\" fill=\"#101827\">"<<m.number<<"</text></g>\n";
        for(const auto& line:wrap(std::to_string(m.number)+". "+m.instruction)) {
            body<<"<text x=\"48\" y=\""<<y<<"\" font-size=\"15\">"<<xml(line)<<"</text>\n";y+=20;
        }
        y+=12;
    }
    y+=10;body<<"<text x=\"48\" y=\""<<y<<"\" font-size=\"14\">Reports: directions_warnings.csv | snapped endpoints | no lane guidance</text>\n";
    y+=32;body<<"</g>\n";markers<<"</g>\n";
    const auto root=svg.find("<svg"),root_end=svg.find('>',root);
    if(root==std::string::npos||root_end==std::string::npos) throw std::runtime_error("directions: SVG root missing");
    auto header=svg.substr(root,root_end-root+1);
    auto attribute=[&](const std::string& key,const std::string& value) {
        auto a=header.find(key+"=\"");if(a==std::string::npos) throw std::runtime_error("directions: SVG canvas attribute missing");
        a+=key.size()+2;auto b=header.find('"',a);header.replace(a,b-a,value);
    };
    auto height=std::to_string(static_cast<unsigned>(std::ceil(y)));
    attribute("height",height);attribute("viewBox","0 0 1200 "+height);svg.replace(root,root_end-root+1,header);
    auto close=svg.rfind("</svg>");if(close==std::string::npos) throw std::runtime_error("directions: SVG end missing");
    std::string extra="<rect id=\"directions-background\" x=\"0\" y=\"1100\" width=\"1200\" height=\""+height+"\" fill=\"#101827\"/>\n"+markers.str()+body.str();
    svg.insert(close,extra);auto rendered=output(path("directions.svg"));rendered<<svg;rendered.close();
}
}
