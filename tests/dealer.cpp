#include "atomic.hpp"
#include "check.hpp"

#include <reht2/assets/dealers.hpp>
#include <reht2/session/employment.hpp>
#include <reht2/session/detail/record.hpp>

#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace sim;
using namespace model;
using namespace session;
using Status=DealStatus;
using Kind=VehicleKind;
constexpr Money unit=1000000, fee=7*unit, difference=40*unit;
constexpr CompanyInputs inputs{12,34,56,78};

const std::string text=R"(((LIGHT . "Small") (HEAVY . "Twin") (EXTRA . "Missing")
   (COLOR . "Small ") (CAB . "Twin") (COP . "Small") (VAN . "Truck") (TANK . "Trailer")))";

assets::Variants cars() {
    assets::Variants result;
    const auto add=[&](const char* key,Kind kind,unsigned slot,unsigned color,unsigned price) {
        Variant v;
        v.id=static_cast<std::uint32_t>(result.size());
        v.key=key;
        v.slot=slot;
        v.color=color;
        v.kind=kind;
        v.price=price;
        v.trucker=true;
        result.push_back(v);
    };
    add("LIGHT",Kind::car,0,0,60);
    add("HEAVY",Kind::lorry,1,1,100);
    add("COLOR",Kind::car,0,4,60);
    add("CAB",Kind::tractor,2,1,150);
    add("COP",Kind::car,3,0,60);
    result.back().police=true;
    add("VAN",Kind::lorry,4,0,60);
    result.back().trucker=false;
    add("TANK",Kind::semitrailer,5,0,0);
    return result;
}

auto parse(std::string_view input,const assets::Variants& fleet) {
    return assets::load_dealers("vd",{reinterpret_cast<const std::uint8_t*>(input.data()),input.size()},fleet);
}

void table(std::string_view name) {
    auto fleet=cars();
    auto invalid=[&](std::string_view s) {
        return std::holds_alternative<base::Diagnostic>(parse(s,fleet));
    };
    if (name=="rows") {
        const auto vd=std::get<DealerCatalog>(parse(text,fleet));
        CHECK(vd.rows.size()==8 && vd.models.size()==3);
        CHECK(!vd.rows[2].variant && vd.rows[3].variant==2u && vd.rows[3].label=="Small ");
        CHECK(vd.models[0].size()==2 && vd.models[0][1]==2);
        CHECK(vd.models[1][0]==1 && vd.models[2][0]==3);
    } else if (name=="syntax") {
        for (const auto* row:{"", "()", "((X \"Ab\"))", "((a . \"a\"))","((X . \" \"))",
                              "((X . \"A\nB\"))", "((X . \"A\"))x","((X . \"A\") (X . \"B\"))"})
            CHECK(invalid(row));
        CHECK(invalid("((X . \""+std::string(129,'x')+"\"))"));
        CHECK(!invalid("((X . \""+std::string(128,'x')+"\"))"));
    } else if (name=="limits") {
        for (std::size_t n=0;n<text.size();++n) CHECK(invalid(std::string_view(text).substr(0,n)));
        CHECK(std::holds_alternative<base::Diagnostic>(formats::parse_dealers("vd",{nullptr,7})));
        const std::uint8_t dummy=0;
        CHECK(std::holds_alternative<base::Diagnostic>(
            formats::parse_dealers("vd",{&dummy,formats::dealers_limit+1})));
    } else if (name=="ambiguous") {
        fleet[2].color=0;
        CHECK(invalid(text));
        fleet[2].color=3;
        fleet[2].key=fleet[0].key;
        CHECK(invalid(text));
        fleet[2].key="NEW";
        fleet[2].id=12;
        CHECK(invalid(text));
    } else CHECK(false);
}

void shop(std::string_view name) {
    const auto fleet=cars();
    const auto catalog=std::get<DealerCatalog>(parse(text,fleet));
    Showroom view(catalog);
    if (name=="empty") {
        const auto empty=std::get<DealerCatalog>(parse("((X . \"Unknown\"))",fleet));
        Showroom none(empty);
        none.change_model(false);
        none.change_color(true);
        CHECK(!none.current() && !none.select(0));
    } else if (name=="model") {
        CHECK(view.current()==0u);
        view.change_model(false);
        CHECK(view.current()==3u);
        view.change_model(true);
        CHECK(view.current()==0u);
        view.change_model(true);
        CHECK(view.current()==1u);
        CHECK(!view.select(5) && view.current()==1u);
    } else if (name=="paint") {
        view.change_color(false);
        CHECK(view.current()==2u);
        view.change_color(true);
        CHECK(view.current()==0u);
        CHECK(view.select(2));
        view.change_model(true);
        view.change_color(false);
        CHECK(view.current()==1u);
        view.change_model(false);
        CHECK(view.current()==0u);
    } else CHECK(false);
}

void trade(std::string_view name) {
    const auto fleet=cars();
    const auto catalog=std::get<DealerCatalog>(parse(text,fleet));
    auto game=Employment::start(fleet[0],difference+fee).value();
    const auto cash=[&]{return game.roster().find(1)->cash;};
    const auto txn=[&](DealRequest r){return game.deal(catalog,fleet,r);};
    const auto initial=game.save(inputs);
    const DealRequest reserve{Deal::reserve,1,fee};
    if (name=="price") {
        for (Money offset:{-1,0,1}) {
            auto g=Employment::start(fleet[0],difference+offset).value();
            const auto outcome=g.deal(catalog,fleet,{Deal::trade,1});
            CHECK(outcome==(offset<0 ? Status::funds : Status::bought));
            CHECK(g.roster().find(1)->cash==(offset<0 ? difference+offset : offset));
            CHECK(g.garage()->owned.id==(offset<0 ? 0u : 1u));
        }
    } else if (name=="refund") {
        auto g=Employment::start(fleet[1],-unit).value();
        CHECK(g.deal(catalog,fleet,{Deal::trade,0})==Status::bought);
        CHECK(g.roster().find(1)->cash==difference-unit && g.garage()->owned.id==0);
    } else if (name=="equal") {
        CHECK(txn({Deal::trade,2})==Status::bought && cash()==difference+fee);
        CHECK(game.garage()->owned.color==4);
        CHECK(txn({Deal::trade,2})==Status::unavailable && cash()==difference+fee);
    } else if (name=="overflow") {
        const auto max=std::numeric_limits<Money>::max();
        auto g=Employment::start(fleet[1],max-difference+1).value();
        const auto file=g.save(inputs);
        CHECK(g.deal(catalog,fleet,{Deal::trade,0})==Status::overflow && file==g.save(inputs));
    } else if (name=="reject") {
        for (auto i:{4u,5u,6u}) {
            CHECK(!Employment::start(fleet[i],0));
            CHECK(txn({Deal::trade,i})==Status::unavailable);
        }
        CHECK(txn({Deal::trade,100})==Status::unavailable);
        CHECK(txn({Deal::trade,1,0,false})==Status::declined);
        CHECK(txn({Deal::reserve,1,fee,false})==Status::declined);
        CHECK(txn({Deal::reserve,1,0})==Status::unavailable);
        CHECK(txn({Deal::reserve,1,-1})==Status::unavailable);
        CHECK(txn({Deal::reserve,1,difference+fee+1})==Status::funds);
        CHECK(game.save(inputs)==initial);
    } else if (name=="reserve") {
        CHECK(txn(reserve)==Status::reserved && cash()==difference);
        CHECK(game.garage()->owned.id==0 && game.garage()->reserved->id==1);
        const auto booked=game.save(inputs);
        CHECK(txn(reserve)==Status::pending && txn({Deal::trade,2})==Status::pending);
        CHECK(game.save(inputs)==booked && game.garage()->paid_fee==fee);
    } else if (name=="collect") {
        CHECK(txn({Deal::collect})==Status::missing);
        CHECK(txn(reserve)==Status::reserved && txn({Deal::collect})==Status::bought);
        CHECK(!cash() && !game.garage()->reserved && !game.garage()->paid_fee);
        CHECK(txn({Deal::collect})==Status::missing && !cash() && game.garage()->owned.id==1);
    } else if (name=="poor") {
        CHECK(txn({Deal::reserve,3,difference+fee})==Status::reserved && !cash());
        const auto booked=game.save(inputs);
        CHECK(txn({Deal::collect})==Status::funds && game.save(inputs)==booked);
    } else if (name=="stock") {
        const auto missing=std::get<DealerCatalog>(parse("((LIGHT . \"A\"))",fleet));
        CHECK(game.deal(missing,fleet,reserve)==Status::unavailable && game.save(inputs)==initial);
        CHECK(txn(reserve)==Status::reserved);
        CHECK(game.deal(missing,fleet,{Deal::collect})==Status::bought && !cash());
    } else if (name=="snapshot") {
        CHECK(initial.size()==132 && initial[4]==2);
        CHECK(txn(reserve)==Status::reserved);
        const auto file=game.save(inputs);
        auto copy=std::get<Employment>(Employment::load({file.data(),file.size()},inputs,fleet));
        CHECK(copy.now()==0 && copy.save(inputs)==file && copy.garage()->reserved->id==1);
        CHECK(copy.deal(catalog,fleet,{Deal::collect})==Status::bought);
        CHECK(txn({Deal::collect})==Status::bought && copy.save(inputs)==game.save(inputs));
    } else if (name=="tamper") {
        CHECK(txn(reserve)==Status::reserved);
        auto bad=[&](auto file,std::size_t offset,std::uint32_t value) {
            const auto word=[&](std::size_t pos,std::uint32_t n) {
                for (unsigned j=0;j<4;++j) file[pos+j]=static_cast<std::uint8_t>(n>>(8*j));
            };
            word(offset,value);
            word(file.size()-4,session::detail::checksum({file.data(),file.size()-4}));
            CHECK(std::holds_alternative<base::Diagnostic>(
                Employment::load({file.data(),file.size()},inputs,fleet)));
        };
        const auto file=game.save(inputs);
        bad(file,4,1);
        bad(file,4,3);
        bad(file,112,4);
        bad(file,116,1);
        bad(file,116,0xffffffffu);
        bad(file,120,0);
        bad(file,124,0xffffffffu);
        bad(initial,120,1);
    } else CHECK(false);
}
} // namespace

static bool run_case(std::string_view arg) {
    if (arg.substr(0,6)=="table.") table(arg.substr(6));
    else if (arg.substr(0,5)=="shop.") shop(arg.substr(5));
    else trade(arg);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
