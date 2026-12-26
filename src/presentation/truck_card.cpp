#include <reht2/presentation/hud.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::presentation {
namespace {
using std::to_string;

// The built-in font uses one cell per code point. Never truncate a field
// inside UTF-8, or let a long name displace a number on an adjacent row.
std::string fit(const std::string& value,unsigned cells) {
    std::size_t end=0;
    for (unsigned i=0;i<cells && end<value.size();++i) {
        const auto start=end++;
        while (end<value.size() && (static_cast<unsigned char>(value[end])&192)==128) ++end;
        if (i+1==cells && end<value.size()) return value.substr(0,start)+".";
    }
    return value;
}

// Both observed language editions use a decimal point. No locale or
// intermediate rounding to whole kilograms enters the conversion.
std::string fixed(double value) {
    if (!(value>=0 && value<1e10)) return "-";
    const auto n=std::llround(value*100);
    return to_string(n/100)+(n%100<10 ? ".0" : ".")+to_string(n%100);
}
std::string share(double used,double total,const char* unit) {
    return fixed(used)+" / "+fixed(total)+unit;
}
std::string percent(double health) {
    if (!std::isfinite(health)) return "-";
    return to_string(std::lround(100*std::clamp(health,0.,1.)))+"%";
}
} // namespace

std::string currency(std::int64_t micro,bool euro) {
    // The integer display discards fractions. Divide before negating so
    // INT64_MIN and a small negative balance have defined representations.
    const auto amount=micro/1000000;
    return std::string(amount<0 ? "-" : "")+(euro ? "€" : "$")+to_string(amount<0 ? -amount : amount);
}

TruckCard truck_card(const TruckInfo& item,PanelUnits units) {
    const auto en=units.english,mi=units.speed==SpeedUnit::mph;
    const auto& h=item.panel;
    const auto& o=h.order;
    const auto& u=h.service;
    const auto& d=h.devices;
    const auto& drive=h.drive;
    const auto speed=instruments(drive,units.speed);
    const auto load=o ? o->load : model::Capacity{};
    const auto limit=o ? o->capacity : item.capacity;
    const auto bars=info_bars(h);
    const auto money=[&](auto v){return currency(v,units.euro);};
    TruckCard card;
    card.title=fit("F3 / "+item.truck,28);
    card.footer=en ? "ESC / RETURN TO ROAD" : "ESC / ВЕРНУТЬСЯ НА ДОРОГУ";
    auto& rows=card.rows;
    const std::string power=item.horsepower ? to_string(*item.horsepower)+(en ? " HP" : " Л.С.") : "-";
    const auto target=drive.target>1 ? " > "+to_string(drive.target-1) : "";
    rows[0]={en ? "ENGINE" : "МОЩНОСТЬ",power+"    "+(en ? "GEAR " : "ПЕРЕДАЧА ")+speed.gear+target};
    const auto unit=mi ? (en ? " MPH" : " МИЛЬ/Ч") : (en ? " KM/H" : " КМ/Ч");
    rows[1]={en ? "SPEED" : "СКОРОСТЬ",to_string(speed.speed)+unit+"    "+to_string(speed.rpm100)+"X100"};
    rows[2]={en ? "ODOMETER" : "ПРОБЕГ",u ? fixed(u->metres/(mi ? 1600. : 1000.))+
        (mi ? (en ? " MI" : " МИЛЬ") : (en ? " KM" : " КМ")) : "-"};
    rows[3]={en ? "FUEL" : "ТОПЛИВО",u ? share(u->litres,u->capacity,en ? " L" : " Л") : "-",
             u ? std::optional<unsigned>(gauge(u->litres,u->capacity,76)) : std::nullopt};
    rows[4]={en ? "TYRES / BRAKES" : "ШИНЫ / ТОРМОЗА",u ? percent(u->tyres)+" / "+percent(u->brakes) : "-"};
    const auto air=d && (d->installed&model::button(model::Part::suspension));
    rows[5]={en ? "MOTOR / SPRINGS" : "МОТОР / ПОДВЕСКА",d ? percent(d->engine_ppb*1e-9)+" / "+
        (air ? (en ? "AIR" : "ПНЕВМО") : (en ? "STD" : "ОБЫЧНАЯ")) : "-"};
    rows[6]={en ? "ORDER" : "ЗАКАЗ",o ? fit(item.route+"  "+item.cargo,26) : en ? "EMPTY" : "БЕЗ ГРУЗА"};
    rows[7]={en ? "WEIGHT" : "ВЕС ГРУЗА",share(load.kg/1000.,limit.kg/1000.,en ? " T" : " Т"),bars.mass};
    rows[8]={en ? "VOLUME" : "ОБЪЕМ ГРУЗА",share(load.m3,limit.m3,en ? " M3" : " М3"),bars.volume};
    rows[9]={en ? "INTACT / LEFT" : "ЦЕЛОСТЬ / ВРЕМЯ",o ? percent(o->integrity)+" / "+countdown(o->left_ticks) : "-"};
    rows[10]={item.paid ? (en ? "SETTLED" : "НАЧИСЛЕНО") : (en ? "PAY / MAX" : "ОПЛАТА / МАКС"),
              o ? money(o->estimate_micro)+" / "+money(o->maximum_micro) : item.paid ? money(item.settlement) : "-"};
    rows[11]={en ? "TRUCK VALUE" : "ЦЕНА МАШИНЫ",h.vehicle_price ? money(*h.vehicle_price*1000000ll) : "-"};
    rows[12]={en ? "CASH" : "ДЕНЬГИ",money(h.cash_micro)};
    for (auto& f:rows) {
        f.label=fit(f.label,16);
        // Out-of-scale numbers should never look like smaller values.
        if (fit(f.value,26)!=f.value) f.value="-";
    }
    return card;
}

} // namespace reht2::presentation
