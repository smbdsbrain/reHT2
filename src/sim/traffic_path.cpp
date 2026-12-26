#include <reht2/sim/traffic_path.hpp>
#include <reht2/sim/roadworks.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::sim {
using namespace model;
namespace {
constexpr double stride=2.5;
constexpr double full=9.;
struct Offset { double x=0.,y=0.,width=0.,cap=full; };
constexpr double max_length=100000.;
constexpr std::uint32_t none=std::numeric_limits<std::uint32_t>::max();

double squared(const Location& a,const Location& b) {
    const auto x=b[0]-a[0],y=b[1]-a[1],z=b[2]-a[2];
    return x*x+y*y+z*z;
}

Location blend(const Location& a,const Location& b,double t) {
    return {a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t,a[2]+(b[2]-a[2])*t};
}

// The portion of the first link behind the starting car is excluded
// from the score. Interpolate the arc station with the same chords as point().
PathProjection nearest(const TrafficLink& link,const Location& point,double low,double high) {
    PathProjection best{0.,std::numeric_limits<double>::infinity()};
    for (std::size_t j=1;j<link.marks.size();++j) {
        const auto& a=link.marks[j-1];
        const auto& b=link.marks[j];
        const auto span=b.metres-a.metres;
        if (!(span>0.) || a.metres>high || b.metres<low) continue;
        const auto length2=squared(a.xyz,b.xyz);
        if (!(length2>0.)) continue;
        double dot=0.;
        for (unsigned k=0;k<3;++k) dot+=(point[k]-a.xyz[k])*(b.xyz[k]-a.xyz[k]);
        const auto t=std::clamp(dot/length2,std::max(0.,(low-a.metres)/span),
                                std::min(1.,(high-a.metres)/span));
        const auto distance=squared(blend(a.xyz,b.xyz,t),point);
        if (distance<best.miss) best={a.metres+span*t,distance};
    }
    best.miss=std::sqrt(best.miss);
    return best;
}

double cost(const TrafficLink& link,double along,bool forward,const TrafficGoal& goal) {
    const auto node=forward ? link.b : link.a;
    if (link.legal(forward) && node<goal.next.size()) {
        const auto left=goal.next[node].cost;
        if (left>=0) return left+link.weight()*(forward ? link.length()-along : along);
    }
    return std::numeric_limits<double>::infinity();
}
} // namespace

Location TrafficPath::point(const TrafficLink& link,double along) noexcept {
    const auto& marks=link.marks;
    if (marks.empty()) return {};
    auto b=std::upper_bound(marks.begin(),marks.end(),along,
        [](double d,const RoadLink::Mark& mark){ return d<mark.metres; });
    if (b==marks.begin()) return b->xyz;
    if (b==marks.end()) return marks.back().xyz;
    const auto& a=*(b-1);
    return blend(a.xyz,b->xyz,(along-a.metres)/(b->metres-a.metres));
}

bool TrafficPath::append(const TrafficNetwork& map,const TrafficGoal& goal,std::uint32_t vertex,bool allow_return) {
    // Each new trip has the same length budget. Patrol odometers accumulate
    // many trips, so that budget applies to one extension at a time.
    const auto end_limit=max_length+(allow_return ? length() : 0.);
    // Decreasing remaining cost guarantees termination even in a malformed
    // cycle. The count also bounds work when there are zero-length seams.
    for (std::size_t n=0;n<=map.links.size();++n) {
        if (vertex>=goal.next.size()) return false;
        const auto& next=goal.next[vertex];
        const auto& last=steps_.back().entry;
        const auto& incoming=map.links[last.link];
        const auto& end=last.forward ? incoming.marks.back().xyz : incoming.marks.front().xyz;
        if (next.link==none)
            return next.cost==0 && squared(end,goal.point)<=.051*.051;
        if (next.link>=map.links.size() || steps_.size()>=20000) return false;
        if (next.link==last.link && (!allow_return || n || next.forward==last.forward)) return false;
        const auto& link=map.links[next.link];
        if (!link.legal(next.forward) || link.marks.size()<2 || !(link.length()>0)) return false;
        const auto& start=next.forward ? link.marks.front().xyz : link.marks.back().xyz;
        if (squared(end,start)>.051*.051) return false;
        vertex=next.forward ? link.b : link.a;
        if (vertex>=goal.next.size() || !(goal.next[vertex].cost<next.cost)) return false;
        const double begin=length();
        if (begin+link.length()>end_limit) return false;
        steps_.push_back({{next.link,goal.node,next.forward,next.forward ? 0. : link.length()},
                          begin,begin+link.length(),vertex});
    }
    return false;
}

bool TrafficPath::depart(const TrafficNetwork& map,std::uint32_t vertex,const Location& site,
                         const TrafficGoal& store) {
    if (vertex>=store.next.size()) return false;
    const auto& arc=store.next[vertex];
    if (arc.link>=map.links.size()) return false;
    const auto& link=map.links[arc.link];
    const auto start=arc.forward ? link.a : link.b;
    const auto end=arc.forward ? link.b : link.a;
    if (start!=vertex || end>=store.next.size() || !(store.next[end].cost<arc.cost) ||
        !link.legal(arc.forward) || link.marks.size()<2 || !(link.length()>0 && link.length()<=max_length))
        return false;
    const auto along=arc.forward ? 0. : link.length();
    if (!(squared(point(link,along),site)<=.051*.051)) return false;
    TrafficPath fresh;
    fresh.freight_=true;
    fresh.steps_.push_back({{arc.link,store.node,arc.forward,along},0.,link.length(),end});
    if (!fresh.append(map,store,end)) return false;
    *this=std::move(fresh);
    return true;
}

bool TrafficPath::start(const TrafficNetwork& map,std::uint32_t link,double along,std::uint32_t goal) {
    if (link>=map.links.size() || goal>=map.goals.size()) return false;
    const auto& span=map.links[link];
    if (span.marks.size()<2 || !(along>0 && along<span.length()) || span.length()>max_length) return false;
    const auto& target=map.goals[goal];
    const auto first=cost(span,along,false,target),last=cost(span,along,true,target);
    if (!std::isfinite(std::min(first,last))) return false;
    const auto forward=last<=first;
    TrafficPath fresh;
    fresh.steps_.push_back({{link,target.node,forward,along},0.,forward ? span.length()-along : along,forward ? span.b : span.a});
    if (!fresh.append(map,target,forward ? span.b : span.a)) return false;
    *this=std::move(fresh);
    return true;
}

std::optional<double> TrafficPath::start_near(const TrafficNetwork& map,const Location& xyz,std::uint32_t goal) {
    if (goal>=map.goals.size()) return {};
    PathProjection best{0.,std::numeric_limits<double>::infinity()};
    auto chosen=none;
    for (std::size_t i=0;i<map.links.size();++i) {
        const auto& link=map.links[i];
        if (link.length()<=.000002) continue;
        const auto p=nearest(link,xyz,0.,link.length());
        if (p.miss<best.miss) {
            best=p;
            chosen=static_cast<std::uint32_t>(i);
        }
    }
    if (chosen==none || best.miss>12.) return {};
    const auto at=std::clamp(best.station,.000001,map.links[chosen].length()-.000001);
    if (!start(map,chosen,at,goal)) return {};
    return best.miss;
}

std::optional<PathProjection> TrafficPath::project(const TrafficNetwork& map,const Location& xyz) const {
    PathProjection best{0.,std::numeric_limits<double>::infinity()};
    for (const auto& step:steps_) {
        const auto& p=step.entry;
        if (p.link>=map.links.size()) return {};
        const auto& link=map.links[p.link];
        const auto q=nearest(link,xyz,p.forward ? p.along : 0.,p.forward ? link.length() : p.along);
        if (q.miss<best.miss) best={step.begin+std::abs(q.station-p.along),q.miss};
    }
    if (!std::isfinite(best.miss)) return {};
    return best;
}

bool TrafficPath::extend(const TrafficNetwork& map,std::uint32_t goal,bool allow_return) {
    if (steps_.empty() || goal>=map.goals.size()) return false;
    const auto tail=steps_.back().entry;
    if (tail.link>=map.links.size() || map.goals[goal].node==tail.goal) return false;
    const auto& last=map.links[tail.link];
    const auto size=steps_.size();
    if (!append(map,map.goals[goal],tail.forward ? last.b : last.a,allow_return) || steps_.size()==size) {
        steps_.resize(size);
        return false;
    }
    if (allow_return) {
        const auto first=index(steps_[size-1].end-1000.);
        if (first) steps_.erase(steps_.begin(),steps_.begin()+static_cast<std::ptrdiff_t>(first));
    }
    lane_.clear();
    return true;
}

bool TrafficPath::divert(const TrafficNetwork& map,double metres) {
    if (steps_.empty() || !(metres>=0. && metres<length())) return false;
    const auto i=index(metres);
    const auto& at=steps_[i];
    bool blocked=false;
    for (std::size_t k=i+1;k<steps_.size() && steps_[k].entry.goal==at.entry.goal;++k)
        if (map.links[steps_[k].entry.link].closed_by_slide) { blocked=true; break; }
    if (!blocked) return false;
    const auto& group=freight_ && map.parking ? map.parking->stores : map.goals;
    const auto target=std::find_if(group.begin(),group.end(),[&](const auto& g){ return g.node==at.entry.goal; });
    if (target==group.end()) return false;
    TrafficPath fresh;
    fresh.steps_.assign(steps_.begin(),steps_.begin()+static_cast<std::ptrdiff_t>(i+1));
    if (!fresh.append(map,*target,at.vertex) || fresh.steps_.size()==i+1) return false;
    steps_=std::move(fresh.steps_);
    lane_.clear();
    return true;
}

double TrafficPath::closure_limit(const TrafficNetwork& map,double metres) const noexcept {
    if (steps_.empty()) return 1e9;
    for (auto k=index(metres);k<steps_.size() && steps_[k].begin<metres+225.;++k) {
        const auto& step=steps_[k];
        if (map.links[step.entry.link].closed_by_slide)
            return std::sqrt(4.*std::max(0.,step.begin-metres-9.));
    }
    return 1e9;
}

std::size_t TrafficPath::index(double s) const noexcept {
    auto part=std::upper_bound(steps_.begin(),steps_.end(),s,
        [](double v,const Step& span){ return v<span.end; });
    return part==steps_.end() ? steps_.size()-1 : static_cast<std::size_t>(part-steps_.begin());
}

TrafficPosition TrafficPath::position(double metres) const noexcept {
    if (steps_.empty()) return {};
    const auto s=std::clamp(metres,0.,length());
    const auto& step=steps_[index(s)];
    auto p=step.entry;
    p.along+=p.forward ? s-step.begin : step.begin-s;
    return p;
}

std::optional<double> TrafficPath::headway(double s,const TrafficPosition& other) const noexcept {
    if (steps_.empty()) return {};
    for (auto k=index(s);k<steps_.size() && steps_[k].begin<=s+95.;++k) {
        const auto& step=steps_[k];
        const auto& p=step.entry;
        if (p.link!=other.link || p.forward!=other.forward) continue;
        const auto offset=p.forward ? other.along-p.along : p.along-other.along;
        const auto gap=step.begin+offset-s;
        if (offset>=0 && gap>0 && gap<95. && step.begin+offset<=step.end+.001) return gap;
    }
    return {};
}

std::optional<Crossing> TrafficPath::merge(double at,double speed,const TrafficPath& other,
                                            double start,double pace,bool tie,
                                            std::optional<bool> priority) const noexcept {
    if (lane_.empty() || other.lane_.empty()) return {};
    const auto v=std::max(4.,speed),w=std::max(4.,pace);
    const auto a=cab(at),b=other.cab(start);
    const auto reach=6.*(v+w)+16.;
    const auto dx=a.x-b.x,dy=a.y-b.y;
    if (dx*dx+dy*dy>reach*reach) return {};
    // Look both before and after the common WAY point. Two outgoing
    // links can start side by side before diverging. Keep the reservation
    // until the first vehicle's tail has left the shared stretch.
    for (auto i=index(at-16.);i<steps_.size();++i) {
        const auto& first=steps_[i];
        const auto one=first.end-at;
        if (one>6.*v) break;
        for (auto j=other.index(start-16.);j<other.steps_.size();++j) {
            const auto& second=other.steps_[j];
            const auto two=second.end-start;
            if (two>6.*w) break;
            if ((one<=0. && two<=0.) || first.entry.link==second.entry.link ||
                first.vertex!=second.vertex) continue;
            const auto p=lane_point(first.end),q=other.lane_point(second.end);
            if (squared(p,q)>6.*6. || std::abs(p[2]-q[2])>3.) continue;
            const auto eta=one/v,arrival=two/w;
            if (one>=0. && two>=0. && std::abs(eta-arrival)>2.+12./std::min(v,w)) continue;
            // The offset curves may be within a vehicle width long before
            // the common WAY point. Reserve that section as well. A short
            // shared tail keeps the nominal 18 m setback at a square turn.
            double margin=18.;
            for (double d=2.;d<=32. && d<=first.end && d<=second.end;d+=2.) {
                const auto x=lane_point(first.end-d),y=other.lane_point(second.end-d);
                if (squared(x,y)>4.5*4.5 || std::abs(x[2]-y[2])>3.) break;
                margin=std::max(margin,d+13.);
            }
            const auto stop=one-margin-speed*speed/9.,brake=two-margin-pace*pace/9.;
            bool goes=tie;
            if ((one<=0.)!=(two<=0.)) goes=one<=0.;
            else if ((stop<0.)!=(brake<0.)) goes=stop<0.;
            else if (priority && (stop>=0. || eta==arrival)) goes=*priority;
            else if (std::abs(eta-arrival)>.5 || (stop<0. && eta!=arrival)) goes=eta<arrival;
            return Crossing{one,two,margin,goes};
        }
    }
    return {};
}

std::optional<Crossing> TrafficPath::crossing(double at,double speed,const TrafficPath& other,
                                                double start,double pace,bool tie,
                                                std::optional<bool> priority) const noexcept {
    if (lane_.empty() || other.lane_.empty()) return {};
    const auto v=std::max(4.,speed),w=std::max(4.,pace);
    const auto a=cab(at),b=other.cab(start);
    const auto dx=b.x-a.x,dy=b.y-a.y;
    const auto range=4.5*(v+w);
    if (dx*dx+dy*dy>range*range || std::cos(a.yaw-b.yaw)>.8) return {};
    const auto end=std::min(length(),at+4.5*v);
    const auto finish=std::min(other.length(),start+4.5*w);
    // Intersect short chords on the two lanes. Parallel traffic is handled
    // by the following rule. A bridge does not create a junction.
    constexpr double chord=4.;
    for (double i=at;i<end;i+=chord) {
        const auto next=std::min(i+chord,end);
        const auto p=lane_point(i),q=lane_point(next);
        const auto ux=q[0]-p[0],uy=q[1]-p[1];
        for (double j=start;j<finish;j+=chord) {
            const auto after=std::min(j+chord,finish);
            const auto r=other.lane_point(j),s=other.lane_point(after);
            const auto vx=s[0]-r[0],vy=s[1]-r[1];
            const auto det=ux*vy-uy*vx;
            if (std::abs(det)<.01) continue;
            const auto x=r[0]-p[0],y=r[1]-p[1];
            const auto m=(x*vy-y*vx)/det,n=(x*uy-y*ux)/det;
            if (m<0. || m>1. || n<0. || n>1.) continue;
            if (std::abs(p[2]+m*(q[2]-p[2])-r[2]-n*(s[2]-r[2]))>3.) continue;
            const auto first=i-at+m*(next-i),second=j-start+n*(after-j);
            const auto eta=first/v,arrival=second/w;
            if (eta+1.+8./v<arrival || arrival+1.+8./w<eta) continue;
            // Do not change priority once a vehicle is committed. When
            // both have time to stop, give way to traffic from the right.
            const auto stop=first-6.-speed*speed/10.,brake=second-6.-pace*pace/10.;
            bool goes=tie;
            if ((stop<0.)!=(brake<0.)) goes=stop<0.;
            else if (stop>=0. && brake>=0. && priority) goes=*priority;
            else if (std::abs(eta-arrival)>1. || (stop<0. && brake<0.)) goes=eta<arrival;
            else if (std::abs(det)>.1) goes=det<0.;
            // At a shallow angle, stopping a fixed distance before the
            // intersection can still leave the cab inside the other lane.
            const auto across=std::abs(det)/(std::hypot(ux,uy)*std::hypot(vx,vy));
            const auto clearance=std::clamp(4.5/across,7.,16.);
            return Crossing{first,second,clearance,goes};
        }
    }
    return {};
}

std::optional<Crossing> TrafficPath::overlap(double at,double speed,const TrafficPath& other,
                                               double start,double pace,bool tie,
                                               std::optional<bool> priority) const noexcept {
    if (lane_.empty() || other.lane_.empty()) return {};
    const auto here=position(at),there=other.position(start);
    if (here.link==there.link && here.forward==there.forward) return {};
    // The WAY topology may keep two nearly coincident lanes separate.
    // Sample the occupied strip, including the last 6.4 m of each body.
    // Give each driver enough sight distance to stop before the *first*
    // possible contact, even when the centre lines never intersect.
    const auto v=std::clamp(speed,4.,28.),w=std::clamp(pace,4.,28.);
    const auto reach=6.*(v+w)+16.;
    if (squared(lane_point(at),other.lane_point(start))>reach*reach) return {};
    constexpr double stride_m=2.;
    constexpr std::size_t capacity=90;
    struct Strip {
        std::array<Location,capacity> points;
        unsigned count=0;
        double entry=1e9,exit=-1e9;
        void touch(double along) {
            entry=std::min(entry,along);
            exit=std::max(exit,along);
        }
    };
    const auto samples=[](const TrafficPath& path,double station,double limit,Strip& strip) {
        const auto p=path.cab(station);
        for (double d=-6.;d<=limit && strip.count<capacity;d+=stride_m) {
            strip.points[strip.count++]=d<0. ? Location{p.x+d*std::cos(p.yaw),p.y+d*std::sin(p.yaw),p.z} :
                                                       path.lane_point(station+d);
        }
    };
    Strip a,b;
    samples(*this,at,std::min(length()-at,6.*v),a);
    samples(other,start,std::min(other.length()-start,6.*w),b);
    for (unsigned i=0;i<a.count;++i) {
        const auto& p=a.points[i];
        for (unsigned j=0;j<b.count;++j) {
            const auto& q=b.points[j];
            const auto x=q[0]-p[0],y=q[1]-p[1];
            if (x*x+y*y>3.5*3.5 || std::abs(q[2]-p[2])>2.8) continue;
            a.touch(i*stride_m-6.);
            b.touch(j*stride_m-6.);
        }
    }
    if (a.exit<0. && b.exit<0.) return {};
    const auto eta=a.entry/v,arrival=b.entry/w;
    if ((speed>2. && (a.exit+8.)/v+1.<arrival) || (pace>2. && (b.exit+8.)/w+1.<eta)) return {};
    constexpr double clearance=5.;
    const bool committed=a.entry<clearance+speed*speed/9.,taken=b.entry<clearance+pace*pace/9.;
    bool goes=tie;
    // Quantisation can put both drivers just inside the commitment
    // distance on consecutive polls. Prefer the one with less braking
    // space before breaking a near tie by arrival time or identity.
    const auto spare=a.entry-speed*speed/9.,available=b.entry-pace*pace/9.;
    if ((a.entry<=0.)!=(b.entry<=0.)) goes=a.entry<=0.;
    else if (committed!=taken) goes=committed;
    else if (committed && std::abs(spare-available)>stride_m) goes=spare<available;
    else if (!committed && priority) goes=*priority;
    else if (std::abs(eta-arrival)>.5) goes=eta<arrival;
    return Crossing{a.entry,b.entry,clearance,goes};
}

Location TrafficPath::centre(const TrafficNetwork& map,double s) const {
    const auto p=position(s);
    return point(map.links[p.link],p.along);
}

void TrafficPath::prepare_lane(const TrafficNetwork& map,double metres) {
    if (steps_.empty() || !(metres>=0 && metres<=length())) return;
    auto site=map.events ? map.events->active : 0u;
    if (prepared_ && site!=active_site_) {
        const auto pos=position(metres);
        const auto committed=[&](unsigned number) {
            if (!number || !map.events || number>map.events->sites.size()) return false;
            const auto* lane=map.events->sites[number-1].guide(pos.link,pos.forward);
            return lane && lane->blend(pos.along)>.001;
        };
        // Finish a committed diversion, or brake on the original side.
        // Never teleport the cab across a divider when a timer expires.
        if (committed(active_site_) || committed(site)) site=active_site_;
    }
    prepared_=true;
    if (site==active_site_ && !lane_.empty() && metres>=base_ && metres<base_+175.) return;
    active_site_=site;
    base_=std::max(0.,stride*std::floor(metres/stride)-75.);
    // Use the same sample lattice after every refresh so neither cab pose
    // nor steering jumps when a new part of the path comes into view.
    constexpr unsigned segments=240;
    const auto size=static_cast<unsigned>(std::min<double>(segments,std::ceil((length()-base_)/stride)))+1;
    lane_.resize(size);
    // Offset curves fold back when the inside radius is shorter than
    // the lane offset. Measure the turn on the unshifted road and
    // progressively remove the inside offset, reaching zero at 120 degrees.
    std::array<Offset,segments+1> offsets{};
    for (unsigned i=0;i<size;++i) {
        const double s=std::min(length(),base_+i*stride);
        const auto& link=map.links[position(s).link];
        const auto a=centre(map,s-4.),b=centre(map,s+4.);
        const auto dx=b[0]-a[0],dy=b[1]-a[1];
        const auto h=std::hypot(dx,dy);
        auto p=centre(map,s);
        const auto width=link.width>0 ? link.width : 14.;
        const auto ux=p[0]-a[0],uy=p[1]-a[1],vx=b[0]-p[0],vy=b[1]-p[1];
        const auto product=std::hypot(ux,uy)*std::hypot(vx,vy);
        if (ux*vy-uy*vx<0. && product>.001) {
            const auto cosine=(ux*vx+uy*vy)/product;
            if (cosine<.95) {
                // Keep both neighbours on each side clear of the fold,
                // then recover up to 0.2 m of lateral offset per metre.
                const auto cap=std::min(full,std::max(0.,cosine+.5)*3./std::sqrt(2.*(1.-cosine)));
                for (auto k=i>20 ? i-20 : 0u;k<std::min(i+21,size);++k) {
                    const auto gap=static_cast<double>(i>k ? i-k : k-i);
                    offsets[k].cap=std::min(offsets[k].cap,cap+std::max(0.,gap-2.)*stride*.2);
                }
            }
        }
        if (h>.001) {
            offsets[i].x=dy/h;
            offsets[i].y=-dx/h;
            offsets[i].width=(width<8. && (link.flags&12u)) ? 0. : std::clamp(width*.5-1.5,0.,full);
            if (freight_ && ((link.flags&16u) || s>=length() || s==0.))
                offsets[i].width=0.;
        }
        lane_[i]={p,28.};
    }
    // Taper the approach to a narrowing lane, including one-way slip roads.
    for (unsigned i=size-1;i>0;--i)
        offsets[i-1].width=std::min(offsets[i-1].width,offsets[i].width+.5);
    for (unsigned i=1;i<size;++i)
        offsets[i].width=std::min(offsets[i].width,offsets[i-1].width+.5);
    for (unsigned i=0;i<size;++i) {
        const auto& d=offsets[i];
        const auto side=std::min(d.width,d.cap);
        lane_[i].xyz[0]+=side*d.x;
        lane_[i].xyz[1]+=side*d.y;
    }
    // Two distinct branches can leave a node with the same tangent.
    // In that case the chord across the node has no direction. Round the
    // return between the two right lanes instead of reversing in place.
    for (auto k=index(base_);k+1<steps_.size();++k) {
        const auto tip=steps_[k].end;
        if (tip>base_+segments*stride+14.) break;
        if (tip<12. || length()-tip<12.) continue;
        const auto p=centre(map,tip-4.),q=centre(map,tip),r=centre(map,tip+4.);
        const auto dx=q[0]-p[0],dy=q[1]-p[1],u=q[0]-r[0],v=q[1]-r[1];
        const auto l=std::hypot(dx,dy),h=std::hypot(u,v);
        if (l<1. || h<1. || dx*u+dy*v<.95*l*h) continue;
        const auto left=map.links[steps_[k].entry.link].width;
        const auto right=map.links[steps_[k+1].entry.link].width;
        const auto radius=std::clamp(std::min(left,right)*.5-1.5,0.,6.);
        if (radius<3.) continue;
        const auto tx=dx/l+u/h,ty=dy/l+v/h;
        const auto norm=std::hypot(tx,ty);
        const auto x=tx/norm,y=ty/norm;
        const auto half=radius*1.5707963267948966;
        for (unsigned i=0;i<size;++i) {
            const auto s=std::min(length(),base_+i*stride)-tip;
            if (std::abs(s)>half+6.) continue;
            const auto theta=std::clamp(s,-half,half)/radius;
            const auto along=radius*std::cos(theta)-std::max(half,std::abs(s));
            const auto side=radius*std::sin(theta);
            auto& m=lane_[i].xyz;
            m=blend(m,{q[0]+x*along-y*side,q[1]+y*along+x*side,m[2]},
                    std::min(1.,(half+6.-std::abs(s))/6.));
        }
    }
    // The lane geometry changes on both approaches when one deck is
    // closed. Keep station in WAY coordinates, including through the taper.
    if (site && map.events && site<=map.events->sites.size() && !map.events->sites[site-1].fall) {
        const auto* work=&map.events->sites[site-1];
        for (unsigned i=0;i<size;++i) {
            auto& lane=lane_[i];
            auto& p=lane.xyz;
            const auto& d=offsets[i];
            if (d.x==0. && d.y==0.) continue;
            const auto approach=WorkLane::project(*work,{p[0],p[1],p[2],std::atan2(d.x,-d.y)});
            double shift=0.;
            if (work->lanes.empty()) shift=approach.adjust(*work);
            else {
                const auto pos=position(base_+i*stride);
                if (const auto* guide=work->guide(pos.link,pos.forward)) {
                    const auto normal=-std::min(d.width,d.cap);
                    shift=guide->offset(pos.along,normal)-normal;
                    lane.limit=std::min(lane.limit,13.);
                }
            }
            p[0]-=d.x*shift;
            p[1]-=d.y*shift;
            const auto moved=WorkLane::project(*work,{p[0],p[1],p[2],std::atan2(d.x,-d.y)});
            lane.limit=std::min(lane.limit,moved.limit(*work));
        }
    }
    // Smooth discontinuous widths and changes of tangent across room boundaries.
    for (unsigned pass=0;pass<3;++pass) {
        auto a=lane_.front().xyz;
        for (unsigned i=1;i+1<size;++i) {
            auto& p=lane_[i].xyz;
            const auto prior=p;
            p=blend(p,blend(a,lane_[i+1].xyz,.5),.5);
            a=prior;
        }
    }
    for (unsigned i=1;i+1<size;++i) {
        const auto& a=lane_[i-1].xyz;
        const auto& b=lane_[i].xyz;
        const auto& c=lane_[i+1].xyz;
        const double x=b[0]-a[0],y=b[1]-a[1],u=c[0]-b[0],v=c[1]-b[1];
        const auto angle=std::abs(std::atan2(x*v-y*u,x*u+y*v));
        if (angle>.001) lane_[i].limit=std::min(lane_[i].limit,std::clamp(std::sqrt(3.*stride/angle),4.,28.));
    }
    for (unsigned i=size-1;i>0;--i) {
        const auto v=lane_[i].limit;
        lane_[i-1].limit=std::min(lane_[i-1].limit,std::sqrt(v*v+5.*stride));
    }
}

double TrafficPath::limit(double s) const noexcept {
    if (lane_.empty() || !(s>=base_ && s<=length())) return 0.;
    const auto i=static_cast<std::size_t>((s-base_)/stride);
    return i<lane_.size() ? lane_[i].limit : 0.;
}

Location TrafficPath::lane_point(double metres) const noexcept {
    if (lane_.size()<2) return {};
    const auto s=std::clamp(metres,base_,length());
    const auto i=static_cast<std::size_t>((s-base_)/stride);
    if (i>=lane_.size()-1) return lane_.back().xyz;
    const auto start=base_+static_cast<double>(i)*stride;
    const auto distance=std::min(stride,length()-start);
    return blend(lane_[i].xyz,lane_[i+1].xyz,(s-start)/distance);
}

TruckPose TrafficPath::cab(double s) const noexcept {
    const auto p=lane_point(s),a=lane_point(s-2.),b=lane_point(s+2.);
    return {p[0],p[1],p[2],std::atan2(b[1]-a[1],b[0]-a[0])};
}

} // namespace reht2::sim
