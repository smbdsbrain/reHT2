#include "atomic.hpp"
#include "check.hpp"
#include <reht2/session/radio.hpp>

#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace sim;
using namespace session;
using namespace model;
using C=Channel;
using K=RadioKey;
using R=Reception;
using M=RadioMode;

struct Station {
    Radio radio;
    Location position{};
    Radio::Peers peers{{2,C::dealer,{3,4,0},10}};
    R press(K key) { return radio.press(key,1,position,peers); }
    std::uint32_t id() const { return radio.selected() ? radio.selected()->id : 0; }
};

void search(std::string_view name) {
    Station s;
    if (name=="silent") {
        CHECK(s.press(K::call)==R::unavailable && !s.id() && !s.radio.count());
        s.peers={{1,C::driver,{}},{0,C::police,{}}};
        CHECK(s.press(K::toggle)==R::empty && s.radio.mode()==M::tuning);
        CHECK(s.press(K::next)==R::empty && s.press(K::call)==R::empty && !s.id());
        CHECK(s.press(K::back)==R::ok && s.radio.mode()==M::off);
    } else if (name=="invalid") {
        s.peers={{3,static_cast<C>(99),{}},{4,C::driver,{0,std::numeric_limits<double>::quiet_NaN(),0}},
                 {5,C::rival,{std::numeric_limits<double>::infinity(),0,0}}};
        CHECK(s.press(K::toggle)==R::empty && !s.id());
    } else if (name=="range") {
        for (std::size_t i=0;i<3;++i) {
            s.position={-1500,100,21};
            auto& target=s.peers.front().position;
            target=s.position;
            target[i]-=100;
            CHECK(s.press(K::toggle)==R::ok && s.radio.selected()->metres==100);
            target[i]-=.001;
            CHECK(s.press(K::scan)==R::lost && !s.id());
            target[i]+=.002;
            CHECK(s.press(K::scan)==R::ok && s.id()==2);
            CHECK(s.press(K::toggle)==R::ok);
        }
    } else if (name=="sphere") {
        s.peers[0].position={0,60,80};
        CHECK(s.press(K::toggle)==R::ok && s.radio.selected()->metres==100);
        s.position={1,0,0};
        CHECK(s.press(K::scan)==R::lost && !s.id());
    } else if (name=="tie") {
        s.peers.push_back({3,C::dealer,{-5,0,0}});
        s.peers.push_back({4,C::dealer,{5.01,0,0}});
        CHECK(s.press(K::toggle)==R::ok && s.id()==3 && s.radio.count()==1);
        std::swap(s.peers[0],s.peers[1]);
        CHECK(s.press(K::scan)==R::ok && s.id()==2);
        s.position={-4,0,0};
        CHECK(s.press(K::scan)==R::ok && s.id()==3 && s.radio.selected()->metres==1);
    } else if (name=="cycle") {
        s.peers={{2,C::mafia,{}},{3,C::driver,{}},{4,C::police,{}},{5,C::dealer,{}},{6,C::rival,{}}};
        CHECK(s.press(K::toggle)==R::ok && s.id()==6 && s.radio.count()==5);
        for (auto id:{5u,3u,4u,2u,6u}) CHECK(s.press(K::next)==R::ok && s.id()==id);
        s.peers.erase(s.peers.begin());
        for (auto id:{4u,3u,5u,6u}) CHECK(s.press(K::previous)==R::ok && s.id()==id);
    } else if (name=="empty") {
        s.peers.clear();
        CHECK(s.press(K::toggle)==R::empty);
        s.peers.push_back({3,C::driver,{}});
        CHECK(s.press(K::call)==R::lost && s.id()==3 && s.radio.mode()==M::tuning);
        CHECK(s.press(K::next)==R::ok && s.id()==3 && s.press(K::call)==R::ok);
        CHECK(s.press(K::order)==R::unavailable && s.radio.mode()==M::talking);
    } else CHECK(false);
}

void talk(std::string_view name) {
    Station s;
    CHECK(s.press(K::toggle)==R::ok && s.id()==2);
    if (name=="race") {
        s.peers.push_back({3,C::dealer,{1,0,0}});
        CHECK(s.press(K::call)==R::lost && s.id()==3 && s.radio.mode()==M::tuning);
        CHECK(s.press(K::order)==R::unavailable);
        return;
    }
    CHECK(s.press(K::call)==R::ok && s.radio.mode()==M::talking);
    CHECK(s.press(K::next)==R::unavailable && s.id()==2);
    if (name=="lock") {
        s.peers.push_back({3,C::dealer,{1,0,0}});
        s.peers[0].position={8,15,0};
        CHECK(s.press(K::scan)==R::ok && s.radio.selected()->metres==17 && s.id()==2);
        CHECK(s.press(K::order)==R::ok && s.radio.mode()==M::catalog && s.id()==2);
        CHECK(s.press(K::back)==R::ok && s.radio.mode()==M::talking && s.id()==2);
        CHECK(s.press(K::back)==R::ok && s.radio.mode()==M::tuning && s.id()==3);
        CHECK(s.press(K::back)==R::ok && s.radio.mode()==M::off && !s.id());
    } else if (name=="close") {
        CHECK(s.press(K::toggle)==R::ok && !s.id() && !s.radio.count());
        CHECK(s.press(K::order)==R::unavailable && s.radio.mode()==M::off);
    } else {
        if (name=="role") s.peers[0].channel=C::rival;
        else if (name=="revision") ++s.peers[0].revision;
        else if (name=="replace") ++s.peers[0].id;
        else if (name=="leave") s.position[2]=101;
        else CHECK(false);
        CHECK(s.press(K::order)==R::lost && s.radio.mode()==M::tuning);
        CHECK(s.press(K::order)!=R::ok);
    }
}

void dealer(std::string_view name) {
    Market::Fleet v(2);
    for (std::uint32_t i=0;i<v.size();++i) {
        v[i].slot=v[i].id=i;
        v[i].price=10+i;
        v[i].trucker=true;
        v[i].kind=VehicleKind::lorry;
    }
    const DealerCatalog catalog{{},{{0},{1}}};
    const ParkingSites sites{{50,SiteKind::market,0,{},true},
                             {51,SiteKind::market,1,{15,0,0},true}};
    auto game=Employment::start(v.front(),1000000).value();
    CHECK(game.populate(sites,v,42,{1,0,0,1}));
    auto before=game.save({});
    Radio radio;
    Radio::Peers peers;
    const Location point{0,30,0};
    radio_peers(peers,nullptr,&*game.market(),game.now());
    CHECK(peers.size()==2 && !game.market()->nearest(point,game.now()));
    if (name=="expiry") {
        const auto expiry=game.market()->stands().back().hire_until;
        CHECK(expiry>0);
        radio_peers(peers,nullptr,&*game.market(),expiry-1);
        CHECK(peers.size()==2 && peers.back().channel==C::driver);
        radio_peers(peers,nullptr,&*game.market(),expiry);
        CHECK(peers.size()==1 && peers.front().channel==C::dealer);
        return;
    }
    if (name=="absent") {
        peers.erase(peers.begin());
        CHECK(call_dealer(radio,point,peers)==R::unavailable && radio.mode()==M::tuning);
        CHECK(game.save({})==before);
        return;
    }
    CHECK(call_dealer(radio,point,peers)==R::ok && radio.mode()==M::catalog);
    CHECK(radio.selected()->channel==C::dealer && call_dealer(radio,point,peers)==R::unavailable);
    using S=DealStatus;
    auto reserve=[&](DealRequest req,Location p) {
        return radio_order(game,radio,p,catalog,v,req);
    };
    const DealRequest offer{Deal::reserve,1,1000000};
    if (name=="pay") {
        CHECK(reserve(offer,point)==S::reserved && game.garage()->reserved->id==1);
        CHECK(!game.roster().find(1)->cash && game.garage()->owned.id==0);
        before=game.save({});
        CHECK(reserve(offer,point)==S::pending);
    } else if (name=="cancel") {
        CHECK(reserve({Deal::reserve,1,200,false},point)==S::declined);
        CHECK(reserve({Deal::reserve,1,1000001},point)==S::funds);
        CHECK(reserve({Deal::trade,1},point)==S::unavailable);
        CHECK(radio.press(K::back,1,point,peers)==R::ok && reserve(offer,point)==S::unavailable);
    } else if (name=="gone") {
        CHECK(reserve(offer,{101,200,0})==S::unavailable && radio.mode()==M::tuning);
        CHECK(reserve(offer,point)==S::unavailable);
    } else CHECK(false);
    CHECK(game.save({})==before);
}
} // namespace

static bool run_case(std::string_view name) {
    if (name.substr(0,5)=="talk.") talk(name.substr(5));
    else if (name.substr(0,7)=="dealer.") dealer(name.substr(7));
    else search(name);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
