#include "road_hud.hpp"
#include <reht2/assets/atlas.hpp>
#include <reht2/assets/font.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/session/load_sheet.hpp>
#include <algorithm>
#include <cmath>

namespace trip {
using namespace reht2;
namespace {
using std::to_string;

model::Material texture(const assets::Package& p,const std::string& name,bool keyed) {
    for (const auto& file:p.res.textures) {
        auto label=file.label.substr(file.label.find_last_of("/\\")+1);
        for (auto& ch:label) if (ch>='A' && ch<='Z') ch=char(ch-'A'+'a');
        if (label!=name) continue;
        auto tex=checked(formats::parse_texture(p.path,{p.bytes.data(),p.bytes.size()},file,keyed));
        model::Material m;
        m.width=tex.width; m.height=tex.height; m.rgba=std::move(tex.rgba);
        return m;
    }
    return {};
}

std::string fixed(double amount) {
    const auto n=std::llround(amount*100);
    return to_string(n/100)+(n%100<10 ? ".0" : ".")+to_string(n%100);
}

void directory(presentation::RoadHudState& s,const Journey& w) {
    auto& page=s.directory.emplace();
    const auto& g=w.accounts();
    const auto& c=*w.career;
    const auto& h=s.panel;
    const bool en=s.units.english;
    const auto money=[&](auto v){return presentation::currency(v,s.units.euro);};
    page.staff=w.page==7;
    auto table=g.table(w.fleet);
    if (!table || !table->total) { s.directory.reset(); return; }
    const auto* player=g.roster().find(1);
    const auto licences=player ? to_string(player->licences.count()) : "-";
    const auto share=fixed(100.*table->share(1))+"%";
    if (!page.staff) {
        auto& leaders=table->leaders;
        std::stable_sort(leaders.begin(),leaders.end(),[](const auto& a,const auto& b){ return a.grams>b.grams; });
        // Steam keeps the human row visible when the company is outside
        // the first ten. The printed figures are whole percent and kg.
        if (leaders.size()>10) {
            const auto me=std::find_if(leaders.begin()+10,leaders.end(),[](const auto& t){return t.id==1;});
            if (me!=leaders.end()) leaders[9]=*me;
            leaders.resize(10);
        }
        for (const auto& team:leaders) {
            const auto kg=to_string(team.grams/1000)+"."+to_string(team.grams%1000/100);
            page.rows.push_back({team.logo ? to_string(team.logo) : "",team.id==1 ? (en ? "DRIVER" : "ВОДИТЕЛЬ") :
                (en ? "Firm " : "Фирма ")+to_string(team.id),to_string(100*team.grams/table->total)+"%",
                to_string(team.vehicles-1),kg});
        }
        page.footer=(en ? "Your share " : "Ваша доля ")+share+" / 51%    "+
                    (en ? "Licences " : "Лицензий ")+licences;
        s.message=(en ? "Cash " : "Баланс ")+money(h.cash_micro)+(en ? "    F4   Drivers" : "    F4   Водители");
        if (g.champion()) s.message=g.champion()==1 ? (en ? "Victory!" : "Ваша фирма победила!") :
                                                         (en ? "A rival won" : "Победила другая фирма");
        return;
    }
    const auto employees=g.roster().employees(1);
    page.totals={money(h.cash_micro),to_string(employees+1),share,licences};
    page.active=c.crew_selection%10;
    unsigned index=0;
    for (const auto& driver:g.carriers(w.fleet)) if (driver.account) {
        const auto row=index++;
        if (row/10!=c.crew_selection/10) continue;
        const auto* worker=g.roster().find(driver.account);
        if (!worker) continue;
        const auto& vehicle=w.fleet.at(driver.variant);
        // Current cash includes the truck and the advance. It is not profit.
        page.rows.push_back({(en ? "ID " : "Вод. ")+to_string(driver.id),money(worker->terms.fee),"-",
                             w.vehicle_name(vehicle),""});
        const auto at=g.haulers().find(driver.id);
        if (at!=g.haulers().end() && row==c.crew_selection) {
            const auto& haul=at->second;
            page.footer=(en ? "Paid " : "Рейсов ")+to_string(haul.delivered)+
                (en ? "    Late " : "    Просрочено ")+to_string(haul.expired);
            if (haul.run) page.footer+="    > "+presentation::town_name(sim::depot_code(100*haul.run->target),en);
            else if (haul.transfer) page.footer+="    > "+sim::depot_code(haul.transfer->code);
        }
    }
    if (employees) {
        s.message=en ? "Up/Down   Select    Enter   Swap trucks    Del   Dismiss" :
                       "Стрелки   Выбор    Enter   Обмен машинами    Del   Уволить";
    } else {
        page.footer=en ? "No drivers yet" : "В штате пока нет водителей";
        s.message=en ? "Win a licence, then stop by a driver. Y   Market    H   Hire" :
                       "Выиграйте лицензию и остановитесь у водителя. Y   Рынок    H   Нанять";
    }
    if (!c.log.empty() && (c.log.back().action=="exchange" || c.log.back().action=="dismiss"))
        page.footer=c.log.back().action+" / "+c.log.back().result;
}

void offer(presentation::RoadHudState& s,const sim::DepotCard& card,model::Capacity capacity) {
    const auto& lot=card.terms.lot;
    const auto& post=card.post;
    auto& form=s.offer.emplace();
    const auto terms=session::load_estimate(lot,capacity,{});
    const auto tank=post.goods.fuel;
    const bool en=s.units.english,truck=post.column==model::Body::truck;
    form.values={presentation::freight_name(post.goods.label(),en),
        tank ? (en ? "GAS " : "АЗС ")+to_string(model::pump_number(post.target)) : presentation::town_name(sim::depot_code(post.target*100),en),
        presentation::currency(terms.maximum,s.units.euro),
        presentation::countdown(static_cast<std::uint64_t>(card.terms.seconds*model::hz)),
        truck ? fixed(lot.kg/1000)+(en ? "t" : "т") : fixed(lot.kg)+(en ? "kg" : "кг"),
        fixed(lot.m3)+(en ? "m3" : "м3"),to_string(std::lround(100*(1-lot.resistance)))+"%"};
    form.bay=(en ? "LOADING BAY " : "СКЛАД ЗАГРУЗКИ ")+to_string(post.code%100);
    s.message=en ? "Enter / Num+   Load cargo       I   Orders" : "Enter / Num+   Погрузка       I   Заказы";
}

bool notice(presentation::RoadHudState& s,const Journey& w) {
    const auto& d=*w.job;
    const auto r=w.reading();
    const bool en=s.units.english;
    if (w.page) return true;
    if (w.career && d.empty_run() && (!r.visible || r.title==13 || r.title==14)) {
        const auto& c=*w.career;
        const auto now=c.company().now()-c.initial;
        for (auto it=c.log.rbegin();it!=c.log.rend();++it) {
            if (it->tick>now || now-it->tick>=6*model::hz) break;
            if (it->action=="close" && !c.receipts.empty()) {
                const auto& receipt=c.receipts.back();
                const auto money=[&](auto v){return presentation::currency(v,s.units.euro);};
                s.message=std::string(receipt.paid ? (en ? "Delivered " : "Доставлено ") :
                                                       (en ? "Order closed " : "Заказ закрыт "))+
                    money(receipt.freight)+(en ? "     Balance " : "     Баланс ")+money(receipt.balance)+
                    (en ? "     F4   Drivers" : "     F4   Водители");
                return true;
            }
            if (it->action=="hire" || it->action=="buy" || it->action=="load") break;
        }
    }
    if (!r.visible) {
        if (s.panel.order && d.state().tick<model::hz*4)
            s.message=s.cargo+"   >   "+s.target+(en ? "      Tab   Map" : "      Tab   Карта");
        return true;
    }
    if (r.title==14 && w.career) {
        const auto* site=sim::depot_at(w.career->depots,d.position());
        if (!site || site->action!=17) return false;
        const auto card=w.career->board().preview(w.career->depots,d.loaded(),site->code);
        if (!card) return false;
        offer(s,*card,d.capacity());
    } else if (r.title==13) {
        s.message=en ? "I   Warehouses     Y   Market     F2   Company     F4   Drivers" :
                       "I   Склады     Y   Рынок     F2   Компания     F4   Водители";
    } else if (r.title==11 && r.role>=12 && r.role<=15) {
        constexpr const char* ru[]={"Налево","Направо","Прямо","Разворот"};
        constexpr const char* eng[]={"Left","Right","Ahead","Turn back"};
        s.message=std::string(en ? "To " : "До ")+s.target+"    "+to_string(r.value/10)+"."+
            to_string(r.value%10)+(en ? " km    " : " км    ")+(en ? eng : ru)[r.role-12];
    } else if (r.title==15 || r.title==16) {
        const auto amount=presentation::currency(r.amount*1000000ll,s.units.euro);
        s.message=(en ? "Y   Market    " : "Y   Рынок    ")+
            std::string(r.title==16 ? (en ? "H   Hire   " : "H   Нанять   ") : (en ? "B   Buy   " : "B   Купить   "))+amount;
    } else return false; // keep all service, radio and law controls accessible
    return true;
}
} // namespace

std::unique_ptr<presentation::RoadHud> road_hud(const Run& run) {
    if (!run.world || run.options.contract()) return {};
    try {
        auto pack=checked(assets::load_package(run.source,"common/esc16",0));
        presentation::HudSkin skin;
        skin.strip=texture(pack,"tablo.txr",false);
        skin.message=texture(pack,"messtop.txr",false);
        skin.offer=texture(pack,"backorder.txr",false);
        skin.info=texture(pack,"backf3.txr",false);
        skin.standings=texture(pack,"backf2.txr",false);
        skin.company=texture(pack,"backmy.txr",false);
        auto photo=texture(pack,"escphoto01.txr",false);
        if (photo.width==100 && photo.height==100) {
            skin.portrait.width=skin.portrait.height=50;
            skin.portrait.rgba.resize(50*50*4);
            for (unsigned y=0;y<50;++y) for (unsigned x=0;x<50;++x)
                std::copy_n(photo.rgba.data()+8*(y*100+x),4,skin.portrait.rgba.data()+4*(y*50+x));
        }
        auto read=[&](const char* path) {
            ports::ByteBuffer bytes;
            auto file=run.source.open(path);
            if (!file || ports::read_all(*file,formats::font_limit,bytes)!=ports::IoError::none)
                return model::BitmapFont{};
            auto face=assets::font({bytes.data(),bytes.size()},!run.options.panel_units().english);
            return face ? std::move(*face) : model::BitmapFont{};
        };
        skin.icons=read("icon.fon"); skin.matrix=read("matrix.fon");
        if (skin.valid()) return std::make_unique<presentation::RoadHud>(std::move(skin));
    } catch (const base::Diagnostic&) {
        // Missing optional interface data must not prevent a free ride.
    }
    return {};
}

void update_hud(presentation::RoadHud& hud,const Run& run,const presentation::TruckRig& rig,
                presentation::TruckFrame& f,unsigned width,unsigned height) {
    presentation::RoadHudState s;
    const auto& w=*run.world;
    s.units=run.options.panel_units();
    s.parked=run.player.parked(); s.manual=run.options.settings.manual;
    s.panel.drive=run.session.state().drive;
    bool replace=false;
    if (w.job) {
        const auto& d=*w.job;
        s.show_info=w.page==3;
        const auto* owner=s.show_info && (w.shift || w.career) ? &w.accounts() : nullptr;
        s.panel=session::dashboard(d,owner);
        if (s.show_info) {
            s.vehicle=d.loaded().name;
            if (owner && owner->garage()) s.vehicle=w.vehicle_name(owner->garage()->owned);
        }
        if (w.career && (w.page==2 || w.page==7) && hud.directory(w.page==7))
            directory(s,w);
        if (s.panel.order) {
            const auto& bill=*d.order().bill;
            s.cargo=presentation::freight_name(bill.product ? bill.product->label() : bill.cargo,s.units.english);
            s.target=s.panel.order->station ? (s.units.english ? "GAS " : "АЗС ")+to_string(s.panel.order->station) :
                presentation::town_name(d.order().to,s.units.english);
        }
        replace=notice(s,w);
    }
    // The map and its moving arrow share the same displacement. Leave the
    // top instruments and the warehouse slip visible while planning a route.
    if (w.sheet.area.width && w.map.view()!=presentation::MapView::hidden && !w.page) {
        const auto dx=-2.f*f.transforms.at(w.sheet.paper)[12];
        for (auto mesh:{w.sheet.paper,w.sheet.arrow}) {
            f.transforms.at(mesh)[12]+=dx;
            f.transforms.at(mesh)[13]-=.15f;
        }
    }
    hud.update(s,width,height);
    auto& list=f.frame.commands;
    list.erase(std::remove_if(list.begin(),list.end(),[&](const auto& cmd){
        const auto i=cmd.mesh;
        if ((i>=rig.dash && i<rig.lamps) || i==rig.park) return true;
        if (!w.job) return false;
        if ((s.show_info || s.directory) && i==w.page_mesh) return true;
        if (replace && i>=w.road_panel.base && i<w.road_panel.end) return true;
        return (s.panel.order || w.page) && i>=w.panel.base && i<w.panel.end;
    }),list.end());
}
} // namespace trip
