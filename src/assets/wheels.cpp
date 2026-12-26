#include <reht2/assets/wheels.hpp>
#include <reht2/formats/wheels.hpp>
#include <reht2/formats/tech.hpp>
#include <cmath>

namespace reht2::assets {
base::Result<std::vector<model::WheelRig>> wheel_rigs(const ports::IReadStore& source,const Catalog& catalog) {
    const std::string trucks="COMMON/TRUCKS.B3D",tech(tech_path);
    const auto scene=source.open(trucks),specs=source.open(tech);
    ports::ByteBuffer bytes;
    if (!scene || ports::read_all(*scene,32*1024*1024,bytes)!=ports::IoError::none)
        return base::Diagnostic{trucks,0,"wheels","unreadable_scene"};
    const auto parsed=formats::wheel_frames(trucks,{bytes.data(),bytes.size()});
    if (const auto* e=std::get_if<base::Diagnostic>(&parsed)) return *e;
    const auto& frames=std::get<formats::Mounts>(parsed);
    if (!specs || ports::read_all(*specs,formats::Tech::size,bytes)!=ports::IoError::none)
        return base::Diagnostic{tech,0,"wheels","unreadable_specs"};
    const auto table=formats::chassis(tech,{bytes.data(),bytes.size()});
    if (const auto* e=std::get_if<base::Diagnostic>(&table)) return *e;
    const auto& rows=std::get<std::vector<formats::Chassis>>(table);
    if (rows.size()!=catalog.vehicles.size()) return base::Diagnostic{tech,0,"chassis","slot_count"};
    std::vector<model::WheelRig> rigs;
    for (const auto& car:catalog.vehicles) {
        if (car.slot!=rigs.size()) return base::Diagnostic{tech,car.slot,"chassis","slot_order"};
        const auto& spec=rows[car.slot];
        model::WheelRig rig;
        rig.slot=car.slot;
        rig.empty_kg=car.mass_kg;
        for (unsigned j=0;j<3;++j) {
            rig.centre[j]=spec.centre[j];
            rig.saddle[j]=spec.saddle[j];
            rig.pin[j]=spec.pin[j];
            rig.heat[j]=spec.heat[j];
        }
        rig.pin_shift=spec.pin_shift;
        for (unsigned j=0;j<8;++j) {
            const auto suffix=std::to_string(j)+"Space";
            const auto main=frames.find(spec.prefix+"Wheel"+suffix);
            const auto extra=frames.find(spec.prefix+"AddWheel"+suffix);
            if (main==frames.end() && extra==frames.end()) continue;
            const bool support=main!=frames.end();
            if (j!=rig.count || (support && (extra!=frames.end() || j!=rig.supports)))
                return base::Diagnostic{trucks,car.slot,"wheel","non_contiguous"};
            const auto& v=(support ? main : extra)->second;
            auto& m=rig.mounts[j];
            m.right=v[0]-rig.centre[0]+(j%2 ? 1. : -1.)*spec.width[j<2 ? 0 : 1];
            m.forward=v[1]-rig.centre[1];
            m.up=v[2]-rig.centre[2];
            m.travel=spec.travel[j];
            m.radius=car.wheel_radius_m;
            if (!(std::abs(m.right)<10 && std::abs(m.forward)<30 && std::abs(m.up)<10 &&
                  m.travel>0 && m.radius>0 && m.radius<5))
                return base::Diagnostic{trucks,car.slot,"wheel","invalid_mount"};
            m.steered=support && spec.steered[j];
            m.driven=support && spec.driven[j];
            m.braked=support && spec.braked[j];
            if (support) ++rig.supports;
            ++rig.count;
        }
        if (car.trailer_type_raw ? rig.supports!=2 : rig.supports!=4 && rig.supports!=6)
            return base::Diagnostic{trucks,car.slot,"wheel","unsupported_axles"};
        rigs.push_back(rig);
    }
    return rigs;
}

base::Result<model::Grip> grip_table(const std::string& name,base::ByteView bytes) {
    const auto result=formats::coefficients(name,bytes);
    if (const auto* e=std::get_if<base::Diagnostic>(&result)) return *e;
    const auto& rows=std::get<formats::Coefficients>(result);
    model::Grip grip;
    grip.longitudinal=rows[0];
    grip.transverse=rows[1];
    for (unsigned i=0;i<6;++i) grip.limit[i]=rows[i+2];
    return grip;
}
} // namespace reht2::assets
