#include "car.hpp"
#include "scenario.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

namespace city {
namespace {
std::string get(const Tags& tags,const std::string& key) {
    auto it=tags.find(key);return it==tags.end()?"":it->second;
}
bool yes(const std::string& s) {return s=="yes"||s=="true"||s=="1";}
bool includes(const std::string& list,const std::string& item) {
    std::size_t begin=0;
    while (begin<=list.size()) {
        auto end=list.find(';',begin);auto part=list.substr(begin,end-begin);
        auto first=part.find_first_not_of(" \t"),last=part.find_last_not_of(" \t");
        if (first!=std::string::npos&&part.substr(first,last-first+1)==item) return true;
        if (end==std::string::npos) break;
        begin=end+1;
    }
    return false;
}
std::string permission(const Tags& tags,const std::string& direction="") {
    for (const auto& mode:{"motorcar","motor_vehicle","vehicle","access"}) {
        auto p=direction.empty()?"":get(tags,std::string(mode)+":"+direction);
        if (!p.empty()) return p;
        p=get(tags,mode);if (!p.empty()) return p;
    }
    return "";
}
bool permitted(const std::string& p) {
    return p.empty()||p=="yes"||p=="permissive"||p=="designated"||p=="official";
}
bool conditional(const Tags& t) {
    for (const auto& item:t) if (item.first.find(":conditional")!=std::string::npos) {
        for (const auto& prefix:{"access","vehicle","motor_vehicle","motorcar","oneway","maxwidth","maxheight","maxweight"})
            if (item.first==std::string(prefix)+":conditional"||item.first.find(std::string(prefix)+":")==0) return true;
    }
    return false;
}
std::string dimensions(const Tags& tags,const CarProfile& profile) {
    const std::tuple<const char*,double,const char*> limits[]={
        {"maxwidth",profile.width_m,"m"},{"maxwidth:physical",profile.width_m,"m"},
        {"maxheight",profile.height_m,"m"},{"maxheight:physical",profile.height_m,"m"},
        {"maxweight",profile.weight_t,"t"}};
    for (const auto& item:limits) {
        auto raw=get(tags,std::get<0>(item));if (raw.empty()||raw=="none") continue;
        auto s=raw;while (!s.empty()&&s.back()==' ') s.pop_back();
        auto unit=std::string(std::get<2>(item));
        if (s.size()>=unit.size()&&s.substr(s.size()-unit.size())==unit) s.resize(s.size()-unit.size());
        while (!s.empty()&&s.back()==' ') s.pop_back();
        try {
            auto limit=parse_point(s+",0").x;
            if (limit<=0||std::get<1>(item)>limit) return std::string(std::get<0>(item))+"="+raw;
        } catch (const std::exception&) {return std::string("unsupported ")+std::get<0>(item)+"="+raw;}
    }
    return "";
}
std::string node_policy(const Tags& tags,const CarProfile& profile) {
    auto barrier=get(tags,"barrier"),p=permission(tags);
    if (conditional(tags)) return "conditional node rule requires a time-aware profile";
    if (!permitted(p)) return "node access="+p;
    auto size=dimensions(tags,profile);if (!size.empty()) return size;
    if (yes(get(tags,"locked"))) return "locked node";
    if (barrier.empty()||barrier=="no"||barrier=="entrance"||barrier=="toll_booth"||barrier=="cattle_grid") return "";
    if (barrier=="gate"||barrier=="lift_gate"||barrier=="swing_gate"||barrier=="sliding_gate"||barrier=="chain") {
        return p.empty()?"barrier="+barrier+" without affirmative car access":"";
    }
    // Physical obstructions and unknown barrier types are conservatively blocked.
    return "barrier="+barrier;
}
std::string way_policy(const Tags& tags,const CarProfile& profile,bool forward) {
    if (conditional(tags)) return "conditional way rule requires a time-aware profile";
    for (const auto& key:{"oneway:motorcar","oneway:motor_vehicle","oneway:vehicle","oneway"}) {
        auto d=get(tags,key);if (d.empty()) continue;
        if (d!="yes"&&d!="1"&&d!="true"&&d!="no"&&d!="0"&&d!="false"&&d!="-1"&&d!="reverse") return "unsupported oneway="+d;
        break;
    }
    auto p=permission(tags,forward?"forward":"backward");
    if (!permitted(p)) return "way access="+p;
    if (get(tags,"impassable")=="yes"||get(tags,"smoothness")=="impassable") return "impassable way";
    return dimensions(tags,profile);
}
[[noreturn]] void rule_error(std::uint64_t id,const std::string& why) {
    throw std::invalid_argument("restriction "+std::to_string(id)+": "+why);
}
struct Trie {
    std::map<std::size_t,std::size_t> children;
    std::map<std::uint64_t,std::set<std::size_t>> only;
    std::size_t failure=0,last=no_arc;
    bool forbidden=false;
};
}
CarRouter prepare_car(const OsmMap& map,const CarProfile& profile) {
    for (auto value:{profile.width_m,profile.height_m,profile.weight_t})
        if (!std::isfinite(value)||value<=0) throw std::invalid_argument("car dimensions and weight must be finite and positive");
    const auto& g=map.graph;const auto n=g.points.size();
    if (!n||map.node_tags.size()!=n||map.osm_ids.size()!=n) throw std::invalid_argument("incomplete OSM car metadata");
    CarRouter car;car.profile=profile;car.node_reasons.resize(n);
    std::map<std::uint64_t,std::size_t> node_index;
    std::map<std::uint64_t,std::vector<std::size_t>> by_way;
    std::vector<std::vector<std::size_t>> outgoing(n);
    for (std::size_t i=0;i<n;++i) {
        node_index.emplace(map.osm_ids[i],i);
        if (!get(map.node_tags[i],"barrier").empty()) ++car.barrier_nodes;
        car.node_reasons[i]=node_policy(map.node_tags[i],profile);
        if (!car.node_reasons[i].empty()) ++car.blocked_nodes;
    }
    for (std::size_t i=0;i<n;++i) for (auto edge:g.edges[i]) {
        if (edge.id!=car.arcs.size()) throw std::invalid_argument("OSM arcs must have stable consecutive IDs");
        CarArc arc{};arc.from=i;arc.edge=edge;
        auto tags=map.way_tags.find(edge.way);if (tags==map.way_tags.end()) throw std::invalid_argument("missing OSM way tags");
        arc.reason=way_policy(tags->second,profile,edge.forward);
        if (arc.reason.empty()&&!car.node_reasons[i].empty()) arc.reason="from: "+car.node_reasons[i];
        if (arc.reason.empty()&&!car.node_reasons[edge.to].empty()) arc.reason="to: "+car.node_reasons[edge.to];
        arc.allowed=arc.reason.empty();arc.profile_allowed=arc.allowed;if (!arc.allowed) ++car.blocked_arcs;
        by_way[edge.way].push_back(edge.id);outgoing[i].push_back(edge.id);car.arcs.push_back(std::move(arc));
    }
    for (const auto& rule:map.restrictions) {
        auto relation_type=get(rule.tags,"type");
        if (relation_type!="restriction"&&relation_type!="restriction:motorcar"&&relation_type!="restriction:motor_vehicle"&&relation_type!="restriction:vehicle") continue;
        RuleReport report{rule.id,"inactive","",0};
        auto except=get(rule.tags,"except");
        if (includes(except,"motorcar")||includes(except,"motor_vehicle")||includes(except,"vehicle")) {
            report.status="excepted";report.detail="car vehicle exception";++car.excepted_rules;car.reports.push_back(report);continue;
        }
        for (const auto& key:{"restriction:conditional","restriction:vehicle:conditional","restriction:motor_vehicle:conditional","restriction:motorcar:conditional"})
            if (!get(rule.tags,key).empty()) rule_error(rule.id,"conditional restrictions need a time-aware profile");
        std::string kind;
        for (const auto& key:{"restriction:motorcar","restriction:motor_vehicle","restriction:vehicle","restriction"}) {
            kind=get(rule.tags,key);if (!kind.empty()) break;
        }
        if (kind.empty()) {report.detail="restriction is not for cars";car.reports.push_back(report);continue;}
        const std::set<std::string> supported={"no_left_turn","no_right_turn","no_straight_on","no_u_turn","no_entry","no_exit",
            "only_left_turn","only_right_turn","only_straight_on","only_u_turn"};
        if (!supported.count(kind)) rule_error(rule.id,"unsupported type "+kind);
        bool only=kind.find("only_")==0;
        std::set<std::uint64_t> from,to;std::vector<std::uint64_t> via_ways;std::uint64_t via_node=0;
        for (const auto& member:rule.members) {
            if (member.role=="from"||member.role=="to") {
                if (member.type!="way") rule_error(rule.id,"from/to member is not a way");
                (member.role=="from"?from:to).insert(member.ref);
            } else if (member.role=="via") {
                if (member.type=="way") via_ways.push_back(member.ref);
                else if (member.type=="node"&&!via_node) via_node=member.ref;
                else rule_error(rule.id,"invalid via member");
            } else if (member.role!="location_hint") rule_error(rule.id,"unknown member role");
        }
        if (from.empty()||to.empty()||(!via_node&&via_ways.empty())||(via_node&&!via_ways.empty())) rule_error(rule.id,"incomplete or mixed members");
        if ((from.size()!=1&&kind!="no_entry")||(to.size()!=1&&kind!="no_exit")) rule_error(rule.id,"invalid from/to cardinality");
        for (auto id:from) if (!map.way_tags.count(id)) rule_error(rule.id,"missing source from way "+std::to_string(id));
        for (auto id:to) if (!map.way_tags.count(id)) rule_error(rule.id,"missing source to way "+std::to_string(id));
        std::set<std::uint64_t> visited_via;
        for (auto id:via_ways) {
            if (!map.way_tags.count(id)) rule_error(rule.id,"missing source via way");
            if (!visited_via.insert(id).second||from.count(id)||to.count(id)) rule_error(rule.id,"repeated or overlapping via way");
        }
        std::set<std::vector<std::size_t>> sequences;
        for (auto from_way:from) for (auto incoming:by_way[from_way]) {
            const auto& in=car.arcs[incoming];
            const auto before=sequences.size();bool triggered=false;
            if (via_node) {
                auto via=node_index.find(via_node);if (via==node_index.end()||in.edge.to!=via->second) continue;
                triggered=true;
                for (auto next:outgoing[in.edge.to]) {
                    const auto& out=car.arcs[next];if (!to.count(out.edge.way)) continue;
                    if (from.count(out.edge.way)) {
                        bool reverse=out.edge.to==in.from&&out.edge.segment==in.edge.segment;
                        bool uturn=kind=="no_u_turn"||kind=="only_u_turn";
                        if (uturn!=reverse) continue;
                    }
                    sequences.insert({incoming,next});
                }
            } else {
                std::vector<std::size_t> path{incoming};std::set<std::pair<std::size_t,std::size_t>> visited;
                std::function<void(std::size_t,std::size_t)> walk;
                walk=[&](std::size_t node,std::size_t stage) {
                    if (path.size()>4096||sequences.size()>4096) rule_error(rule.id,"via-way expansion exceeds supported size");
                    if (!visited.emplace(stage,node).second) return;
                    for (auto next:outgoing[node]) {
                        const auto& out=car.arcs[next];
                        if (stage+1==via_ways.size()&&to.count(out.edge.way)) {
                            auto complete=path;complete.push_back(next);sequences.insert(std::move(complete));
                        }
                        std::size_t next_stage=stage;
                        if (out.edge.way!=via_ways[stage]) {
                            if (stage+1<via_ways.size()&&out.edge.way==via_ways[stage+1]) next_stage=stage+1;
                            else continue;
                        }
                        path.push_back(next);walk(out.edge.to,next_stage);path.pop_back();
                    }
                    visited.erase({stage,node});
                };
                // Enter the first via way before any exits can be matched.
                for (auto next:outgoing[in.edge.to]) if (car.arcs[next].edge.way==via_ways[0]) {
                    triggered=true;
                    visited.insert({0,in.edge.to});path.push_back(next);
                    walk(car.arcs[next].edge.to,0);path.pop_back();visited.clear();
                }
            }
            if (only&&triggered&&sequences.size()==before)
                rule_error(rule.id,"only-turn entry has no complete allowed exit; use the full graph or a complete extract");
        }
        if (sequences.empty()) {
            report.detail="no complete directed movement in retained geometry";
            for (auto id:from) if (by_way[id].empty()) report.detail="from way "+std::to_string(id)+" excluded by road/access filter or crop";
            for (auto id:to) if (by_way[id].empty()) report.detail="to way "+std::to_string(id)+" excluded by road/access filter or crop";
        }
        else {
            report.status="applied";report.detail=via_node?"via-node "+kind:"via-way "+kind;
            report.patterns=sequences.size();++car.applied_rules;
            for (const auto& sequence:sequences) car.patterns.push_back({rule.id,only,sequence});
        }
        car.reports.push_back(std::move(report));
    }
    // Prefix automaton: history is retained exactly while it can affect a rule.
    // Failure links keep overlapping restriction sequences active.
    std::vector<Trie> trie(1);
    for (const auto& pattern:car.patterns) {
        std::size_t state=0;
        for (std::size_t i=0;i<pattern.arcs.size();++i) {
            auto arc=pattern.arcs[i];
            if (i&&pattern.only) trie[state].only[pattern.relation].insert(arc);
            auto found=trie[state].children.find(arc);
            if (found==trie[state].children.end()) {
                auto next=trie.size();trie[state].children.emplace(arc,next);trie.emplace_back();trie.back().last=arc;state=next;
            } else state=found->second;
        }
        if (!pattern.only) trie[state].forbidden=true;
    }
    std::vector<std::size_t> queue;
    for (auto child:trie[0].children) queue.push_back(child.second);
    for (std::size_t i=0;i<queue.size();++i) {
        auto state=queue[i];
        for (auto child:trie[state].children) {
            auto fallback=trie[state].failure;
            while (fallback&&!trie[fallback].children.count(child.first)) fallback=trie[fallback].failure;
            auto found=trie[fallback].children.find(child.first);
            trie[child.second].failure=found==trie[fallback].children.end()?0:found->second;
            trie[child.second].forbidden=trie[child.second].forbidden||trie[trie[child.second].failure].forbidden;
            queue.push_back(child.second);
        }
    }
    car.states.points=g.points;car.physical.reserve(n+trie.size()-1);
    for (std::size_t i=0;i<n;++i) car.physical.push_back(i);
    for (std::size_t i=1;i<trie.size();++i) {
        auto node=car.arcs[trie[i].last].edge.to;car.states.points.push_back(g.points[node]);car.physical.push_back(node);
    }
    car.states.edges.resize(car.states.points.size());
    for (std::size_t s=0;s<car.states.points.size();++s) {
        auto history=s<n?0:s-n+1;auto node=car.physical[s];
        for (auto id:outgoing[node]) {
            const auto& arc=car.arcs[id];if (!arc.allowed) continue;
            bool allowed=true;
            for (auto prefix=history;prefix;prefix=trie[prefix].failure)
                for (const auto& choice:trie[prefix].only) if (!choice.second.count(id)) allowed=false;
            if (!allowed) continue;
            auto next=history;
            while (next&&!trie[next].children.count(id)) next=trie[next].failure;
            auto match=trie[next].children.find(id);next=match==trie[next].children.end()?0:match->second;
            if (trie[next].forbidden) continue;
            auto edge=arc.edge;edge.to=next?n+next-1:arc.edge.to;car.states.edges[s].push_back(edge);
        }
    }
    initialize_speed_model(car,map);
    return car;
}
Result search_car(const CarRouter& car,std::size_t start,std::size_t goal,bool astar) {
    if (start>=car.node_reasons.size()||goal>=car.node_reasons.size()) throw std::out_of_range("car endpoint");
    if (!car.node_reasons[start].empty()||!car.node_reasons[goal].empty()) {
        Result r;r.distance=r.cost=r.duration_s=std::numeric_limits<double>::infinity();return r;
    }
    auto r=search_states(car.states,car.physical,start,goal,astar,car.heuristic_per_m);
    if (r.found) {
        r.distance=0;r.duration_s=0;
        for (auto id:r.arcs) {r.distance+=car.arcs[id].edge.weight;r.duration_s+=car.arcs[id].time_s;}
    }
    return r;
}
bool valid_car_route(const CarRouter& car,const Result& route,std::size_t start,std::size_t goal) {
    if (!route.found) return route.path.empty()&&route.arcs.empty()&&std::isinf(route.distance);
    if (route.path.empty()||route.path.front()!=start||route.path.back()!=goal||route.arcs.size()+1!=route.path.size()) return false;
    for (auto node:route.path) if (node>=car.node_reasons.size()||!car.node_reasons[node].empty()) return false;
    double distance=0;
    for (std::size_t i=0;i<route.arcs.size();++i) {
        auto id=route.arcs[i];if (id>=car.arcs.size()) return false;
        const auto& arc=car.arcs[id];
        if (!arc.allowed||arc.from!=route.path[i]||arc.edge.to!=route.path[i+1]) return false;
        distance+=arc.edge.weight;
    }
    if (std::abs(distance-route.distance)>1e-8*std::max(1.0,distance)) return false;
    // Direct suffix matching is intentionally separate from the search automaton.
    for (std::size_t i=0;i<route.arcs.size();++i) {
        std::map<std::pair<std::uint64_t,std::vector<std::size_t>>,std::set<std::size_t>> allowed;
        for (const auto& pattern:car.patterns) {
            auto length=pattern.arcs.size();
            if (!pattern.only) {
                if (i+1>=length&&std::equal(pattern.arcs.begin(),pattern.arcs.end(),route.arcs.begin()+static_cast<std::ptrdiff_t>(i+1-length))) return false;
            } else for (std::size_t k=1;k<length&&k<=i;++k)
                if (std::equal(pattern.arcs.begin(),pattern.arcs.begin()+static_cast<std::ptrdiff_t>(k),route.arcs.begin()+static_cast<std::ptrdiff_t>(i-k))) {
                    std::vector<std::size_t> prefix(pattern.arcs.begin(),pattern.arcs.begin()+static_cast<std::ptrdiff_t>(k));
                    allowed[{pattern.relation,std::move(prefix)}].insert(pattern.arcs[k]);
                }
        }
        for (const auto& choice:allowed) if (!choice.second.count(route.arcs[i])) return false;
    }
    return true;
}
}
