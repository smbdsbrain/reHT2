#include <reht2/presentation/road_hud.hpp>
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace reht2::presentation {
namespace {
using namespace model;
using std::to_string;
using Ink=std::array<std::uint8_t,4>;
constexpr Ink black={0,0,0,255},white={255,255,255,255},red={255,0,0,255},yellow={255,255,0,255};

bool dimensions(const Material& m,unsigned w,unsigned h) {
    return m.width==w && m.height==h && m.rgba.size()==4*w*h;
}

void crop(Material& dst,const Material& src,unsigned w,unsigned h,bool strip_origin=false) {
    dst.width=w; dst.height=h;
    dst.rgba.resize(4*w*h);
    const auto left=(src.width-w)/2;
    const auto offset=strip_origin && left ? left-1 : left;
    for (unsigned row=0;row<h;++row) {
        const auto start=4*((row+(src.height-h)/2)*src.width+offset);
        std::copy_n(src.rgba.data()+start,4*w,dst.rgba.data()+4*row*w);
    }
}

void fill(Material& m,unsigned x,unsigned y,unsigned w,unsigned h,const Ink& ink) {
    if (x>=m.width || y>=m.height) return;
    h=std::min(h,m.height-y); w=std::min(w,m.width-x);
    for (unsigned j=0;j<h;++j)
        for (unsigned i=0;i<w;++i)
            std::copy(ink.begin(),ink.end(),m.rgba.data()+4*((y+j)*m.width+x+i));
}

void glyph(Material& m,const BitmapFont& font,unsigned ch,unsigned x,unsigned y,const Ink& ink) {
    for (unsigned j=0;j<font.height && y+j<m.height;++j) {
        const auto row=font.ink[ch*font.height+j];
        for (unsigned i=0;i<font.width && x+i<m.width;++i)
            if (row&(1u<<i)) std::copy(ink.begin(),ink.end(),m.rgba.data()+4*((y+j)*m.width+x+i));
    }
}

// Convert the UTF-8 captions to the single-byte alphabet of this FON.
std::string encode(const BitmapFont& font,std::string_view text) {
    std::string out;
    for (std::size_t i=0;i<text.size();) {
        const auto first=static_cast<unsigned char>(text[i++]);
        unsigned cp=first;
        if (first>=128) {
            unsigned n=first>=240 ? 3u : first>=224 ? 2u : 1u;
            cp=first&(63u>>n);
            while (n && i<text.size() && (text[i]&0xc0)==0x80) {
                cp=cp*64+(text[i++]&63); --n;
            }
            if (n) cp='?';
        }
        out+=static_cast<char>(cp==0x20ac ? 128u : font.code(cp));
    }
    return out;
}

void label(Material& m,const BitmapFont& font,unsigned x,unsigned y,std::string_view text,
           const Ink& ink,unsigned limit=1600,bool center=false) {
    const auto bytes=encode(font,text);
    if (center) x-=std::min(x,font.measure(bytes)/2);
    const auto end=x+limit;
    for (const char v:bytes) {
        const auto ch=static_cast<unsigned char>(v);
        if (x+font.advance[ch]>end) break;
        glyph(m,font,ch,x,y,ink);
        x+=font.advance[ch];
    }
}

void strip(Material& dst,const HudSkin& skin,const RoadHudState& s,unsigned w,
           const Instruments& meter,const std::string& time,unsigned fuel,unsigned body) {
    // The top strip starts one source pixel before the centred message bar.
    crop(dst,skin.strip,w,50,true);
    constexpr Ink lcd={0,0,16,255};
    const unsigned origin=(w-800)/2;
    const auto& face=skin.matrix;
    auto word=[&](unsigned x,unsigned y,std::string_view value) {
        label(dst,face,origin+x,y,value,lcd);
    };
    auto icon=[&](unsigned x,unsigned y,unsigned code) {
        glyph(dst,skin.icons,code,origin+x,y,lcd);
    };
    const auto digits=[&](unsigned x,unsigned y,const std::string& value,bool large=false) {
        for (auto v:value) {
            icon(x,y,v==':' ? 74u : (large ? 48u : 64u)+unsigned(v-'0'));
            x+=large ? 17u : v==':' ? 10u : 12u;
        }
    };
    const bool en=s.units.english;
    const auto& order=s.panel.order;
    if (order && order->field && order->place) {
        word(96,11,en ? "PLACE" : "ПОЗИЦИЯ");
        if (order->field<=9 && order->place<=9) {
            digits(96,13,to_string(order->place));
            word(114,26,en ? "of" : "из");
            digits(133,13,to_string(order->field));
        } else word(96,27,to_string(order->place)+"/"+to_string(order->field));
    }
    word(155,11,en ? "TIME LEFT" : "ОСТ.ВРЕМЯ");
    digits(155,13,time);
    const auto speed=to_string(std::min(meter.speed,999u));
    digits(340-17*(unsigned(speed.size())-1),8,speed,true);
    word(361,28,s.units.speed==SpeedUnit::mph ? "mph" : en ? "km/h" : "км/ч");
    word(446,11,en ? (s.manual ? "MAN" : "AUTO") : (s.manual ? "МКПП" : "АКПП"));
    word(486,11,meter.gear);
    const auto rpm=to_string(std::min(meter.rpm100,999u));
    digits(444-12*(unsigned(rpm.size())-1),13,rpm);
    word(456,28,"x100");
    word(492,28,en ? "rpm" : "об/м");
    icon(528,10,75); icon(553,10,76);
    if (fuel) { icon(582,10,63); icon(603,10,80+fuel); }
    icon(623,10,79); icon(647,10,80+body);
    if (s.parked) word(683,20,"P");
}

void info(Material& dst,const HudSkin& skin,const RoadHudState& s,const InfoBars& b) {
    crop(dst,skin.info,215,600);
    const auto& h=s.panel;
    const auto& face=skin.matrix;
    const auto money=[&](auto v){return currency(v,s.units.euro);};
    if (dimensions(skin.portrait,50,50)) {
        for (unsigned row=0;row<50;++row)
            std::copy_n(skin.portrait.rgba.data()+row*200,200,dst.rgba.data()+4*((122+row)*215+17));
    }
    label(dst,face,18,180,s.units.english ? "DRIVER" : "ВОДИТЕЛЬ",white);
    if (h.order) {
        label(dst,face,19,233,s.cargo,white,96);
        label(dst,face,19,245,s.target,white,96);
        label(dst,face,120,240,money(h.order->estimate_micro),white,54);
        fill(dst,17,257,b.estimate,8,red);
        fill(dst,17,328,b.mass,8,red);
        fill(dst,96,328,b.volume,8,red);
    }
    if (b.capital) {
        fill(dst,17,287,158,19,yellow);
        fill(dst,17,287,b.capital->cash,19,red);
    }
    label(dst,face,22,293,money(h.cash_micro),b.capital ? black : white,88);
    if (h.vehicle_price)
        label(dst,face,118,293,money(*h.vehicle_price*1000000ll),black,57);
    if (h.devices) for (unsigned i=0;i<4;++i)
        fill(dst,17+79*(i%2),358+30*(i/2),std::min(76u,h.devices->bars[i]),8,red);
    label(dst,face,22,408,s.vehicle,white,147);
}
} // namespace

// Short captions for the order slip. Product identifiers remain unchanged
// in contracts, replay files, the inspector and the original data directory.
std::string freight_name(std::string_view key,bool english) {
    if (key.substr(0,2)=="C_") key.remove_prefix(2);
    static constexpr std::pair<std::string_view,std::string_view> names[]={
        {"BREAD","Хлеб"},{"VODKA","Водка"},{"MARTINI","Мартини"},
        {"CHAMPAGNE","Шампанское"},{"COCA_COLA","Кола"},{"LINEN","Бельё"},
        {"COTTON_FABRIC","Ткань"},{"LYCRA","Лайкра"},{"COTTONWOOL","Вата"},
        {"TVSET14","ТВ 14"},{"TVSET21","ТВ 21"},{"VIDEOCAMERA","Видеокамеры"},
        {"PENTIUM_III","Компьютеры"},{"LIGHT_BULBS","Лампочки"},{"CABLE_APPV","Кабель АППВ"},
        {"CABLE_RK75","Кабель РК75"},{"ELECTRIC_ENGINE","Эл. моторы"},{"MIRROR","Зеркала"},
        {"WINDOW_PANE","Стекло"},{"NAILS4","Гвозди"},{"FOAM_PLASTIC","Пенопласт"},
        {"VITAMIN_Z","Витамины"},{"ANALEPSIN","Аналепсин"},{"LORYZINE","Лоризин"},
        {"BRPVACCINE","Вакцина"},{"SOFT_TOYS","Мягкие игрушки"},{"AUTO_MECCANO","Автомодели"},
        {"MEGO_MECCANO","Конструкторы"},{"COMPUTER_GAMES","Видеоигры"},{"RDIAMOND","Алмазы"},
        {"AKM","Автоматы"},{"HEROINE","Героин"},{"EXPLOSIVES","Взрывчатка"},
        {"RWASTE","Рад. отходы"},{"CHWASTE","Хим. отходы"},{"FUEL","Топливо"},
        {"EGGS","Яйца"},{"FRESHFISH","Свежая рыба"},{"SALTEDFISH","Солёная рыба"},
        {"CANNEDFISH","Рыб. консервы"},{"FRESHBEEF","Говядина"},{"CANNEDBEEF","Тушёнка"},
        {"CHICKEN","Курятина"},{"MILK","Молоко"},{"SUGAR","Сахар"},
        {"FLOUR","Мука"},{"VEG_OIL","Раст. масло"},{"BUTTER","Слив. масло"},
        {"COFFEE","Кофе"},{"TEA","Чай"},{"CIGARETTES","Сигареты"},
        {"BEER","Пиво"},{"CANDIES","Конфеты"},{"CHOCOLATES","Шоколад"},
        {"POTATOCHIPS","Чипсы"},{"SOAP","Мыло"},{"TOOTHPASTE","Зубная паста"},
        {"SHOES","Обувь"},{"AUTOPARTS","Автозапчасти"},{"LIVECHICKEN","Живые куры"},
        {"GLASSWARE","Посуда"},{"TABLEWARE","Приборы"},{"CAKES","Пирожные"},
        {"CAMERA","Камеры"},{"DIAMONDS","Бриллианты"},{"FALSEMONEY","Фальшивки"},
        {"FIREARMS","Оружие"},{"FRUIT_JUICE","Соки"},{"ICE_CREAM","Мороженое"},
        {"JEWELRY","Украшения"},{"MAIL","Почта"},{"MICROCHIPS","Микросхемы"},
        {"MOBILE_PHONES","Телефоны"},{"PARFUMERY","Парфюмерия"},{"PIZZA","Пицца"},
        {"POSTAGE_STAMPS","Марки"},{"SANDWICHES","Бутерброды"},{"WAGES","Зарплата"},
    };
    if (!english) for (const auto& pair:names)
        if (pair.first==key) return std::string(pair.second);
    std::string value(key);
    std::replace(value.begin(),value.end(),'_',' ');
    return value;
}

std::string town_name(std::string_view code,bool english) {
    static constexpr const char* names[][2]={
        {"Приозерск","Mercury"},{"Залесск","WestWood"},{"Ельнино","St Helena"},
        {"Южный","SouthGate"},{"Ключи","SandyRanch"},{"Шахты","Foothill"},
        {"Боровое","RiverValley"},{"Нижнегорск","EastWood"},{"Бухта","NorthHarbor"},
        {"Горный","WindCliff"},{"Алмазный","GreyStone"}
    };
    if (code.size()!=4 || code.find_first_not_of("0123456789")!=code.npos) return std::string(code);
    const auto i=(code[0]-'0')*10+(code[1]-'0');
    return i<11 ? names[i][english ? 1 : 0] : std::string(code);
}

bool RoadHud::directory(bool staff) const noexcept {
    return dimensions(staff ? skin_.company : skin_.standings,415,1200);
}

bool HudSkin::valid() const noexcept {
    return matrix.valid() && matrix.width==7 && matrix.height==12 &&
           icons.valid() && icons.width==25 && icons.height==30 &&
           dimensions(strip,1600,50) && dimensions(message,1600,50) &&
           dimensions(offer,225,1200) && dimensions(info,215,1200);
}

RoadHud::RoadHud(HudSkin skin):skin_(std::move(skin)) {
    if (!skin_.valid()) throw std::invalid_argument("invalid dashboard resources");
}

void RoadHud::update(const RoadHudState& s,unsigned width,unsigned height) {
    if (!width || !height) throw std::invalid_argument("invalid HUD dimensions");
    width_=static_cast<unsigned>(std::clamp(600ull*width/height,800ull,1600ull))&~1u;
    for (auto& layer:layers_) layer.visible=false;
    auto change=[&](unsigned n,std::string key,unsigned x,unsigned y) {
        auto& layer=layers_[n];
        layer.visible=true; layer.x=x; layer.y=y;
        if (layer.revision && keys_[n]==key) return false;
        ++layer.revision; keys_[n]=std::move(key);
        return true;
    };
    const auto& h=s.panel;
    const auto& u=s.units;
    const auto meter=instruments(h.drive,u.speed);
    const auto time=countdown(h.order ? h.order->left_ticks : 0);
    const auto tank=fuel_gauge(h.service ? h.service->fuel : 1.);
    const unsigned fuel=tank.blink && h.tick%120>=60 ? 0u : tank.level;
    const unsigned body=h.devices ? std::min(h.devices->bars[3],76u)*9/76 : 9u;
    const auto status=to_string(width_)+" "+to_string(meter.speed)+" "+to_string(meter.rpm100)+" "+
        meter.gear+" "+time+" "+to_string(fuel)+" "+to_string(body)+" "+
        to_string(s.parked+2*s.manual+4*u.english+8*(u.speed==SpeedUnit::mph))+
        (h.order ? " "+to_string(h.order->place)+"/"+to_string(h.order->field) : "");
    if (change(0,status,0,0)) strip(layers_[0].image,skin_,s,width_,meter,time,fuel,body);
    if (s.offer) {
        std::string key=s.offer->bay;
        for (const auto& value:s.offer->values) key+='\n'+value;
        if (change(1,std::move(key),width_-224,0)) {
            auto& dst=layers_[1].image;
            crop(dst,skin_.offer,225,600);
            for (unsigned i=0;i<7;++i)
                label(dst,skin_.matrix,125,260+i*20,s.offer->values[i],white,85);
            label(dst,skin_.matrix,100,420,s.offer->bay,white,119);
        }
    }
    if (s.directory && directory(s.directory->staff)) {
        const auto& page=*s.directory;
        std::string key=to_string(page.staff)+" "+to_string(page.active)+" "+page.footer;
        for (const auto& val:page.totals) key+='\n'+val;
        for (const auto& row:page.rows) for (const auto& val:row) key+='\n'+val;
        if (change(2,std::move(key),0,0)) {
            auto& dst=layers_[2].image;
            crop(dst,page.staff ? skin_.company : skin_.standings,415,600);
            constexpr unsigned crew[]={19,91,164,229,342};
            constexpr unsigned rank[]={18,62,152,237,287,374};
            if (page.staff) {
                constexpr unsigned at[]={32,119,215,295,361};
                for (unsigned j=0;j<4;++j)
                    label(dst,skin_.matrix,at[j],184,page.totals[j],white,at[j+1]-at[j]-2);
            }
            const auto* at=page.staff ? crew : rank;
            for (unsigned row=0;row<10 && row<page.rows.size();++row) {
                const auto y=page.staff ? 250+20*row : 182+33*row;
                for (unsigned j=0;j<(page.staff ? 4u : 5u);++j)
                    label(dst,skin_.matrix,at[j],y,page.rows[row][j],row==page.active ? yellow : white,at[j+1]-at[j]-2);
            }
            label(dst,skin_.matrix,page.staff ? 22u : 19u,page.staff ? 471u : 518u,page.footer,white,328);
        }
    } else if (s.show_info) {
        const auto bars=info_bars(h);
        std::string key=s.vehicle+'\n'+s.cargo+'\n'+s.target+'\n'+to_string(h.cash_micro)+" "+
            to_string(h.vehicle_price.value_or(0))+" "+to_string(u.english+2*u.euro)+" "+
            to_string(bars.mass)+" "+to_string(bars.volume)+" "+to_string(bars.estimate);
        if (h.order) key+=" "+to_string(h.order->estimate_micro);
        if (h.devices) for (const auto v:h.devices->bars) key+=" "+to_string(v);
        if (change(2,std::move(key),0,0)) info(layers_[2].image,skin_,s,bars);
    }
    if (!s.message.empty() && change(3,to_string(width_)+" "+s.message,0,550)) {
        auto& dst=layers_[3].image;
        crop(dst,skin_.message,width_,50);
        label(dst,skin_.matrix,width_/2,8,s.message,white,586,true);
    }
}
} // namespace reht2::presentation
