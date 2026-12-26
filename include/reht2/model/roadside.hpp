#pragma once
#include <reht2/model/delivery.hpp>

namespace reht2::model {
enum class PadKind { hidden,base,road,parking };
enum class FindKind { marker,crate,empty,loaded,parked };
struct StandPoint {
    unsigned node=0;
    PadKind type{};
    TruckPose pose{};
    std::string room;
    std::uint32_t local_targets=0; // buyers inside the minimum freight range
};
struct Find {
    unsigned node=0,serial=0;
    FindKind kind{};
    unsigned model=0,goods=0,target=0;
    TruckPose pose{};
    std::uint64_t since=0;
    bool released=false;
    bool trailer() const noexcept { return kind==FindKind::empty || kind==FindKind::loaded; }
    bool cargo() const noexcept { return kind==FindKind::loaded || kind==FindKind::crate; }
    Location point() const noexcept { return {pose.x,pose.y,pose.z}; }
};
} // namespace reht2::model
