#include "delivery_io.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/parking.hpp>
#include <reht2/assets/variants.hpp>
#include <reht2/session/profile_book.hpp>
#include <filesystem>
#include <iostream>
#include <set>

namespace delivery_io {
namespace {
using namespace reht2;
using namespace session;
namespace fs=std::filesystem;
struct Menu {
    fs::path file,data,vehicles,goods,input,output;
    std::string add,select,remove,load,save;
    bool confirm=false,replace=false,read_quick=false,write_quick=false;
    std::optional<DriverOptions> prefs;
    std::optional<ExitTarget> target;
    std::optional<ExitChoice> answer;
};

Menu parse(const std::vector<std::string>& args) {
    Menu m;
    std::set<std::string> seen;
    for (std::size_t i=1;i<args.size();++i) {
        const auto& key=args[i];
        if (!seen.insert(key).second) throw std::invalid_argument("duplicate_option");
        const auto value=[&]() -> const std::string& {
            if (++i==args.size() || args[i].empty()) throw std::invalid_argument("missing_option_value");
            return args[i];
        };
        if (key=="--profiles") m.file=fs::u8path(value());
        else if (key=="--data") m.data=fs::u8path(value());
        else if (key=="--vehicles") m.vehicles=fs::u8path(value());
        else if (key=="--goods") m.goods=fs::u8path(value());
        else if (key=="--company-load") m.input=fs::u8path(value());
        else if (key=="--company-save") m.output=fs::u8path(value());
        else if (key=="--register") m.add=value();
        else if (key=="--driver") m.select=value();
        else if (key=="--delete-driver") m.remove=value();
        else if (key=="--confirm") m.confirm=true;
        else if (key=="--load-slot") m.load=value();
        else if (key=="--save-slot") m.save=value();
        else if (key=="--quick-load") m.read_quick=true;
        else if (key=="--quick-save") m.write_quick=true;
        else if (key=="--overwrite") m.replace=true;
        else if (key=="--settings") {
            auto& p=m.prefs.emplace();
            p.emblem=number(value()); p.portrait=number(value());
            for (auto& level:p.levels) level=number(value());
        } else if (key=="--exit-to") {
            const auto& dest=value();
            if (dest=="menu") m.target=ExitTarget::menu;
            else if (dest=="desktop") m.target=ExitTarget::desktop;
            else throw std::invalid_argument("invalid_exit");
            const auto& action=value();
            if (action=="save") m.answer=ExitChoice::save;
            else if (action=="discard") m.answer=ExitChoice::discard;
            else if (action=="cancel") m.answer=ExitChoice::cancel;
            else throw std::invalid_argument("invalid_choice");
        } else throw std::invalid_argument("unknown_option");
    }
    const auto sources=!m.input.empty()+!m.load.empty()+m.read_quick;
    const auto writes=!m.save.empty()+m.write_quick;
    if (m.data.empty() || m.vehicles.empty() || m.goods.empty() ||
        !m.add.empty()+!m.select.empty()+!m.remove.empty()>1 || m.confirm!=!m.remove.empty() ||
        (!m.remove.empty() && (sources || writes || m.prefs || m.target)) ||
        sources>1 || writes>1 || (!sources && (writes || m.target || !m.output.empty())) ||
        (m.replace && m.save.empty()) || (m.target && (m.answer==ExitChoice::save)!=(writes>0)) ||
        (!m.output.empty() && (writes || m.target || m.prefs || !m.add.empty())))
        throw std::invalid_argument("incompatible_options");
    return m;
}

void display(const ProfileBook& book,const Employment* game) {
    static constexpr const char* screens[]={"road","prompt","slots","menu","desktop"};
    std::cout << "{\"profile\":\"drivers-v1\",\"screen\":\"" << screens[static_cast<unsigned>(book.screen())]
              << "\",\"active\":";
    string_value(std::cout,book.active());
    std::cout << ",\"drivers\":[";
    bool comma=false;
    for (const auto& pair:book.profiles()) {
        if (comma) std::cout << ',';
        string_value(std::cout,pair.first);
        comma=true;
    }
    std::cout << ']';
    if (const auto* p=book.current()) {
        std::cout << ",\"settings\":[" << p->options.emblem << ',' << p->options.portrait;
        for (auto v:p->options.levels) std::cout << ',' << v;
        std::cout << "],\"quick\":" << (p->quick ? p->quick->sequence : 0) << ",\"slots\":[";
        comma=false;
        for (const auto& s:p->named) {
            if (comma) std::cout << ',';
            std::cout << '[';
            string_value(std::cout,s.name);
            std::cout << ',' << s.sequence << ']';
            comma=true;
        }
        std::cout << ']';
    }
    if (game) {
        std::cout << ",\"tick\":" << game->now() << ",\"balance_micro\":" << game->roster().find(1)->cash;
        contact_fields(std::cout,game->contacts());
    }
    std::cout << "}\n";
}
} // namespace

int profiles_command(const std::vector<std::string>& args) {
    const auto m=parse(args);
    const auto source=checked(adapters::open_directory(m.data));
    const auto data=checked(assets::load_catalog(*source));
    const auto vb=adapters::read_file(m.vehicles,formats::variants_limit);
    const auto fleet=checked(assets::load_variants(m.vehicles.u8string(),{vb.data(),vb.size()},data));
    const auto gb=adapters::read_file(m.goods,formats::goods_limit);
    const CompanyInputs key{data.dataset_id,checked(assets::edition_key(*source)),table_key(vb),table_key(gb)};
    ProfileBook book(key);
    const bool exists=fs::exists(fs::symlink_status(m.file));
    if (exists) {
        const auto file=adapters::read_file(m.file,ProfileBook::limit);
        auto decoded=ProfileBook::decode({file.data(),file.size()});
        if (!decoded || !decoded->accepts(key)) throw std::invalid_argument("foreign_profile_book");
        book=std::move(*decoded);
    } else if (m.add.empty()) throw std::invalid_argument("missing_profile_book");
    if ((!m.add.empty() && !book.add(m.add)) || (!m.select.empty() && !book.select(m.select)) ||
        (!m.remove.empty() && !book.erase(m.remove,m.confirm)) ||
        (m.prefs && !book.configure(*m.prefs,true))) throw std::invalid_argument("invalid_driver");
    bool changed=!m.add.empty() || (!m.select.empty() && m.output.empty()) || !m.remove.empty() || m.prefs;
    std::optional<Employment> game;
    if (!m.input.empty() || !m.load.empty() || m.read_quick) {
        const auto* slot=m.read_quick ? book.quick() : book.lookup(m.load);
        if (!slot && m.input.empty()) throw std::invalid_argument("missing_slot");
        const auto temp=slot ? ProfileBook::Bytes{} : adapters::read_file(m.input,company_limit);
        const auto& bytes=slot ? slot->data : temp;
        game=checked(Employment::load({bytes.data(),bytes.size()},key,fleet,assets::parking_sites(data)));
        if (m.target && (!book.ask(*m.target) || !book.answer(*m.answer)))
            throw std::invalid_argument("exit_unavailable");
        if (!m.save.empty() || m.write_quick) {
            const auto result=m.write_quick ? book.quick_save(*game) : book.save(m.save,*game,m.replace);
            if (result==StoreResult::occupied) throw std::invalid_argument("slot_occupied");
            if (result!=StoreResult::saved) throw std::invalid_argument("save_rejected");
            changed=true;
        } else if (!m.output.empty()) {
            adapters::publish(m.data,m.output,{bytes.data(),bytes.size()},valid_company_file,company_limit);
        }
    }
    if (changed) {
        const auto bytes=book.encode();
        adapters::publish(m.data,m.file,{bytes.data(),bytes.size()},
                          exists ? ProfileBook::valid_file : nullptr,ProfileBook::limit);
    }
    display(book,game ? &*game : nullptr);
    return std::cout ? 0 : 1;
}
} // namespace delivery_io
