#include "scenario.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>

namespace city {
namespace {
std::string trim(const std::string& s) {
    auto first=s.find_first_not_of(" \t\r\n"),last=s.find_last_not_of(" \t\r\n");
    return first==std::string::npos?"":s.substr(first,last-first+1);
}
[[noreturn]] void invalid(std::size_t row,const std::string& message) {
    throw std::invalid_argument("scenario CSV record "+std::to_string(row)+": "+message);
}
std::vector<std::vector<std::string>> csv(std::istream& input) {
    std::string text;char buffer[8192];
    while (input.read(buffer,sizeof(buffer))||input.gcount()) {
        text.append(buffer,static_cast<std::size_t>(input.gcount()));
        if (text.size()>16*1024*1024) throw std::invalid_argument("scenario CSV exceeds 16 MiB");
    }
    if (input.bad()) throw std::runtime_error("scenario CSV read failed");
    if (text.compare(0,3,"\xef\xbb\xbf")==0) text.erase(0,3);
    enum State {Start,Plain,Quoted,AfterQuote};State state=Start;
    std::vector<std::vector<std::string>> records;std::vector<std::string> row;std::string field;
    auto cell=[&] {row.push_back(field);field.clear();state=Start;};
    auto record=[&] {
        cell();bool empty=true;for (const auto& value:row) if (!trim(value).empty()) empty=false;
        if (!empty) records.push_back(std::move(row));
        row.clear();
        if (records.size()>100001) throw std::invalid_argument("scenario CSV exceeds 100000 data rows");
    };
    for (std::size_t i=0;i<text.size();++i) {
        char c=text[i];
        if (state==Start&&row.empty()&&field.empty()&&c=='#') {
            while (i<text.size()&&text[i]!='\n') ++i;
            continue;
        }
        if (state==Quoted) {
            if (c=='"') {
                if (i+1<text.size()&&text[i+1]=='"') {field+='"';++i;}
                else state=AfterQuote;
            } else field+=c;
            continue;
        }
        if (c==',') {cell();continue;}
        if (c=='\n'||c=='\r') {
            record();if (c=='\r'&&i+1<text.size()&&text[i+1]=='\n') ++i;continue;
        }
        if (state==AfterQuote) {
            if (c!=' '&&c!='\t') invalid(records.size()+1,"unexpected character after quoted field");
        } else if (c=='"') {
            if (state!=Start) invalid(records.size()+1,"quote inside unquoted field");
            state=Quoted;
        } else {field+=c;state=Plain;}
    }
    if (state==Quoted) invalid(records.size()+1,"unterminated quoted field");
    if (!field.empty()||!row.empty()||state==AfterQuote) record();
    return records;
}
std::uint64_t integer(const std::string& value,std::size_t row) {
    auto s=trim(value);if (s.empty()) invalid(row,"expected unsigned integer");
    std::uint64_t result=0;
    for (char c:s) {
        if (c<'0'||c>'9') invalid(row,"expected unsigned integer: "+s);
        auto digit=static_cast<unsigned>(c-'0');
        if (result>(std::numeric_limits<std::uint64_t>::max()-digit)/10) invalid(row,"integer overflow");
        result=result*10+digit;
    }
    return result;
}
Selector selector(const std::vector<std::string>& row,std::size_t index) {
    Selector s;s.way=integer(row[0],index);if (!s.way) invalid(index,"way ID must be positive");
    auto segment=trim(row[1]);
    if (segment!="*") {
        auto number=integer(segment,index);
        if (number>=no_arc) invalid(index,"segment index overflow");
        s.segment=static_cast<std::size_t>(number);
    }
    s.direction=trim(row[2]);
    if (s.direction!="both"&&s.direction!="forward"&&s.direction!="backward") invalid(index,"direction must be forward, backward or both");
    return s;
}
void header(const std::vector<std::vector<std::string>>& rows,const std::vector<std::string>& expected) {
    if (rows.empty()||rows.front().size()!=expected.size()) invalid(1,"missing or invalid header");
    for (std::size_t i=0;i<expected.size();++i) if (trim(rows.front()[i])!=expected[i]) invalid(1,"expected column "+expected[i]);
}
double positive_speed(const std::string& text,std::size_t row) {
    double value;
    try {value=parse_point(trim(text)+",0").x;}catch(const std::exception&) {invalid(row,"speed_kph must be a finite decimal");}
    if (!std::isfinite(value)||value<=0||value>300) invalid(row,"speed_kph must be greater than 0 and at most 300; use a closure for a stopped road");
    return value;
}
std::string get(const Tags& tags,const std::string& key) {
    auto it=tags.find(key);return it==tags.end()?"":it->second;
}
double default_speed(const std::string& highway) {
    if (highway=="motorway") return 90;
    if (highway=="trunk") return 60;
    if (highway=="primary") return 50;
    if (highway=="secondary") return 40;
    if (highway=="tertiary") return 35;
    if (highway=="living_street") return 10;
    if (highway=="service") return 15;
    if (highway=="residential") return 25;
    return 30; // unclassified and link roads: an explicit model assumption
}
double numeric_limit(const std::string& raw) {
    auto s=trim(raw);double multiplier=1;
    const std::pair<std::string,double> units[]={{" km/h",1},{" kph",1},{" mph",1.609344}};
    for (const auto& unit:units) if (s.size()>unit.first.size()&&s.substr(s.size()-unit.first.size())==unit.first) {
        s.resize(s.size()-unit.first.size());multiplier=unit.second;break;
    }
    try {
        double speed=parse_point(trim(s)+",0").x*multiplier;
        return speed>0&&speed<=300?speed:0;
    } catch(const std::exception&) {return 0;}
}
void travel_time(CarArc& arc) {
    arc.time_s=arc.edge.weight*3.6/arc.speed_kph;
    if (!std::isfinite(arc.time_s)||arc.time_s<=0) throw std::invalid_argument("scenario produces invalid travel time on arc "+std::to_string(arc.edge.id));
}
bool matches(const Selector& s,const CarArc& arc) {
    return s.way==arc.edge.way&&(s.segment==no_arc||s.segment==arc.edge.segment)&&
        (s.direction=="both"||(s.direction=="forward")==arc.edge.forward);
}
void validate_selector(const Selector& s,std::size_t row) {
    if (!s.way||(s.direction!="both"&&s.direction!="forward"&&s.direction!="backward"))
        invalid(row,"invalid way ID or direction");
}
}
std::vector<Closure> read_closures(std::istream& input) {
    auto rows=csv(input);header(rows,{"way_id","segment","direction","reason"});std::vector<Closure> result;
    for (std::size_t i=1;i<rows.size();++i) {
        if (rows[i].size()!=4) invalid(i+1,"closure row needs four fields");
        result.push_back({selector(rows[i],i+1),rows[i][3],i+1});
    }
    return result;
}
std::vector<Traffic> read_traffic(std::istream& input) {
    auto rows=csv(input);header(rows,{"way_id","segment","direction","speed_kph","reason"});std::vector<Traffic> result;
    for (std::size_t i=1;i<rows.size();++i) {
        if (rows[i].size()!=5) invalid(i+1,"traffic row needs five fields");
        result.push_back({selector(rows[i],i+1),positive_speed(rows[i][3],i+1),rows[i][4],i+1});
    }
    return result;
}
void initialize_speed_model(CarRouter& car,const OsmMap& map) {
    for (auto& arc:car.arcs) {
        const auto& tags=map.way_tags.at(arc.edge.way);auto highway=get(tags,"highway");
        double speed=default_speed(highway);arc.speed_source="assumed class default: "+highway;
        auto direction=arc.edge.forward?"forward":"backward";
        const std::string keys[]={std::string("maxspeed:motorcar:")+direction,"maxspeed:motorcar",
            std::string("maxspeed:motor_vehicle:")+direction,"maxspeed:motor_vehicle",std::string("maxspeed:")+direction,"maxspeed"};
        for (const auto& key:keys) {
            auto raw=get(tags,key);if (raw.empty()) continue;
            auto cap=numeric_limit(raw);
            if (cap>0) {speed=std::min(speed,cap);arc.speed_source+="; capped by "+key+"="+raw;}
            else arc.speed_source+="; nonnumeric/unsupported "+key+"="+raw;
            break;
        }
        for (const auto& tag:tags) if (tag.first.find("maxspeed")==0&&tag.first.find(":conditional")!=std::string::npos)
            arc.speed_source+="; conditional speed not evaluated";
        arc.base_speed_kph=arc.speed_kph=speed;travel_time(arc);
    }
}
CarRouter with_scenario(const CarRouter& baseline,const Scenario& scenario,Objective objective) {
    if (baseline.scenario_applied) throw std::invalid_argument("scenario is already frozen; start from the unmodified baseline");
    CarRouter car=baseline;car.scenario_applied=true;car.objective=objective;
    std::map<std::uint64_t,std::vector<std::size_t>> by_way;
    for (const auto& arc:car.arcs) by_way[arc.edge.way].push_back(arc.edge.id);
    std::vector<bool> closures(car.arcs.size(),false),traffic(car.arcs.size(),false);
    for (const auto& row:scenario.closures) {
        validate_selector(row.selector,row.row);
        std::size_t matched=0;
        for (auto id:by_way[row.selector.way]) if (matches(row.selector,car.arcs[id])) {
            if (closures[id]) invalid(row.row,"overlapping closure selectors on arc "+std::to_string(id));
            closures[id]=true;++matched;++car.closure_arcs;
            auto& arc=car.arcs[id];arc.closed=true;
            if (arc.allowed) {arc.allowed=false;++car.blocked_arcs;}
            arc.reason+=(arc.reason.empty()?"":"; ")+std::string("scenario closure")+(row.reason.empty()?"":": "+row.reason);
        }
        if (!matched) invalid(row.row,"closure selector matches no retained directed arc (check map, crop and direction)");
    }
    for (const auto& row:scenario.traffic) {
        validate_selector(row.selector,row.row);
        if (!std::isfinite(row.speed_kph)||row.speed_kph<=0||row.speed_kph>300) invalid(row.row,"invalid speed_kph");
        std::size_t matched=0;
        for (auto id:by_way[row.selector.way]) if (matches(row.selector,car.arcs[id])) {
            if (traffic[id]) invalid(row.row,"overlapping traffic selectors on arc "+std::to_string(id));
            traffic[id]=true;++matched;++car.speed_arcs;
            auto& arc=car.arcs[id];arc.requested_speed_kph=row.speed_kph;
            arc.speed_kph=std::min(row.speed_kph,arc.base_speed_kph);
            if (arc.speed_kph<row.speed_kph) ++car.clamped_speed_arcs;
            travel_time(arc);
        }
        if (!matched) invalid(row.row,"traffic selector matches no retained directed arc (check map, crop and direction)");
    }
    double maximum_mps=0;
    for (const auto& arc:car.arcs) if (arc.allowed) maximum_mps=std::max(maximum_mps,arc.speed_kph/3.6);
    car.heuristic_per_m=objective==Objective::Distance?1.0:(maximum_mps>0?1.0/maximum_mps:0.0);
    for (auto& edges:car.states.edges) {
        edges.erase(std::remove_if(edges.begin(),edges.end(),[&](const Edge& edge){return !car.arcs.at(edge.id).allowed;}),edges.end());
        for (auto& edge:edges) {
            const auto& arc=car.arcs.at(edge.id);edge.weight=objective==Objective::Time?arc.time_s:arc.edge.weight;
        }
    }
    return car;
}
bool valid_scenario_route(const CarRouter& car,const Result& route,std::size_t start,std::size_t goal) {
    if (!valid_car_route(car,route,start,goal)) return false;
    if (!route.found) return std::isinf(route.cost)&&std::isinf(route.duration_s);
    double seconds=0;for (auto id:route.arcs) seconds+=car.arcs.at(id).time_s;
    auto cost=car.objective==Objective::Time?seconds:route.distance;
    auto close=[](double a,double b) {return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=1e-8*std::max(1.0,std::max(a,b));};
    return close(seconds,route.duration_s)&&close(cost,route.cost);
}
}
