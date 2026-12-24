#include "routing.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

static void check(bool ok,const char* message) {if (!ok) throw std::runtime_error(message);}
template<class F> static void rejects(F f) {bool threw=false;try {f();}catch(const std::exception&) {threw=true;}check(threw,"expected rejection");}
int main() {
    try {
        city::Heap h;city::Random rng(987);double previous=-1;
        for (int i=0;i<10000;++i) h.push({static_cast<double>(rng.next()%1000),0,static_cast<std::size_t>(i)});
        while (!h.empty()) {auto e=h.pop();check(e.priority>=previous,"heap order");previous=e.priority;}
        rejects([&]{h.pop();});
        check(city::parse_uint("4294967295")==4294967295U,"uint max");
        for (auto s:{"","-1","1x","4294967296"}) rejects([&]{city::parse_uint(s);});
        auto p=city::parse_point("-1.25,+3.5");check(p.x==-1.25&&p.y==3.5,"coordinate parse");
        for (auto s:{"nan,0","1e3,0","1,2,3",".,0","1,","1 2,0"}) rejects([&]{city::parse_point(s);});
        city::Graph empty;rejects([&]{city::nearest(empty,{0,0});});
        city::Graph g;g.points={{0,0},{1,0},{2,0},{1,1},{9,9}};g.edges.resize(5);
        g.connect(0,1);g.connect(1,2);g.connect(0,3);g.connect(3,2);
        for (bool a:{false,true}) {
            auto r=city::search(g,0,2,a);check(r.found&&r.distance==2&&r.path==std::vector<std::size_t>({0,1,2}),"known shortest path");
            r=city::search(g,2,2,a);check(r.found&&r.distance==0&&r.path.size()==1,"same endpoint");
            r=city::search(g,0,4,a);check(!r.found&&std::isinf(r.distance)&&r.path.empty(),"unreachable");
        }
        rejects([&]{city::search(g,5,0,true);});
        check(city::nearest(g,{0.5,0})==0,"snap tie is lowest id");
        rejects([]{city::generate(1,1);});
        // Independent all-pairs Floyd-Warshall oracle on several generated cities.
        for (std::uint32_t seed:{1U,42U,123456U}) {
            auto map=city::generate(6,seed),again=city::generate(6,seed);auto n=map.points.size();
            std::vector<double> oracle(n*n,std::numeric_limits<double>::infinity());
            for (std::size_t i=0;i<n;++i) {
                check(map.points[i].x==again.points[i].x&&map.edges[i].size()==again.edges[i].size(),"seed reproducibility");
                oracle[i*n+i]=0;for (auto e:map.edges[i]) oracle[i*n+e.to]=e.weight;
            }
            for (std::size_t k=0;k<n;++k) for (std::size_t i=0;i<n;++i) for (std::size_t j=0;j<n;++j)
                oracle[i*n+j]=std::min(oracle[i*n+j],oracle[i*n+k]+oracle[k*n+j]);
            for (std::size_t i=0;i<n;++i) for (std::size_t j=0;j<n;++j) for (bool a:{false,true}) {
                auto r=city::search(map,i,j,a);check(r.found&&std::abs(r.distance-oracle[i*n+j])<1e-8,"oracle shortest distance");
                check(r.path.front()==i&&r.path.back()==j,"path endpoints");
                double length=0;
                for (std::size_t k=1;k<r.path.size();++k) {
                    bool connected=false;for (auto e:map.edges[r.path[k-1]]) if (e.to==r.path[k]) {length+=e.weight;connected=true;break;}
                    check(connected,"path follows roads");
                }
                check(std::abs(length-r.distance)<1e-8,"path length");
            }
        }
        std::cout<<"All routing, oracle, heap, parser, and reproducibility tests passed.\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
