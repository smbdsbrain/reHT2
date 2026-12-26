#include "relay_stand.hpp"

namespace {
using namespace relay_stand;

bool control(Name n) {
    Pool w;
    auto g=w.ready();
    const auto id=driver(g);
    const auto before=g.save({});
    const auto cash=owner(g).cash;
    const auto& f=w.f;
    if (n=="opening") CHECK(!g.player_trailer() && g.coupled(id,48)->id==51);
    else if (n=="zero") CHECK(!g.coupled(0,48));
    else if (n=="overflow") CHECK(!g.coupled(65,48));
    else if (n=="same_model") CHECK(g.trailer(48) && !g.coupled(1,48));
    else if (n=="lorry") CHECK(!g.coupled(id,1));
    else if (n=="invalid") CHECK(!g.exchange(300,f) && g.save({})==before);
    else if (n=="by_contract") CHECK(!g.exchange(id,f) && g.save({})==before);
    else if (n=="self") CHECK(!g.exchange(1,f) && g.save({})==before);
    else if (n=="bad_catalog") CHECK(!g.exchange(account,{}) && g.save({})==before);
    else {
        CHECK(g.exchange(account,f));
        if (n=="tract") CHECK(g.garage()->owned.id==48);
        else if (n=="assigned") CHECK(g.player_trailer()->tanker && g.player_trailer()->id==51);
        else if (n=="car") CHECK(g.roster().find(account)->terms.vehicle.id==0 && !g.coupled(id,0));
        else if (n=="driver") CHECK(driver(g)==id && g.competition()->firms.find(id)->terms.vehicle.id==0);
        else if (n=="crew") CHECK(g.control()->crew.at(id).original==48);
        else if (n=="licence") CHECK(!owner(g).licences.count());
        else if (n=="free") CHECK(owner(g).cash==cash);
        else if (n=="equipment") CHECK(g.control()->equipment==money && g.control()->cargo==2*money);
        else if (n=="scheduled") CHECK(worker(g).ready==g.now()+1);
        else if (n=="menu") CHECK(g.markers(f)[0].variant==48 && g.markers(f)[1].variant==0);
        else if (n=="switch_back") CHECK(g.exchange(account,f) && !g.player_trailer() && g.coupled(id,48)->id==51);
        else if (n=="equal") CHECK(g.exchange(account,f) && g.save({})==before);
        else if (n=="idle_load") { auto d=w.desk(); CHECK(g.collect(1201,d) && pilot(g).cargo==1); }
        else if (n=="ordinary") { auto d=w.desk(); CHECK(!g.collect(301,d) && !g.control()->order); }
        else if (n=="release") CHECK(g.dismiss(account).status==ReleaseStatus::released && g.player_trailer());
        else if (n=="ex_employee") {
            CHECK(g.dismiss(account).status==ReleaseStatus::released && !g.exchange(account,f));
            CHECK(w.copy(g).player_trailer()->id==51);
        } else return false;
    }
    return true;
}

bool ownership(Name n) {
    Pool w;
    const auto& f=w.f;
    auto g=w.ready(48,true);
    const auto a=driver(g),b=driver(g,second);
    const DealerCatalog sale{{},{{1,28,48,49}}};
    CHECK(a!=b && a && b);
    if (n=="market") {
        CHECK(g.exchange(account,f) && g.deal(sale,f,{Deal::trade,1})==DealStatus::declined);
        CHECK(g.player_trailer()->tanker);
    } else if (n=="two") {
        CHECK(g.exchange(account,f) && g.exchange(second,f));
        CHECK(g.player_trailer()->id==50 && !g.coupled(a,0) && g.coupled(b,48)->id==51);
    } else if (n=="circle") {
        CHECK(g.exchange(account,f) && g.exchange(second,f) && g.exchange(account,f));
        CHECK(!g.player_trailer() && w.copy(g).coupled(a,28)->id==50 && g.coupled(b,48)->id==51);
    } else {
        CHECK(g.deal(sale,f,{Deal::trade,48})==DealStatus::bought && !g.player_trailer());
        if (n=="bought") CHECK(!w.copy(g).player_trailer() && g.garage()->owned.id==48);
        else if (n=="no_body") { auto d=w.desk(); CHECK(!g.collect(1201,d)); }
        else {
            CHECK(g.exchange(account,f));
            const auto snapshot=g.save({});
            if (n=="twins") CHECK(g.player_trailer()->id==51 && !g.coupled(a,48));
            else if (n=="bare_ai") {
                auto d=w.desk();
                CHECK(g.wait(2,f,&d) && !worker(g).run && worker(g).ready>g.now());
            } else if (n=="twins_disk") CHECK(!w.copy(g).coupled(a,48) && w.copy(g).player_trailer()->id==51);
            else if (n=="twins_back") {
                CHECK(g.exchange(account,f) && !g.player_trailer() && g.coupled(a,48));
                CHECK(g.save({})[4]==15);
            } else if (n=="three") {
                CHECK(g.exchange(second,f) && !w.copy(g).coupled(a,48) && g.coupled(b,48) && g.player_trailer()->id==50);
            } else if (n=="return_bare") {
                CHECK(g.exchange(second,f) && g.exchange(account,f));
                CHECK(!w.copy(g).player_trailer() && g.coupled(a,28)->id==50 && g.coupled(b,48)->id==51);
            } else if (n=="unowned") CHECK(!g.exchange(8,f) && g.save({})==snapshot);
            else if (n=="same_car") CHECK(g.deal(sale,f,{Deal::trade,48})==DealStatus::unavailable && g.save({})==snapshot);
            else if (n=="dispose") CHECK(g.deal(sale,f,{Deal::trade,49})==DealStatus::declined && g.save({})==snapshot);
            else return false;
        }
    }
    return true;
}

bool storage(Name n) {
    Pool w;
    auto g=w.take(true,true);
    auto bytes=g.save({});
    CHECK(bytes.size()>28 && bytes[4]==16);
    const auto check=[&]{return valid_company_file({bytes.data(),bytes.size()});};
    const auto read=[&]{return Employment::load({bytes.data(),bytes.size()},{},w.f,w.places);};
    if (n=="valid") CHECK(check() && !read().index());
    else if (n=="length") CHECK(bytes.size()==w.copy(g).save({}).size());
    else if (n=="version") CHECK(bytes[4]==16 && w.haul().save({})[4]==15);
    else if (n=="assignment") CHECK(bytes[20]==1 && !bytes[21] && !bytes[27]);
    else if (n=="dry") CHECK(w.copy(w.take(false)).player_trailer()->id==50);
    else if (n=="fuel") CHECK(w.copy(g).player_trailer()->id==51);
    else if (n=="seed") CHECK(w.copy(g).population_seed(0)==42);
    else if (n=="driver") CHECK(driver(w.copy(g))==driver(g));
    else if (n=="crew_order") CHECK(worker(w.copy(g)).run->ticket==worker(g).run->ticket);
    else if (n=="human_order") CHECK(pilot(w.copy(g)).ticket==pilot(g).ticket);
    else if (n=="distance") CHECK(pilot(w.copy(g)).travel==pilot(g).travel);
    else if (n=="split") {
        auto twice=g;
        CHECK(w.push(g,18) && w.push(twice,7));
        auto loaded=w.copy(twice);
        CHECK(w.push(loaded,11) && loaded.save({})==g.save({}));
    } else if (n=="legacy") {
        CHECK(g.exchange(account,w.f) && g.save({})[4]==15 && !w.copy(g).player_trailer());
    } else if (n=="book") {
        auto tape=CareerTape::begin(bytes);
        CHECK(tape && tape->opening()==bytes);
    } else if (n=="tail") { bytes.pop_back(); CHECK(!check()); }
    else if (n=="checksum") { bytes[20]^=1; CHECK(!check()); }
    else if (n=="prefix") {
        for (unsigned i=0;i<32;++i) CHECK(!valid_company_file({bytes.data(),i}));
    } else {
        if (n=="nan_angle") std::fill(bytes.begin()+28,bytes.begin()+36,std::uint8_t{255});
        else if (n=="excess_angle") { bytes[34]=16; bytes[35]=64; }
        else if (n=="empty") bytes[20]=0;
        else if (n=="past_limit") bytes[27]=128;
        else if (n=="extra") bytes[20]=3;
        else if (n=="false_owner") bytes[20]=2;
        else if (n=="nested") bytes[12]=16;
        else if (n=="old_body") bytes[12]=8;
        else if (n=="mask_on_lorry") {
            const auto k=driver(g)-1;
            bytes[20+k/8]|=std::uint8_t(1u<<(k%8));
        } else if (n=="orphan") {
            auto unassigned=w.start();
            bytes=unassigned.save({});
            bytes.insert(bytes.begin()+20,16,0);
            bytes[4]=16; bytes[20]=1;
            for (unsigned i=0;i<4;++i) bytes[8+i]=std::uint8_t(bytes.size()>>(8*i));
        } else return false;
        const auto v=session::detail::checksum({bytes.data(),bytes.size()-4});
        for (unsigned i=0;i<4;++i) bytes[bytes.size()-4+i]=std::uint8_t(v>>(8*i));
        CHECK(read().index());
    }
    return true;
}

bool contract(Name n,bool bulk) {
    Pool w;
    auto g=w.haul(bulk,true);
    const auto initial=worker(g).run.value();
    const auto other=pilot(g);
    const auto wage=g.roster().find(account)->cash,balance=owner(g).cash;
    const auto time=g.now();
    const auto amount=g.roster().find(account)->used_mm;
    CHECK(g.exchange(account,w.f));
    const auto& h=pilot(g);
    const auto& k=*worker(g).run;
    if (n=="ticket") CHECK(h.ticket==initial.ticket && k.ticket==other.ticket && h.ticket!=k.ticket);
    else if (n=="deadline") CHECK(h.due==initial.due && k.due==other.due && h.due>time);
    else if (n=="tariff") CHECK(h.rate==initial.rate && k.rate==other.rate);
    else if (n=="value") CHECK(h.value==initial.value && k.value==other.value);
    else if (n=="amount") CHECK(h.quantity==initial.quantity && h.quantity>0);
    else if (n=="cargo") CHECK(h.cargo==unsigned(bulk) && k.cargo==0);
    else if (n=="integrity") CHECK(h.integrity==initial.integrity && k.integrity==other.integrity);
    else if (n=="port") CHECK(oil_gate(h.code)==bulk && h.code==initial.code && k.code==301);
    else if (n=="target") CHECK(fuel_target(h.target)==bulk && h.target==initial.target);
    else if (n=="body") CHECK(g.player_trailer()->slot==(bulk ? 3u : 2u));
    else if (n=="pose") CHECK(h.cab.x==initial.cab.x && h.cab.y==initial.cab.y && h.speed==initial.speed);
    else if (n=="progress") CHECK(h.travel==initial.travel && h.progress==initial.progress);
    else if (n=="clock") CHECK(g.now()==time);
    else if (n=="cash") CHECK(owner(g).cash==balance && g.roster().find(account)->cash==wage);
    else if (n=="wage") CHECK(g.roster().find(account)->used_mm==amount && amount);
    else if (n=="limit") { auto d=w.desk(); CHECK(!g.collect(h.code,d)); }
    else if (n=="locked") CHECK(g.dismiss(account).status==ReleaseStatus::declined);
    else if (n=="drive") CHECK(w.push(g) && pilot(g).cab.x>initial.cab.x && g.now()==time+5);
    else if (n=="steer") CHECK(w.push(g,6,{{Selector::drive,1000,0},Turn::left}) && pilot(g).cab.yaw!=initial.cab.yaw);
    else if (n=="missing_rig") CHECK(!g.drive(gas,5,w.f,w.specs,w.goods));
    else if (n=="joint") {
        CHECK(w.push(g,18,{{Selector::drive,1000,0},Turn::left}));
        CHECK(g.articulation()!=0 && w.copy(g).articulation()==g.articulation());
    } else if (n=="split_turn") {
        auto twice=g;
        const CabInput left{{Selector::drive,1000,0},Turn::left};
        CHECK(w.push(g,24,left) && w.push(twice,9,left));
        auto loaded=w.copy(twice);
        CHECK(w.push(loaded,15,left) && std::abs(g.articulation()-loaded.articulation())<eps);
    }
    else if (n=="brake") CHECK(w.push(g,10,{{Selector::drive,0,1000}}) && pilot(g).speed<initial.speed);
    else if (n=="tyres") {
        const auto mm=g.condition()->odometer_mm;
        CHECK(w.push(g) && g.condition()->odometer_mm>mm && g.condition()->slot==1);
    } else if (n=="together") {
        CHECK(w.push(g) && worker(g).run->progress>other.progress && pilot(g).progress>initial.progress);
    } else if (n=="back") {
        CHECK(w.push(g) && g.exchange(account,w.f));
        CHECK(worker(g).run->ticket==initial.ticket && pilot(g).ticket==other.ticket &&
              worker(g).run->due==initial.due && !g.player_trailer());
    } else if (n=="storage") {
        CHECK(w.push(g));
        auto saved=w.copy(g);
        CHECK(saved.exchange(account,w.f) && worker(saved).run->cargo==initial.cargo && worker(saved).run->due==initial.due);
    } else if (n=="timeout") {
        CHECK(g.wait(h.due-g.now(),w.f) && !g.control()->order && g.player_trailer());
    } else return false;
    return true;
}

bool road(Name n,bool bulk) {
    Road w;
    auto g=w.haul(bulk);
    const auto& job=*worker(g).run;
    const auto id=driver(g);
    // Stop one physics step before crossing, using only the street pilot's
    // own distance and cruise speed to advance the remote employee's clock.
    const auto span=(job.arrival_mm*Haul::units-job.progress-1)/Haul::step_units;
    CHECK(span>0 && g.wait(span,w.f));
    const auto first=worker(g).run.value();
    auto b=w.desk().board;
    CHECK(b.advance(g.now()));
    const auto anchor=*b.lookup(301,Body::truck);
    auto d=w.sale(g,anchor,true);
    auto trip=w.truck(0,{0,12040,0,0});
    auto live=w.bind(g,d,b);
    CHECK(live.join(d,trip,nullptr,0));
    const auto initial=live.current().save({});
    auto change=live.exchange(d,account,*w.area);
    CHECK(change && change->load && change->seat.parked && !change->incoming);
    auto& owner2=change->owner;
    const auto card=*change->load;
    const auto ticket=card.post.ticket;
    auto rig=w.pair(bulk);
    const auto p=*change->seat.parked;
    CHECK(rig.seat(p,change->seat.speed));
    auto next=w.sale(owner2,card.post,false,&rig);
    auto other=w.truck(1,p);
    auto fleet=w.bind(owner2,next,change->board);
    if (n=="due") ++change->due;
    if (n=="cost") ++change->load->terms.lot.rate;
    if (n=="quantity") ++change->load->terms.lot.quantity;
    if (n=="zero") change->load->integrity=0;
    if (n=="receiver") ++change->load->post.target;
    if (n=="point") change->seat.parked->x+=6;
    if (n=="phantom") change->load.reset();
    if (n=="no_rear") {
        auto bare=w.sale(owner2,anchor,true);
        auto refuse=w.bind(owner2,bare,change->board);
        change->load.reset();
        CHECK(!refuse.join(bare,other,&d,0,&*change) && live.current().save({})==initial);
        return true;
    }
    const auto valid=fleet.join(next,other,&d,n=="wrong_ticket" ? ticket+1 : ticket,&*change);
    if (!valid) {
        CHECK(live.current().save({})==initial && fleet.desk()->board.cargo().empty());
        return n=="due" || n=="cost" || n=="quantity" || n=="zero" || n=="receiver" ||
               n=="point" || n=="phantom" || n=="wrong_ticket";
    }
    CHECK(live.current().save({})==initial && fleet.ticket()==ticket && ticket==first.ticket);
    const auto held=fleet.desk()->board.cargo().front();
    const auto cash=owner(owner2).cash;
    const auto rate=std::llround(first.rate*1.e6);
    const auto idle=DepotAction::none;
    if (n=="cargo") CHECK(next.state().cargo>0 && next.state().cargo==std::round(held.terms.lot.kg));
    else if (n=="weight") CHECK(next.loaded().mass_kg==8000.0+next.state().cargo);
    else if (n=="brakes") CHECK(next.loaded().brake_power_raw==60000);
    else if (n=="speed") CHECK(std::abs(next.state().drive.speed_m_s-first.speed)<eps);
    else if (n=="rear_speed") CHECK(std::abs(next.train()->speed()-first.speed)<eps);
    else if (n=="time") CHECK(next.deadline()+owner2.now()==first.due);
    else if (n=="held") CHECK(held.post.ticket==first.ticket && held.post.goods.fuel==bulk);
    else if (n=="driver") CHECK(!worker(fleet.current()).run && fleet.current().player_trailer());
    else if (n=="current") CHECK(next.integrity()==first.integrity && std::abs(next.rate()-first.rate)<eps);
    else if (n=="detach") CHECK(next.park_train() && !next.state().cargo && next.loaded().mass_kg==6000);
    else if (n=="deny") {
        CHECK(next.park_train() && !fleet.exchange(next,account,*w.area));
        CHECK(fleet.ticket()==first.ticket && !fleet.checkpoint(next));
    } else if (n=="couple") CHECK(next.park_train() && next.reattach() && next.state().cargo && next.train()->attached());
    else if (n=="hand_back" || n=="old_due" || n=="joint" || n=="away" || n=="employee") {
        auto back=fleet.exchange(next,account,*w.area);
        CHECK(back && !back->load && !back->owner.player_trailer() && back->seat.parked);
        const auto& away=worker(back->owner).run.value();
        const auto& t=back->trailers.at(id);
        if (n=="old_due") CHECK(away.due==first.due && away.ticket==first.ticket);
        if (n=="hand_back") CHECK(away.code==first.code && away.target==first.target && away.cargo==first.cargo);
        if (n=="joint") CHECK(t.pose().x==next.train()->pose().x && t.speed()==next.train()->speed());
        auto free=w.sale(back->owner,anchor,true);
        auto start=w.truck(0,*back->seat.parked);
        auto v=w.bind(back->owner,free,back->board);
        CHECK(v.join(free,start,&next,0,&*back));
        if (n=="away") CHECK(v.trailers().count(id) && v.desk()->board.cargo().empty());
        if (n=="employee") {
            for (unsigned i=0;i<4 && worker(v.current()).run;++i) CHECK(v.drive(free,start,{},idle,0));
            CHECK(worker(v.current()).delivered==1 && !worker(v.current()).run);
            CHECK(owner(v.current()).cash>cash);
        }
    } else if (n=="drop") {
        CHECK(fleet.drive(next,other,{},DepotAction::drop,0) && !next.success() && next.finished());
        const auto paid=fleet.checkpoint(next);
        CHECK(paid && owner(*paid).cash<cash && w.copy(*paid).player_trailer());
    } else {
        for (unsigned i=0;i<3 && !next.finished();++i) CHECK(fleet.drive(next,other,{},idle,0));
        CHECK(next.success() && next.state().tick<=3);
        const auto paid=fleet.checkpoint(next);
        CHECK(paid && paid->player_trailer());
        if (n=="finish") CHECK(!next.state().cargo && !next.train()->fire().lit);
        else if (n=="clear") CHECK(fleet.desk()->board.cargo().empty() && !paid->control()->order);
        else if (n=="income") CHECK(next.transaction_micro()==rate && owner(*paid).cash==cash+rate);
        else if (n=="once") CHECK(fleet.checkpoint(next)->save({})==paid->save({}));
        else if (n=="keep") CHECK(paid->save({})[4]==16 && w.copy(*paid).player_trailer()->tanker==bulk);
        else if (n=="clock") CHECK(paid->now()==g.now()+next.state().tick);
        else if (n=="no_bonus") CHECK(!owner(*paid).licences.count() && !paid->consecutive_wins());
        else if (n=="driver_free") CHECK(!worker(*paid).run && worker(*paid).delivered==0);
        else if (n=="next") {
            auto desk=w.desk();
            CHECK(paid->player_trailer()->tanker==bulk);
            auto copy=w.copy(*paid);
            CHECK(copy.collect(first.code,desk));
        } else return false;
    }
    return true;
}

bool reopen(Name n) {
    Road w;
    auto g=w.take();
    CHECK(w.push(g,18,{{Selector::drive,1000,0},Turn::left}));
    const auto held=pilot(g);
    const auto original=g.save({});
    auto desk=w.desk();
    CHECK(desk.board.advance(g.now()));
    if (n=="old_board") desk.board=w.desk().board;
    if (n=="no_goods") w.goods.clear();
    if (n=="wrong_spec") w.specs[3].trailer_type_raw=1;
    if (n=="wrong_item") w.goods[1].fuel=false;
    if (n=="wrong_rate") for (auto& row:w.map.oil_metres) row.fill(3000.);
    if (n=="no_bill") {
        auto idle=w.ready();
        auto board=w.desk();
        CHECK(board.board.advance(idle.now()) && !RoadFleet::reopen(idle,board,w.goods));
        return true;
    }
    auto change=RoadFleet::reopen(g,desk,w.goods);
    if (!change) {
        CHECK(original==g.save({}));
        return n=="old_board" || n=="no_goods" || n=="wrong_spec" || n=="wrong_item" || n=="wrong_rate";
    }
    auto& owner2=change->owner;
    const auto& post=change->load->post;
    auto train=w.pair(true);
    auto next=w.sale(owner2,post,false,&train);
    auto other=w.truck(1,*change->seat.parked);
    auto live=w.bind(owner2,next,change->board);
    if (n=="requires_source") {
        change->from_file=false;
        CHECK(!live.join(next,other,nullptr,post.ticket,&*change));
        return true;
    }
    CHECK(live.join(next,other,nullptr,post.ticket,&*change));
    const auto& state=next.state();
    const auto before=live.current().now();
    if (n=="speed") CHECK(state.drive.speed_m_s==held.speed);
    else if (n=="gear") CHECK(state.drive.gear==g.control()->human.gear);
    else if (n=="origin") CHECK(state.cab.x==held.cab.x && state.cab.y==held.cab.y);
    else if (n=="steer") CHECK(state.cab.yaw==held.cab.yaw && state.cab.wheel==held.cab.wheel);
    else if (n=="hinge") CHECK(next.train()->angle()==g.articulation() && next.train()->angle()!=0);
    else if (n=="ticket") CHECK(live.ticket()==held.ticket && g.save({})==original);
    else if (n=="time") CHECK(next.deadline()+before==held.due);
    else if (n=="rate") CHECK(next.rate()==held.rate && live.desk()->board.cargo().size()==1);
    else if (n=="no_grid") CHECK(next.race()->drivers().empty() && next.ahead());
    else if (n=="detach") CHECK(next.park_train() && !live.working_copy(next));
    else {
        for (unsigned i=0;i<5;++i) CHECK(live.drive(next,other,{},DepotAction::none,0));
        auto data=live.working_copy(next);
        CHECK(data && !live.checkpoint(next));
        auto saved=w.copy(*data);
        const auto& bill=pilot(saved);
        if (n=="current") CHECK(saved.now()==before+5);
        else if (n=="distance") CHECK(bill.travel>held.travel);
        else if (n=="odom") CHECK(saved.condition()->odometer_mm>g.condition()->odometer_mm);
        else if (n=="job") CHECK(bill.ticket==held.ticket && bill.integrity==held.integrity && bill.due==held.due);
        else if (n=="position") CHECK(bill.cab.x==state.cab.x && bill.cab.y==state.cab.y);
        else if (n=="joint") CHECK(saved.articulation()==next.train()->angle());
        else if (n=="cash") CHECK(owner(saved).cash==owner(live.current()).cash);
        else if (n=="repeat") CHECK(live.working_copy(next)->save({})==saved.save({}));
        else if (n=="reclaim") {
            CHECK(saved.exchange(account,w.f) && worker(saved).run->ticket==held.ticket);
        } else return false;
    }
    return true;
}

CircuitGame compete(const Pool& w,const Employment& g) {
    auto front=w.specs[0],back=front;
    back.max_torque_nm*=.35f;
    CircuitGame game(circle_stand::circle());
    CircuitEntry entry{g.condition().value_or(Condition{}),g.now(),owner(g).cash,g.consecutive_wins()};
    CHECK(game.line_up({front,back,back,back,back},1,42,19,24,entry));
    while (!game.ended() && game.tick()<40000) CHECK(game.step());
    CHECK(game.ended() && game.place(0)==1 && game.cars()[0].standing.lap.laps==3);
    return game;
}

bool payout(Name n) {
    Pool w;
    auto g=w.haul();
    static const auto race=compete(w,g);
    const auto before=g.save({});
    const auto& f=w.f;
    auto desk=w.desk();
    if (n=="no_fleet") CHECK(!g.receive(race) && g.save({})==before);
    else if (n=="foreign") {
        desk.board=DepotBoard::create(w.goods,w.stock,42,0,131).value();
        CHECK(!g.receive(race,&f,&desk) && g.save({})==before && !desk.board.now());
    } else if (n=="late") {
        CHECK(desk.board.advance(g.now()+1) && !g.receive(race,&f,&desk) && g.save({})==before);
    } else if (n=="stale") {
        CHECK(g.post(1) && !g.receive(race,&f,&desk) && !desk.board.now());
    } else {
        auto ref=g;
        auto other=w.desk();
        CHECK(ref.wait(race.tick(),f,&other));
        const auto base=owner(g).cash;
        CHECK(g.receive(race,&f,&desk));
        if (n=="net") CHECK(owner(ref).cash!=base && owner(g).cash==owner(ref).cash+5000*money);
        else if (n=="licence") CHECK(owner(g).licences.count()==1 && g.consecutive_wins()==2);
        else if (n=="staff") CHECK(worker(g).delivered==worker(ref).delivered && worker(g).delivered>0);
        else if (n=="clock") CHECK(desk.board.now()==g.now() && g.now()==ref.now());
        else if (n=="payroll") CHECK(g.roster().find(account)->used_mm==ref.roster().find(account)->used_mm);
        else if (n=="health") CHECK(g.condition()==race.use()->condition());
        else if (n=="no_repeat") {
            const auto paid=g.save({});
            CHECK(!g.receive(race,&f,&desk) && g.save({})==paid);
        } else if (n=="file") CHECK(w.copy(g).now()==ref.now());
        else return false;
    }
    return true;
}

bool route(Name n) {
    Pool w;
    auto g=w.start();
    const auto& f=w.f;
    auto offer=RaceInvitation::make(g.now(),700,1200,4);
    CHECK(offer && g.wait(17,f) && offer->enter(g.now()));
    static const auto race=compete(w,g);
    CHECK(g.receive(race,&f) && owner(g).licences.count()==1);
    const auto cash=owner(g).cash;
    const auto share=g.table(f)->share(1);
    CHECK(g.invite(account,{f[48],fee,0,0,false}));
    if (n=="expire") {
        CHECK(g.wait(*owner(g).licences.first()-g.now()+1,f) && g.hire(account)==HireStatus::no_licence);
        return true;
    }
    if (n=="funds") {
        CHECK(g.post(1-cash) && g.hire(account)==HireStatus::funds && owner(g).licences.count());
        return true;
    }
    CHECK(g.hire(account)==HireStatus::hired && g.send(account,5,f,42));
    CHECK(!owner(g).licences.count() && g.table(f)->share(1)>share);
    const auto initial=owner(g).cash;
    const auto wage=g.roster().find(account)->cash;
    if (n=="award") CHECK(cash==capital+5000*money && g.now()==race.tick()+17);
    else if (n=="outlay") CHECK(initial+fee+asset==cash && wage==fee+asset);
    else {
        for (auto& row:w.map.oil_metres) row.fill(11000.);
        auto desk=w.desk();
        desk.plan=[](unsigned code,unsigned target) {
            auto r=path(code,target);
            r.marks.back().xyz[0]=10012.;
            r.marks.back().mm=r.legs.back().end_mm=10012000;
            r.receiver->centre[0]=10012.;
            return r;
        };
        // One bulk distance step reaches exactly 10 km. No rendered frames.
        CHECK(g.wait(1+Companies::period_mm*Haul::units/Haul::step_units,f,&desk));
        CHECK(worker(g).run && worker(g).run->metres()==10000.);
        if (n=="edge") CHECK(g.roster().find(account)->used_mm==Companies::period_mm);
        else if (n=="prepaid") CHECK(g.roster().find(account)->cash==wage);
        else if (n=="broke") {
            CHECK(g.post(1-owner(g).cash) && g.wait(1,f) && !g.roster().find(account)->employer);
            CHECK(!g.exchange(account,f) && !owner(g).logo);
        } else {
            const auto ticket=worker(g).run->ticket;
            CHECK(g.wait(1,f) && g.roster().find(account)->cash==wage+fee);
            const auto cost=owner(g).cash;
            CHECK(g.exchange(account,f) && g.player_trailer()->tanker);
            if (n=="renewal") CHECK(g.roster().find(account)->used_mm<120 && owner(g).cash==cost);
            else if (n=="contract") CHECK(pilot(g).ticket==ticket && pilot(g).travel>Companies::period_mm*Haul::units);
            else {
                const auto release=g.dismiss(account);
                CHECK(release.status==ReleaseStatus::released && !owner(g).logo);
                if (n=="refund") CHECK(owner(g).cash==cost+release.returned && release.returned==asset);
                else if (n=="close") CHECK(!g.roster().employees(1) && !g.exchange(account,f));
                else if (n=="retain") CHECK(w.copy(g).player_trailer()->tanker && pilot(g).ticket==ticket);
                else if (n=="return_share") CHECK(g.table(f)->share(1)==share);
                else return false;
            }
        }
    }
    return true;
}

bool run(Name n) {
    const auto sep=n.find('.');
    if (sep==Name::npos) return false;
    const auto group=n.substr(0,sep),id=n.substr(sep+1);
    if (group=="ownership") return ownership(id);
    if (group=="storage") return storage(id);
    if (group=="oil" || group=="general") return contract(id,group=="oil");
    if (group=="pump" || group=="dock") return road(id,group=="pump");
    if (group=="reopen") return reopen(id);
    if (group=="payout") return payout(id);
    if (group=="route") return route(id);
    if (group=="control") return control(id);
    return false;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==7 && Name(argv[1])=="--prepare") {
        prepare(argv[2],argv[3],argv[4],argv[5],static_cast<unsigned>(std::stoul(argv[6])));
        return 0;
    }
    return atomic_main(argc,argv,run);
}
