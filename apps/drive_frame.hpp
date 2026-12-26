#pragma once
#include "road_hud.hpp"
#include <reht2/adapters/gles2.hpp>
#include <reht2/presentation/truck.hpp>
#include <algorithm>
#include <stdexcept>

namespace trip {
// Keep both SDL front ends on the same road, camera, HUD and effects pass.
inline void draw_trip(Run& run, reht2::model::Scene& scene, reht2::presentation::TruckRig& rig,
                      reht2::adapters::Gles2& device, reht2::presentation::RoadHud* dashboard,
                      int w, int h, double alpha) {
    using namespace reht2;
    const auto bonnet = run.cabin;
    auto frame = presentation::follow(scene,rig,run.session.previous(),run.session.state(),
                                       alpha,static_cast<float>(w)/static_cast<float>(h),bonnet,
                                       run.sky ? &run.sky->frame() : nullptr,run.view());
    frame.record_instances=run.expanded();
    if (run.world && run.world->job) run.world->display(frame,scene,static_cast<float>(w)/static_cast<float>(h));
    else if (run.world && run.world->page==1)
        presentation::show_page(frame,run.world->page_mesh,float(w)/float(h));
    if (run.world) run.world->sheet.update(frame,static_cast<float>(w)/static_cast<float>(h),
                                           run.session.previous(),run.session.state(),alpha,bool(run.world->job));
    if (run.movie && !run.movie->ready()) presentation::show_rec(frame,run.indicator,float(w)/float(h));
    const bool panel=bool(dashboard);
    if (panel) update_hud(*dashboard,run,rig,frame,unsigned(w),unsigned(h));
    const auto views=run.decorate(frame,scene,rig,w,h,bonnet);
    if (!device.drive(frame,views,w,h))
        throw std::runtime_error("invalid trip frame");
    if (panel) device.overlay(*dashboard);
    ++run.frames;
    run.batches = std::max(run.batches,frame.frame.commands.size());
}

} // namespace trip
