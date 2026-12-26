#include "firm_stand.hpp"

#include <reht2/session/profile_book.hpp>

namespace {
using namespace firm_stand;

ProfileBook restore(const ProfileBook& book) {
    const auto data=book.encode();
    auto result=ProfileBook::decode({data.data(),data.size()});
    CHECK(result && result->encode()==data);
    return std::move(*result);
}
bool reject(Name n,const ProfileBook& book) {
    auto data=book.encode();
    const auto valid=[&]{return ProfileBook::valid_file({data.data(),data.size()});};
    const auto put=[&](std::size_t i,unsigned v) {
        for (unsigned j=0;j<4;++j,v>>=8) data.at(i+j)=static_cast<std::uint8_t>(v);
    };
    CHECK(valid() && data[48]==1 && data[53]==1 && data[62]==2 && data[86]==2 && data[90]==1);
    // One driver, one quick save and two named saves.
    const auto first=94+16+book.quick()->data.size();
    const auto next=first+17+book.current()->named.front().data.size();
    if (n=="book_checksum") { data[53]^=1; return !valid(); }
    if (n=="book_null") return !ProfileBook::valid_file({nullptr,data.size()});
    if (n=="book_limit") return !ProfileBook::valid_file({data.data(),ProfileBook::limit+1});
    if (n=="book_tail") data.push_back(1);
    else if (n=="book_short") data.resize(60);
    else if (n=="book_tag") data[0]='A';
    else if (n=="book_version") put(4,2);
    else if (n=="book_current") data[52]='C';
    else if (n=="book_active") put(48,999);
    else if (n=="book_count") put(53,33);
    else if (n=="book_name") data[61]=' ';
    else if (n=="book_logo") put(62,256);
    else if (n=="book_sound") put(70,101);
    else if (n=="book_slots") put(86,33);
    else if (n=="book_quick") put(90,2);
    else if (n=="book_future") put(98,7);
    else if (n=="book_empty") put(98,0);
    else if (n=="book_size") put(106,0xffffffff);
    else if (n=="book_payload") data[110]='Z';
    else if (n=="book_rhtc") data[156]^=128;
    else if (n=="book_duplicate") data[next+4]=data[first+4];
    else if (n=="book_sequence") put(next+5,data[first+5]);
    else if (n=="book_order") { put(40,5); put(next+5,5); }
    else return false;
    put(data.size()-4,detail::checksum({data.data(),data.size()-4}));
    return !valid();
}
} // namespace

bool profile_case(Name n,const Employment& origin) {
    ProfileBook b;
    auto g=origin;
    constexpr auto ok=StoreResult::saved;
    if (n=="user_empty") return !b.current() && restore(b).profiles().empty();
    if (n=="user_anonymous") return b.quick_save(g)==StoreResult::invalid && !b.ask(ExitTarget::menu);
    if (n=="user_missing") return !b.select("A") && !b.erase("A",true);
    if (n=="user_blank") return !b.add("") && !b.add(" ") && !b.add(" A") && !b.add("A ");
    if (n=="user_control") return !b.add("a\n") && !b.add(std::string("a\0b",3));
    if (n=="user_utf8") return b.add(u8"\u0418\u0432\u0430\u043d") && restore(b).active()==b.active();
    if (n=="user_surrogate") return !b.add("\xed\xa0\x80") && !b.add("\xf4\x90\x80\x80");
    if (n=="user_overlong") return !b.add("\xc0\x80") && !b.add("\xe0\x80\x80") && !b.add("\xf0\x80\x80\x80");
    if (n=="user_partial") return !b.add("\xf0\x80") && !b.add("\xe2\x80x");
    if (n=="user_chars") return b.add(std::string(31,'a')+u8"\U0001f69a") && !b.add(std::string(33,'a'));
    if (n=="user_limit") {
        for (unsigned i=0;i<ProfileBook::max_drivers;++i) CHECK(b.add(std::to_string(i)));
        return !b.add("extra") && b.erase("1",true) && b.add("extra");
    }
    CHECK(b.add("A"));
    const auto zero=b.encode();
    if (n=="user_duplicate") return !b.add("A") && b.encode()==zero;
    if (n=="user_active") return b.erase("A",true) && !restore(b).current();
    if (n=="user_cancel") return !b.erase("A",false) && b.encode()==zero;
    if (n=="user_protect") return !b.configure({2,3},false) && b.encode()==zero;
    if (n=="user_level") return !b.configure({2,3,{0,20,101,0}},true) && b.encode()==zero;
    if (n=="user_icon") return !b.configure({256,0},true) && !b.configure({0,256},true);
    if (n=="user_key") return restore(b).accepts({}) && !restore(b).accepts({0,0,0,1});
    if (n=="slot_missing") return !b.lookup("quick") && !b.quick();
    if (n=="slot_empty") return b.save("",g)==StoreResult::invalid && !b.quick();
    if (n=="slot_capacity") {
        for (unsigned i=0;i<ProfileBook::max_slots;++i) CHECK(b.save(std::to_string(i),g)==ok);
        return b.save("extra",g)==StoreResult::full && b.quick_save(g)==ok && b.save("0",g,true)==ok;
    }
    if (n=="slot_label") return b.save("quick save",g)==ok && b.quick_save(g)==ok &&
        b.lookup("quick save")->sequence==1 && b.quick()->sequence==2;
    CHECK(b.configure({2,3,{100,70,50,0}},true) && b.save("x",g)==ok);
    CHECK(g.post(7) && b.save("y",g)==ok && b.quick_save(g)==ok);
    const auto bytes=b.encode();
    if (n.substr(0,5)=="book_") return reject(n,b);
    if (n=="user_settings") return restore(b).current()->options.levels[3]==0 &&
        restore(b).current()->options.portrait==3;
    if (n=="user_isolate") return b.add("B") && !b.quick() && !b.lookup("x") && b.current()->options.emblem==0;
    if (n=="user_split") return b.add("B") && b.save("x",g)==ok && b.select("A") &&
        b.lookup("x")->data==origin.save({}) && b.quick()->data==g.save({});
    if (n=="user_remove") return b.add("B") && b.erase("B",true) && restore(b).active()=="A" &&
        b.profiles().size()==1 && b.lookup("x");
    if (n=="user_other") return b.add("B") && b.erase("A",true) && restore(b).active()=="B" && !b.quick();
    if (n=="slot_sorted") return restore(b).current()->named.at(0).name=="y" && b.lookup("x")->sequence==1;
    if (n=="slot_duplicate") return b.save("x",g)==StoreResult::occupied && b.encode()==bytes;
    if (n=="slot_replace") return b.save("x",g,true)==ok && b.current()->named.front().name=="x" &&
        b.lookup("x")->data==g.save({}) && restore(b).current()->named.size()==2;
    if (n=="slot_fast") return b.quick_save(origin)==ok && restore(b).quick()->data==origin.save({}) &&
        b.lookup("y")->data==g.save({}) && b.quick()->sequence==4;
    if (n=="slot_restore") return restore(b).lookup("x")->data==origin.save({}) && restore(b).quick()->data==g.save({});
    if (n=="exit_empty") return !b.answer(ExitChoice::save) && b.encode()==bytes;
    CHECK(b.ask(n=="exit_desktop" ? ExitTarget::desktop : ExitTarget::menu));
    if (n=="exit_twice") return !b.ask(ExitTarget::desktop) && b.screen()==Screen::prompt;
    if (n=="exit_lock") return !b.add("B") && !b.erase("A",true) && b.quick_save(g)==StoreResult::invalid;
    if (n=="exit_cancel") return b.answer(ExitChoice::cancel) && b.screen()==Screen::road && b.encode()==bytes;
    if (n=="exit_no") return b.answer(ExitChoice::discard) && b.screen()==Screen::menu && b.encode()==bytes;
    CHECK(b.answer(ExitChoice::save));
    if (n=="exit_slots") return b.screen()==Screen::slots && !b.answer(ExitChoice::save) && !b.ask(ExitTarget::menu);
    if (n=="exit_back") return b.answer(ExitChoice::cancel) && b.screen()==Screen::road && b.encode()==bytes;
    if (n=="exit_exists") return b.save("y",g)==StoreResult::occupied && b.screen()==Screen::slots && b.encode()==bytes;
    if (n=="exit_save") return b.save("z",g)==ok && b.screen()==Screen::menu && b.lookup("z")->sequence==4;
    if (n=="exit_desktop") return b.quick_save(g)==ok && b.screen()==Screen::desktop && restore(b).screen()==Screen::road;
    if (n=="exit_once") return b.quick_save(g)==ok && !b.answer(ExitChoice::save) &&
        b.quick_save(g)==StoreResult::invalid && b.quick()->sequence==4;
    return false;
}
