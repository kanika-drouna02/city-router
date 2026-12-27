#include "routing.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <stdexcept>

namespace city {
double distance(Point a, Point b) { return std::hypot(a.x-b.x, a.y-b.y); }
void Graph::connect(std::size_t a, std::size_t b) {
    const double w = distance(points.at(a), points.at(b));
    edges.at(a).push_back({b,w}); edges.at(b).push_back({a,w});
}
std::uint32_t Random::next() {
    state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state;
}
double Random::unit() { return static_cast<double>(next()) / 4294967296.0; }
bool Heap::before(const Entry& a, const Entry& b) {
    return a.priority < b.priority || (a.priority == b.priority && a.node < b.node);
}
void Heap::push(Entry e) {
    data.push_back(e); std::size_t i = data.size()-1;
    while (i) { const auto p=(i-1)/2; if (!before(data[i],data[p])) break;
        std::swap(data[i],data[p]); i=p; }
}
Entry Heap::pop() {
    if (empty()) throw std::logic_error("pop from empty heap");
    Entry e=data.front(); data.front()=data.back(); data.pop_back();
    std::size_t i=0;
    while (2*i+1<data.size()) {
        auto c=2*i+1;
        if (c+1<data.size() && before(data[c+1],data[c])) ++c;
        if (!before(data[c],data[i])) break;
        std::swap(data[c],data[i]); i=c;
    }
    return e;
}
Graph generate(std::size_t side, std::uint32_t seed) {
    if (side<2 || side>500) throw std::invalid_argument("side must be 2..500");
    Graph g; Random rng(seed); g.points.reserve(side*side); g.edges.resize(side*side);
    for (std::size_t y=0;y<side;++y) for (std::size_t x=0;x<side;++x)
        g.points.push_back({100.0*x+25.0*(rng.unit()-0.5),100.0*y+25.0*(rng.unit()-0.5)});
    // Every horizontal street and the western spine guarantee connectivity.
    // Remaining north/south streets contain gaps; occasional diagonals add avenues.
    for (std::size_t y=0;y<side;++y) for (std::size_t x=0;x<side;++x) {
        auto i=y*side+x;
        if (x+1<side) g.connect(i,i+1);
        if (y+1<side && (x==0 || rng.unit()>0.22)) g.connect(i,i+side);
        if (x+1<side && y+1<side && rng.unit()<0.08) g.connect(i,i+side+1);
    }
    return g;
}
std::size_t nearest(const Graph& g, Point p) {
    if (g.points.empty() || !std::isfinite(p.x) || !std::isfinite(p.y))
        throw std::invalid_argument("invalid coordinate or empty map");
    std::size_t best=0; double d=distance(g.points[0],p);
    for (std::size_t i=1;i<g.points.size();++i) {
        double v=distance(g.points[i],p); if (v<d) {d=v;best=i;}
    }
    return best;
}
static Result search_impl(const Graph& g, std::size_t start, std::size_t goal, bool astar,
                          const std::vector<std::size_t>* physical,double heuristic_per_m) {
    if (start>=g.points.size() || goal>=g.points.size()) throw std::out_of_range("route endpoint");
    const auto n=g.points.size();
    std::vector<double> dist(n,std::numeric_limits<double>::infinity());
    std::vector<std::size_t> parent(n,n),parent_arc(n,no_arc); Heap heap; Result r;
    if (!std::isfinite(heuristic_per_m)||heuristic_per_m<0) throw std::invalid_argument("invalid heuristic scale");
    auto heuristic=[&](std::size_t v) {return astar?heuristic_per_m*distance(g.points[v],g.points[goal]):0.0;};
    dist[start]=0; heap.push({heuristic(start),0,start}); ++r.pushed;
    while (!heap.empty()) {
        auto e=heap.pop(); if (e.distance!=dist[e.node]) continue;
        ++r.settled;
        if ((physical?physical->at(e.node):e.node)==goal) {
            r.found=true; r.distance=e.distance;r.cost=e.distance;
            for (auto v=e.node;v!=n;v=parent[v]) {
                r.path.push_back(physical?physical->at(v):v);
                if (parent[v]!=n) r.arcs.push_back(parent_arc[v]);
            }
            std::reverse(r.path.begin(),r.path.end());std::reverse(r.arcs.begin(),r.arcs.end());return r;
        }
        for (const auto& edge:g.edges[e.node]) {
            ++r.relaxed; double d=e.distance+edge.weight;
            if (d<dist[edge.to]) {
                dist[edge.to]=d; parent[edge.to]=e.node;parent_arc[edge.to]=edge.id;
                heap.push({d+heuristic(edge.to),d,edge.to}); ++r.pushed;
            }
        }
    }
    r.distance=r.cost=r.duration_s=std::numeric_limits<double>::infinity(); return r;
}
Result search(const Graph& g,std::size_t start,std::size_t goal,bool astar) {
    return search_impl(g,start,goal,astar,nullptr,1.0);
}
Result search_states(const Graph& g,const std::vector<std::size_t>& physical,
                     std::size_t start,std::size_t goal,bool astar,double heuristic_per_m) {
    if (physical.size()!=g.points.size()) throw std::invalid_argument("invalid state mapping");
    return search_impl(g,start,goal,astar,&physical,heuristic_per_m);
}
std::uint32_t parse_uint(const std::string& s) {
    if (s.empty()) throw std::invalid_argument("expected unsigned integer");
    std::uint64_t v=0;
    for (char c:s) {
        if (c<'0'||c>'9') throw std::invalid_argument("expected unsigned integer: "+s);
        v=v*10+static_cast<unsigned>(c-'0');
        if (v>4294967295ULL) throw std::invalid_argument("integer overflow");
    }
    return static_cast<std::uint32_t>(v);
}
static double decimal(const std::string& s) {
    std::size_t i=0; double v=0,scale=1; bool negative=false,any=false;
    if (i<s.size() && (s[i]=='-'||s[i]=='+')) negative=s[i++]=='-';
    while (i<s.size() && s[i]>='0' && s[i]<='9') {any=true;v=v*10+s[i++]-'0';}
    if (i<s.size() && s[i]=='.') {
        ++i; while (i<s.size() && s[i]>='0' && s[i]<='9') {any=true;scale*=0.1;v+=(s[i++]-'0')*scale;}
    }
    if (!any || i!=s.size() || !std::isfinite(v)) throw std::invalid_argument("invalid decimal: "+s);
    return negative?-v:v;
}
Point parse_point(const std::string& s) {
    auto comma=s.find(','); if (comma==std::string::npos) throw std::invalid_argument("coordinate must be x,y");
    return {decimal(s.substr(0,comma)),decimal(s.substr(comma+1))};
}
static std::ofstream output(const std::string& path) {
    std::ofstream f(path); if (!f) throw std::runtime_error("cannot write "+path);
    f.exceptions(std::ios::badbit|std::ios::failbit); return f;
}
void route_svg(const std::string& file, const Graph& g, const Result& r, bool osm,bool fastest) {
    if (g.points.empty()) throw std::invalid_argument("cannot render an empty map");
    if (r.found&&r.path.empty()) throw std::invalid_argument("found route has no vertices");
    for (auto id:r.path) if (id>=g.points.size()) throw std::out_of_range("SVG route vertex");
    auto f=output(file); double minx=g.points[0].x,miny=g.points[0].y,maxx=minx,maxy=miny;
    for (auto p:g.points) {minx=std::min(minx,p.x);miny=std::min(miny,p.y);maxx=std::max(maxx,p.x);maxy=std::max(maxy,p.y);}
    // Draw in display coordinates, not map meters: the route stays conspicuous
    // when the full city is fitted into an image or a browser viewport.
    constexpr double left=48,top=112,map_width=1104,map_height=852;
    const double dx=std::max(1.0,maxx-minx),dy=std::max(1.0,maxy-miny);
    const double scale=std::min(map_width/dx,map_height/dy);
    const double ox=left+(map_width-dx*scale)/2,oy=top+(map_height-dy*scale)/2;
    auto screen=[&](std::size_t id) {
        auto p=g.points[id];return Point{ox+(p.x-minx)*scale,oy+(osm?maxy-p.y:p.y-miny)*scale};
    };
    f<<std::fixed<<std::setprecision(3);
    f<<"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"1200\" height=\"1100\" viewBox=\"0 0 1200 1100\" role=\"img\" aria-labelledby=\"map-title map-description\">\n"
     <<"<title id=\"map-title\">"<<(osm?"Jaipur road route":"Generated city route")<<"</title>\n"
     <<"<desc id=\"map-description\">"<<(r.found?"The selected route is highlighted in yellow, with green start and red end dots.":"No route was found between the snapped endpoints.")<<"</desc>\n"
     <<"<rect width=\"1200\" height=\"1100\" fill=\"#101827\"/>\n"
     <<"<g font-family=\"sans-serif\" fill=\"#f1f5f9\"><text x=\"48\" y=\"44\" font-size=\"28\" font-weight=\"bold\">"
     <<(osm?"JAIPUR | ":"GENERATED CITY | ")<<(fastest?"FASTEST ROUTE":"SHORTEST ROUTE")<<"</text>\n"
     <<"<text x=\"48\" y=\"77\" font-size=\"18\">";
    if (r.found) {
        f<<std::setprecision(2)<<r.distance/1000.0<<" km | ";
        if (r.duration_s>0) f<<std::setprecision(1)<<r.duration_s/60.0<<" min (model) | ";
        f<<r.path.size()<<" route vertices | ";
    }
    else f<<"NO ROUTE FOUND | ";
    f<<g.points.size()<<" map vertices"<<(osm?" | north up":"")<<"</text></g>\n";
    f<<std::setprecision(3)<<"<g id=\"road-layer\" fill=\"none\" stroke=\"#43546d\" stroke-width=\"0.7\" opacity=\"0.72\">\n";
    std::set<std::pair<std::size_t,std::size_t>> drawn;
    for (std::size_t i=0;i<g.points.size();++i) for (auto e:g.edges[i]) if (drawn.emplace(std::min(i,e.to),std::max(i,e.to)).second) {
        auto a=screen(i),b=screen(e.to);f<<"<path d=\"M "<<a.x<<' '<<a.y<<" L "<<b.x<<' '<<b.y<<"\"/>\n";
    }
    f<<"</g>\n";
    if (r.found) {
        f<<"<g id=\"route-layer\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n";
        for (bool halo:{true,false}) {
            f<<"<polyline id=\""<<(halo?"route-halo":"route-path")<<"\" stroke=\""<<(halo?"#080f1c":"#ffe34d")
             <<"\" stroke-width=\""<<(halo?2:1)<<"\" vector-effect=\"non-scaling-stroke\" points=\"";
            for (auto id:r.path) {auto p=screen(id);f<<p.x<<','<<p.y<<' ';}
            f<<"\"/>\n";
        }
        f<<"</g>\n<g id=\"endpoint-layer\" font-family=\"sans-serif\" font-weight=\"bold\">\n";
        auto marker=[&](std::size_t id,bool start) {
            auto p=screen(id);
            f<<"<g id=\""<<(start?"start-marker":"end-marker")<<"\"><circle cx=\""<<p.x<<"\" cy=\""<<p.y
             <<"\" r=\"3\" fill=\""<<(start?"#40efbf":"#ff7e87")<<"\"/></g>\n";
        };
        marker(r.path.back(),false);marker(r.path.front(),true);
        f<<"</g>\n";
    } else {
        f<<"<g id=\"no-route-message\" font-family=\"sans-serif\" text-anchor=\"middle\">"
         <<"<rect x=\"260\" y=\"455\" width=\"680\" height=\"140\" rx=\"14\" fill=\"#111c2e\" stroke=\"#ff7e87\" stroke-width=\"2\"/>"
         <<"<text x=\"600\" y=\"510\" font-size=\"28\" font-weight=\"bold\" fill=\"#ff7e87\">NO ROUTE FOUND</text>"
         <<"<text x=\"600\" y=\"550\" font-size=\"17\" fill=\"white\">Check summary.txt for access or disconnected endpoints.</text></g>\n";
    }
    f<<"<g font-family=\"sans-serif\" font-size=\"17\"><path d=\"M 48 1008 L 100 1008\" stroke=\"#ffe34d\" stroke-width=\"1\"/>"
     <<"<text x=\"116\" y=\"1014\" fill=\"white\">"<<(fastest?"Fastest route":"Shortest route")<<"</text><text x=\"330\" y=\"1014\" fill=\"#40efbf\">Start</text>"
     <<"<text x=\"450\" y=\"1014\" fill=\"#ff7e87\">End</text><text x=\"570\" y=\"1014\" fill=\"#a2b0c4\">Gray: road geometry</text></g>\n";
    if (osm) {
        f<<"<a href=\"https://www.openstreetmap.org/copyright\"><text x=\"48\" y=\"1060\" font-family=\"sans-serif\" font-size=\"15\" fill=\"#a2b0c4\">&#169; OpenStreetMap contributors | ODbL 1.0</text></a>\n";
    }
    f<<"</svg>\n"; f.close();
}
void chart_svg(const std::string& file,const std::vector<double>& d,const std::vector<double>& a) {
    auto f=output(file); double maximum=1;
    for (double v:d) maximum=std::max(maximum,v);
    for (double v:a) maximum=std::max(maximum,v);
    f<<"<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 1000 440\"><title>Paired search latency in microseconds</title><rect width=\"1000\" height=\"440\" fill=\"#101827\"/><g fill=\"white\" font-family=\"sans-serif\" font-size=\"18\"><text x=\"50\" y=\"32\">Search latency (microseconds) | Dijkstra: blue | A*: green</text><text x=\"50\" y=\"420\">Query index (same seeded endpoints); top of scale: "<<maximum<<" us</text></g>";
    const double step=900.0/d.size();
    for (std::size_t i=0;i<d.size();++i) {
        double hd=330*d[i]/maximum,ha=330*a[i]/maximum;
        f<<"<rect x=\""<<50+i*step<<"\" y=\""<<380-hd<<"\" width=\""<<step*0.45<<"\" height=\""<<hd<<"\" fill=\"#61aaff\"/>";
        f<<"<rect x=\""<<50+i*step+step*0.45<<"\" y=\""<<380-ha<<"\" width=\""<<step*0.45<<"\" height=\""<<ha<<"\" fill=\"#35e6b0\"/>";
    }
    f<<"</svg>\n"; f.close();
}
}
