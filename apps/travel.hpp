#pragma once

#include <reht2/assets/catalog.hpp>
#include <reht2/formats/messages.hpp>
#include <reht2/presentation/map.hpp>
#include <reht2/presentation/pager.hpp>
#include <reht2/session/employment.hpp>
#include <reht2/sim/shortcuts.hpp>
#include <filesystem>
#include <sstream>

namespace delivery_io {
struct PanelOptions {
    std::filesystem::path messages,load,save;
    bool active() const { return !keys.empty() || !messages.empty() || !load.empty() || !save.empty(); }
    std::vector<std::pair<std::uint32_t,std::string>> keys;
};
int cut_scan(const std::vector<std::string>&);
void panel_key(PanelOptions&,const std::string&);
int map_scan(const std::vector<std::string>&);

class Travel {
public:
    Travel(const reht2::assets::Catalog&,const std::filesystem::path&);
    void start_map(const reht2::assets::Catalog&,std::uint64_t edition,const std::filesystem::path&);
    void save_map(std::uint64_t edition,const std::filesystem::path& root,const std::filesystem::path&) const;
    void draw_roads(std::ostream&) const;
    void sample(const reht2::session::Delivery&,const PanelOptions&,const reht2::session::Employment*);
    void update_fleet(const reht2::session::Employment&,const reht2::sim::Market::Fleet&);
    void worker(std::uint32_t id,const reht2::model::Variant&,
                const std::vector<reht2::session::WorkerPosition>&,bool left);
    void report(std::ostream&) const;
private:
    friend int map_scan(const std::vector<std::string>&);
    void post(const std::string&,reht2::presentation::Argument value={},
              reht2::presentation::Urgency priority=reht2::presentation::Urgency::news);
    void road(const reht2::model::RoadSite*);
    void write(std::ostream&,const reht2::model::TruckPose&) const;
    void history(std::ostream&) const;
    void discovery(std::ostream&) const;
    std::optional<reht2::sim::Shortcuts> cuts;
    std::vector<std::uint32_t> opened;
    std::optional<reht2::model::Guidance> shortcut;
    bool observe(std::uint32_t driver,const reht2::model::TruckPose&,const reht2::model::RoadSite*,bool refresh);
    reht2::model::RoadAtlas atlas;
    reht2::formats::Messages texts;
    reht2::presentation::Pager pager;
    reht2::presentation::TravelMap map;
    reht2::model::Location centre{};
    std::string event;
    std::size_t fines=0,calls=0,index=0,frames=0,permits=0,notifications=0;
    bool fleet_changed=false;
    double integrity=1.;
    std::ostringstream trace,workers;
};
} // namespace delivery_io
