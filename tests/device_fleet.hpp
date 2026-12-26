#pragma once
#include "check.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/sim/freight.hpp>
#include <reht2/sim/fuel.hpp>

#include <cmath>
#include <iostream>

// One native process loads the actual catalogue and enumerates every
// TECH/product pair. The Python side reads the inputs independently.
inline int device_fleet(const char* root,const char* goods) {
    using namespace reht2;
    using namespace model;
    auto directory=adapters::open_directory(std::filesystem::u8path(root));
    auto result=assets::load_catalog(*std::get<std::unique_ptr<ports::IReadStore>>(directory));
    const auto& catalog=std::get<assets::Catalog>(result);
    const auto bytes=adapters::read_file(std::filesystem::u8path(goods),formats::goods_limit);
    const auto table=std::get<std::vector<Product>>(assets::load_goods(goods,{bytes.data(),bytes.size()}));
    for (const auto& vehicle:catalog.vehicles) {
        const auto plain=sim::VehicleUse::create(vehicle);
        if (plain) {
            for (const auto mask:{0u,button(Part::frame)|button(Part::glass)|button(Part::horn)|
                                    button(Part::suppression)|button(Part::detector)}) {
                auto u=sim::VehicleUse::create(vehicle,1,sim::Equipment::from_buttons(mask).value()).value();
                const auto eq=u.equipment();
                const auto sound=eq.horn(vehicle.mass_kg,true,true);
                const auto flash=u.shot(1.,32200);
                if (!flash) CHECK(u.ignite());
                for (unsigned i=0;i<=5*hz;++i) u.fire_tick();
                const auto p=u.devices();
                std::cout << "D " << vehicle.slot << ' ' << mask << ' ' << unsigned(sound.sound) << ' '
                          << eq.signal(.5) << ' ' << flash << ' ' << unsigned(p.fire) << ' ' << p.charges
                          << ' ' << p.engine_ppb << ' ' << u.condition().fuel_ppb << ' ' << p.bars[2] << '\n';
            }
        }
        for (const auto& item:table) {
            const auto card=sim::warehouse_quote(vehicle,item,{1500,2000});
            std::cout << "P " << vehicle.slot << ' ' << item.id << ' ' << bool(card);
            if (card) {
                const auto& lot=card->lot;
                std::cout << ' ' << (lot.limit==Limit::mass) << ' ' << std::llround(lot.kg*1000)
                          << ' ' << std::llround(lot.m3*1000) << ' ' << std::llround(lot.rate*1000);
                for (const auto mask:{0u,button(Part::frame)}) {
                    const auto e=sim::Equipment::from_buttons(mask).value();
                    const auto damage=sim::after_impact(1,lot.resistance,e.cargo_impulse(15));
                    const auto credit=sim::forecast(lot,damage,false).net();
                    std::cout << ' ' << std::llround(damage*1e9) << ' ' << std::llround(credit*1000);
                }
                const auto secret=sim::disguise(item,table,250001,2,vehicle.slot);
                const auto changed=sim::warehouse_quote(vehicle,secret,{1500,2000});
                CHECK(changed);
                std::cout << ' ' << secret.shown_id(false,1) << ' ' << secret.shown_id(true,1)
                          << ' ' << std::llround(changed->lot.rate*1000);
            }
            std::cout << '\n';
        }
    }
    return 0;
}
