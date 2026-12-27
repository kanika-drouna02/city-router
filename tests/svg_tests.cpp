#include "routing.hpp"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>

static void check(bool ok,const char* message) {if (!ok) throw std::runtime_error(message);}
static std::string read(const std::string& file) {
    std::ifstream stream(file);check(stream.good(),"missing SVG");
    return std::string(std::istreambuf_iterator<char>(stream),{});
}
int main() {
    const std::string visible="svg-visible-test.svg",missing="svg-no-route-test.svg";
    try {
        city::Graph g;g.points={{-500000,-500000},{-500000,500000},{500000,500000},{500000,-500000}};g.edges.resize(4);
        g.connect(0,1);g.connect(1,2);g.connect(2,3);
        auto route=city::search(g,0,2,true);city::route_svg(visible,g,route,true);
        auto svg=read(visible);
        check(svg.find("viewBox=\"0 0 1200 1100\"")!=std::string::npos,"display coordinate canvas");
        auto roads=svg.find("id=\"road-layer\""),path=svg.find("id=\"route-path\""),markers=svg.find("id=\"endpoint-layer\"");
        check(roads<path&&path<markers,"route drawn above roads and below endpoints");
        auto end=svg.find("/>",path);auto line=svg.substr(path,end-path);
        check(line.find("stroke=\"#ffe34d\"")!=std::string::npos&&line.find("stroke-width=\"1\"")!=std::string::npos,
              "user-selected thin display-width route");
        check(line.find("non-scaling-stroke")!=std::string::npos,"route width survives viewport resize");
        auto points=line.find("points=\"")+8;auto close=line.find('"',points);
        std::istringstream coordinates(line.substr(points,close-points));double x,y,first_y=0,last_y=0;char comma;std::size_t count=0;
        while (coordinates>>x>>comma>>y) {
            check(comma==','&&x>=48&&x<=1152&&y>=112&&y<=964,"route coordinate outside visible map");
            if (count==0) first_y=y;last_y=y;++count;
        }
        check(count==route.path.size()&&first_y>last_y,"complete route and north-up orientation");
        check(svg.find("id=\"start-marker\"")!=std::string::npos&&svg.find("id=\"end-marker\"")!=std::string::npos,
              "endpoint dots present");
        auto marker=svg.substr(svg.find("id=\"end-marker\""),svg.find("</g>",svg.find("id=\"end-marker\""))-svg.find("id=\"end-marker\""));
        check(marker.find("r=\"3\"")!=std::string::npos&&marker.find("<text")==std::string::npos,"small dot-only endpoint");
        auto timed=route;timed.duration_s=120;city::route_svg(visible,g,timed,true,true);auto fastest=read(visible);
        check(fastest.find("FASTEST ROUTE")!=std::string::npos&&fastest.find("2.0 min (model)")!=std::string::npos,"fastest-route metric label");
        city::Result absent;city::route_svg(missing,g,absent,true);auto no_route=read(missing);
        check(no_route.find("NO ROUTE FOUND")!=std::string::npos&&no_route.find("id=\"route-path\"")==std::string::npos,
              "unreachable case cannot resemble a successful empty map");
        std::remove(visible.c_str());std::remove(missing.c_str());
        std::cout<<"SVG route visibility, bounds, layering, north-up and no-route tests passed.\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
