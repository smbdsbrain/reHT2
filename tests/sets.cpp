#include "check.hpp"
#include <reht2/adapters/sets.hpp>
#include <reht2/assets/provider.hpp>
#include <chrono>
#include <fstream>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace reht2;
namespace {
struct Temp {
    fs::path path=fs::temp_directory_path()/("reht2-sets-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    Temp() { CHECK(fs::create_directory(path)); }
    ~Temp() { fs::remove_all(path); }
};
void write(const fs::path& path,const std::string& data) {
    fs::create_directories(path.parent_path());
    CHECK(std::ofstream(path,std::ios::binary)<<data);
}
template<class F> void reject(F f,const std::string& reason) {
    try { f(); } catch (const base::Diagnostic& d) { CHECK(d.reason==reason); return; }
    CHECK(false);
}
}
int main(int argc,char** argv) {
    if (argc==2) {
        const auto registry=adapters::discover({fs::u8path(argv[1])});
        auto base=adapters::mount(registry,{"harbor",{}});
        reject([&]{(void)base.store->open("unknown");},"undeclared_lookup");
        auto provider=assets::drive_provider(*base.store,&base.resources);
        const auto catalog=provider->catalog();
        CHECK(catalog.vehicles.size()==1 && catalog.vehicles[0].mass_kg==2400);
        const auto* job=provider->contract();
        CHECK(job && job->road.length()==240000 && job->road.receiver->destination=="CAPE");
        CHECK(provider->ui.font && provider->ui.font->valid());
        CHECK(!std::get<model::RoadBank>(provider->sounds())[0].pcm.empty());
        auto stream=provider->stream(catalog);
        auto frame=std::get<assets::WorldFrame>(stream->load("Spit",{}));
        CHECK(frame.road->cells.front().name=="Spit" && frame.triangles>100);
        auto patch=adapters::mount(registry,{"harbor",{"parcel"}});
        CHECK(assets::drive_provider(*patch.store,&patch.resources)->contract()->product.unit_kg==10);
        base.resources.contents["vehicles"]="bad";
        reject([&]{(void)assets::drive_provider(*base.store,&base.resources);},"field_count");
        return 0;
    }
    Temp tmp;
    const auto root=tmp.path/"sets";
    const auto first=root/"unrelated-name";
    const std::string api="reht2-set\t1\nengine\t1\nversion\t1\n";
    const auto head=api+"id\tbox\nprovider\tnative\n";
    const auto manifest=head+"geometry\ta\nmap\ta\nmaterials\ta\nvehicles\ta\neconomy\ta\nscenario\tb\n";
    reject([&]{(void)assets::parse_manifest(head+"map\t../escape");},"invalid_path");
    reject([&]{(void)assets::parse_manifest(head+"ui\t/absolute");},"invalid_path");
    reject([&]{(void)assets::parse_manifest(head+"ui\tC:/escape");},"invalid_path");
    reject([&]{(void)assets::parse_manifest(head+"id\tnext");},"duplicate");
    reject([&]{(void)assets::parse_manifest(head+"typo\ta");},"unknown_category");
    write(first/"set.tsv",manifest);
    write(first/"a","ok");
    write(root/"other"/"set.tsv",api+"id\tsecond\nprovider\tsteam\n");
    write(root/"old"/"set.tsv","reht2-set\t0\n");
    write(root/"patch"/"set.tsv",api+"id\tpatch\nprovider\toverlay\nbase\tbox@1\nscenario\tc\n");
    write(root/"patch"/"c","changed");
    auto r=adapters::discover({root,root});
    CHECK(r.installed.size()==3 && r.problems.size()==1);
    const adapters::Selection plain{"box",{}},patched{"box",{"patch"}};
    reject([&]{(void)adapters::mount(r,plain);},"missing_resource");
    reject([&]{(void)adapters::mount(r,{"second",{"patch"}});},"incompatible_base");
    reject([&]{(void)adapters::mount(r,{"patch",{}});},"base_required");
    reject([&]{(void)adapters::mount(r,{"box",{"patch","patch"}});},"duplicate_overlay");
    const auto a=adapters::mount(r,patched);
    CHECK(a.resources.contents.at("scenario")=="changed");
    write(first/"b","original");
    const auto b=adapters::mount(r,plain);
    CHECK(b.resources.contents.at("scenario")=="original" && a.resources.fingerprint!=b.resources.fingerprint);
    write(first/"b","new");
    CHECK(adapters::mount(r,plain).resources.fingerprint!=b.resources.fingerprint);
    const auto config=tmp.path/"choice";
    adapters::write_selection(r,patched,config);
    CHECK(adapters::read_selection(config).overlays==patched.overlays);
    adapters::write_selection(r,plain,config);
    CHECK(adapters::read_selection(config).id=="box" && adapters::read_selection(config).overlays.empty());
    write(root/"duplicate"/"set.tsv",manifest);
    write(root/"future"/"set.tsv","reht2-set\t1\nengine\t999\n");
    auto bad=adapters::discover({root});
    CHECK(!bad.installed.count("box") && bad.problems.size()==3);
}
