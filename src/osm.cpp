#include "osm.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace city {
namespace {
[[noreturn]] void invalid(const std::string& reason) {
    throw std::invalid_argument("OSM XML: "+reason);
}
std::uint64_t identifier(const std::string& s) {
    if (s.empty()) invalid("missing identifier");
    std::uint64_t n=0;
    for (char c:s) {
        if (c<'0'||c>'9') invalid("expected positive OSM identifier");
        auto digit=static_cast<unsigned>(c-'0');
        if (n>(std::numeric_limits<std::uint64_t>::max()-digit)/10) invalid("identifier overflow");
        n=n*10+digit;
    }
    if (!n) invalid("zero identifier");
    return n;
}
struct Tag {
    std::string name;
    std::map<std::string,std::string> attributes;
    bool closing=false, self_closing=false;
    const std::string& required(const std::string& key) const {
        auto it=attributes.find(key);if (it==attributes.end()) invalid("missing "+key+" on "+name);
        return it->second;
    }
};
// A deliberately small XML tokenizer: quoted attributes, comments, processing
// instructions and paired/self-closing tags. DTDs are rejected; no entities or
// external resources are expanded. Unused names/text are never interpreted.
class Xml {
    std::string text;
    std::size_t position=0;
    void space() {while (position<text.size()&&std::isspace(static_cast<unsigned char>(text[position]))) ++position;}
    std::string name() {
        auto begin=position;
        while (position<text.size()) {
            auto c=static_cast<unsigned char>(text[position]);
            if (!std::isalnum(c)&&c!='_'&&c!='-'&&c!=':'&&c!='.') break;
            ++position;
        }
        if (begin==position) invalid("expected tag or attribute name");
        return text.substr(begin,position-begin);
    }
public:
    explicit Xml(std::istream& input) {
        char buffer[8192];
        while (input.read(buffer,sizeof(buffer))||input.gcount()) {
            text.append(buffer,static_cast<std::size_t>(input.gcount()));
            if (text.size()>128*1024*1024) invalid("file exceeds 128 MiB limit");
        }
        if (input.bad()) invalid("input read failed");
    }
    bool next(Tag& tag) {
        for (;;) {
            position=text.find('<',position);
            if (position==std::string::npos) return false;
            if (text.compare(position,4,"<!--")==0) {
                auto end=text.find("-->",position+4);if (end==std::string::npos) invalid("unterminated comment");
                position=end+3;continue;
            }
            if (text.compare(position,2,"<?")==0) {
                auto end=text.find("?>",position+2);if (end==std::string::npos) invalid("unterminated declaration");
                position=end+2;continue;
            }
            if (text.compare(position,2,"<!")==0) invalid("DTDs and CDATA are unsupported");
            break;
        }
        tag=Tag{};++position;
        if (position<text.size()&&text[position]=='/') {tag.closing=true;++position;}
        tag.name=name();
        for (;;) {
            space();if (position==text.size()) invalid("unterminated tag");
            if (text[position]=='>') {++position;return true;}
            if (!tag.closing&&text[position]=='/') {
                ++position;if (position==text.size()||text[position++]!='>') invalid("invalid self-closing tag");
                tag.self_closing=true;return true;
            }
            if (tag.closing) invalid("attributes on closing tag");
            auto key=name();space();
            if (position==text.size()||text[position++]!='=') invalid("expected equals");
            space();if (position==text.size()||(text[position]!='\''&&text[position]!='\"')) invalid("expected quoted attribute");
            char quote=text[position++];auto begin=position;
            auto end=text.find(quote,position);if (end==std::string::npos) invalid("unterminated attribute");
            if (!tag.attributes.emplace(key,text.substr(begin,end-begin)).second) invalid("duplicate attribute");
            position=end+1;
        }
    }
};
struct Way {std::uint64_t id=0;std::vector<std::uint64_t> refs;std::map<std::string,std::string> tags;};
std::string value(const Way& w,const std::string& key) {
    auto it=w.tags.find(key);return it==w.tags.end()?"":it->second;
}
bool driveable(const Way& w) {
    const std::string highways[]={"motorway","trunk","primary","secondary","tertiary","unclassified",
        "residential","living_street","service","motorway_link","trunk_link","primary_link","secondary_link","tertiary_link"};
    auto highway=value(w,"highway");
    if (std::find(std::begin(highways),std::end(highways),highway)==std::end(highways)||value(w,"area")=="yes") return false;
    // Most specific motor-car permission wins over the generic access tag.
    for (const auto& key:{"motorcar","motor_vehicle","vehicle","access"}) {
        auto permission=value(w,key);
        if (!permission.empty()) return permission!="no"&&permission!="private";
    }
    return true;
}
int direction(const Way& w) {
    auto d=value(w,"oneway");
    if (d=="-1"||d=="reverse") return -1;
    if (d=="yes"||d=="1"||d=="true") return 1;
    if (d=="no"||d=="0"||d=="false") return 0;
    return value(w,"junction")=="roundabout"||value(w,"highway")=="motorway"?1:0;
}
void deduplicate(Graph& g) {
    for (auto& edges:g.edges) {
        std::sort(edges.begin(),edges.end(),[](Edge a,Edge b){return a.to<b.to;});
        edges.erase(std::unique(edges.begin(),edges.end(),[](Edge a,Edge b){return a.to==b.to;}),edges.end());
    }
}
}
Point OsmMap::project(Point p) const {
    if (!std::isfinite(p.x)||!std::isfinite(p.y)||p.x < -90||p.x > 90||p.y < -180||p.y > 180)
        throw std::invalid_argument("latitude/longitude outside valid range");
    constexpr double radians=3.14159265358979323846/180.0, radius=6371000.0;
    return {(p.y-origin.y)*radians*radius*std::cos(origin.x*radians), (p.x-origin.x)*radians*radius};
}
OsmMap read_osm(std::istream& input,std::size_t limit,Point centre) {
    if ((limit!=0&&limit<2)||limit>250000) throw std::invalid_argument("OSM node limit must be 2..250000, or 0 for all nodes");
    OsmMap result;result.origin=centre;result.project(centre);
    std::map<std::uint64_t,Point> nodes;
    std::vector<Way> ways;std::map<std::uint64_t,bool> way_ids;
    std::vector<std::string> stack;Xml xml(input);Tag tag;Way current;bool root=false,closed=false;
    while (xml.next(tag)) {
        if (tag.closing) {
            if (stack.empty()||stack.back()!=tag.name) invalid("unbalanced closing tag");
            if (tag.name=="way") ways.push_back(std::move(current));
            stack.pop_back();if (stack.empty()) closed=true;
            continue;
        }
        if (stack.empty()) {
            if (root||closed||tag.name!="osm"||tag.required("version")!="0.6") invalid("expected one OSM 0.6 root");
            root=true;
        }
        const std::string parent=stack.empty()?"":stack.back();
        if (tag.name=="remark") invalid("Overpass returned a remark/error; extract may be incomplete");
        if (tag.name=="node"&&parent=="osm") {
            auto id=identifier(tag.required("id"));
            auto p=parse_point(tag.required("lat")+","+tag.required("lon"));result.project(p);
            if (!nodes.emplace(id,p).second) invalid("duplicate node identifier");
        } else if (tag.name=="way"&&parent=="osm") {
            current=Way{};current.id=identifier(tag.required("id"));
            if (!way_ids.emplace(current.id,true).second) invalid("duplicate way identifier");
            if (tag.self_closing) ways.push_back(std::move(current));
        } else if (tag.name=="nd"&&parent=="way") {
            current.refs.push_back(identifier(tag.required("ref")));
        } else if (tag.name=="tag"&&parent=="way") {
            if (!current.tags.emplace(tag.required("k"),tag.required("v")).second) invalid("duplicate way tag");
        }
        if (!tag.self_closing) stack.push_back(tag.name);
        else if (stack.empty()) closed=true;
    }
    if (!root||!closed||!stack.empty()) invalid("missing or incomplete root");
    result.source_nodes=nodes.size();result.source_ways=ways.size();
    std::map<std::uint64_t,std::size_t> indices;
    for (const auto& w:ways) if (driveable(w)) for (auto id:w.refs) {
        if (nodes.find(id)==nodes.end()) invalid("missing node referenced by road "+std::to_string(w.id));
        indices.emplace(id,0);
    }
    if (indices.empty()) invalid("no supported motor roads");
    Graph full;std::vector<std::uint64_t> ids;std::vector<Point> coords;
    for (auto& item:indices) {
        item.second=full.points.size();ids.push_back(item.first);coords.push_back(nodes.at(item.first));
        full.points.push_back(result.project(coords.back()));
    }
    full.edges.resize(full.points.size());Graph weak;weak.points=full.points;weak.edges.resize(full.points.size());
    for (const auto& w:ways) if (driveable(w)) {
        int d=direction(w);
        for (std::size_t i=1;i<w.refs.size();++i) {
            auto a=indices.at(w.refs[i-1]),b=indices.at(w.refs[i]);
            if (a==b||distance(full.points[a],full.points[b])==0) continue;
            double weight=distance(full.points[a],full.points[b]);
            if (d>=0) full.edges[a].push_back({b,weight});
            if (d<=0) full.edges[b].push_back({a,weight});
            weak.connect(a,b);
        }
    }
    deduplicate(full);deduplicate(weak);result.road_nodes=full.points.size();
    // Largest weak component; ascending OSM IDs resolve equal-size ties.
    std::vector<bool> seen(full.points.size(),false);std::vector<std::size_t> largest;
    for (std::size_t i=0;i<seen.size();++i) if (!seen[i]) {
        std::vector<std::size_t> component{i};seen[i]=true;
        for (std::size_t k=0;k<component.size();++k) for (auto e:weak.edges[component[k]])
            if (!seen[e.to]) {seen[e.to]=true;component.push_back(e.to);}
        if (component.size()>largest.size()) largest=std::move(component);
    }
    result.component_nodes=largest.size();
    if (limit==0) {
        result.graph=std::move(full);result.osm_ids=std::move(ids);result.latlon=std::move(coords);
        return result;
    }
    if (largest.size()<2) invalid("no connected road segments");
    std::size_t start=largest[0];
    for (auto i:largest) if (distance(full.points[i],{0,0})<distance(full.points[start],{0,0}) ||
        (distance(full.points[i],{0,0})==distance(full.points[start],{0,0})&&i<start)) start=i;
    std::vector<double> dist(full.points.size(),std::numeric_limits<double>::infinity());
    std::vector<bool> retained(full.points.size(),false);Heap heap;dist[start]=0;heap.push({0,0,start});
    std::size_t count=0;
    while (!heap.empty()&&count<limit) {
        auto top=heap.pop();if (top.distance!=dist[top.node]||retained[top.node]) continue;
        retained[top.node]=true;++count;
        for (auto e:weak.edges[top.node]) if (top.distance+e.weight<dist[e.to]) {
            dist[e.to]=top.distance+e.weight;heap.push({dist[e.to],dist[e.to],e.to});
        }
    }
    std::vector<std::size_t> remap(full.points.size(),full.points.size());
    for (std::size_t i=0;i<full.points.size();++i) if (retained[i]) {
        remap[i]=result.graph.points.size();result.graph.points.push_back(full.points[i]);
        result.latlon.push_back(coords[i]);result.osm_ids.push_back(ids[i]);
    }
    result.graph.edges.resize(result.graph.points.size());
    for (std::size_t i=0;i<full.points.size();++i) if (retained[i]) for (auto e:full.edges[i])
        if (retained[e.to]) result.graph.edges[remap[i]].push_back({remap[e.to],e.weight});
    return result;
}
}
