#include "game/world/ContractWorld.h"
#include "game/ai/AiWorldStart.h"
#include "game/ai/Player.h"
#include "game/ai/ProcessMove.h"
#include "game/economy/Merchandise.h"
#include "game/economy/PeriodicJob.h"
#include "game/economy/VehicleOrders.h"
#include "game/road/RoadGlobals.h"
#include "game/road/RoadSegment.h"
#include "game/road/dNode.h"
#include "game/road/dRoad.h"
#include "game/world/WorldLoad.h"
#include <cmath>
#include <stdexcept>

ContractWorld::ContractWorld(const reht2::assets::Contract& data, const reht2::model::VehicleSpec& truck)
    : height(truck.wheel_radius_m + 0.38) {
    std::vector<dVector3> points;
    for (const auto& mark : data.road.marks)
        points.emplace_back(mark.xyz[0], mark.xyz[1], mark.xyz[2]);
    if (points.size() < 2) throw std::invalid_argument("empty route");
    ResetAiWorld();
    gAiTimeCache = gPrevTickTime = 0;

    // Populate the same registries that WorldLoad normally fills from WAY and Scheme.
    gNodes.push_back(new dNode(data.road.from.c_str()));
    gNodes.push_back(new dNode(data.road.to.c_str()));
    gNodes.front()->mPos = points.front();
    gNodes.back()->mPos = points.back();
    gNodes.front()->mId = 0;
    gNodes.back()->mId = 1;
    auto* road = new dRoad;
    gRoads.push_back(road);
    road->mId = 0;
    road->mStartNode = gNodes.front();
    road->mEndNode = gNodes.back();
    auto* segment = new dRoadSegment(points);
    road->mSegments.push_back(segment);
    segment->mRoadIdx = segment->mSegIdx = 0;
    road->mLength = segment->TotalLength();

    auto* vehicle = new EVehicle;
    gEVehicles.push_back(vehicle);
    vehicle->mIndex = 0;
    vehicle->mKind = EVehicle::kLorry;
    auto name = truck.key;
    driver = InitNewPlayerByName(name.data());
    driver->mRole = kRoleTrucker;
    driver->mTractorOrders = new VehicleOrders(VehicleId(0));
    driver->mHops.emplace_back(0, road);
    driver->mHops.emplace_back(1, nullptr);
    auto start = GetRoadPosition(road->mId);
    driver->UpdatePosition(&start);
    SetPlayerMoney(driver->mThePool, double(data.opening) / 1000000.);
    updatePose();

    auto& goods = gMerchandises.emplace_back();
    goods.mUnitWeight = data.product.unit_kg;
    goods.mUnitVolume = data.product.unit_m3;
    goods.mValueScale = data.product.unit_value;
    goods.mRewardDiscount = data.product.pricing;
    goods.mDurability = data.product.resistance;
    auto& order = driver->mTractorOrders->mOrders.emplace_back();
    order.mMerchId = 0;
    order.mStatus = DeliveryOrder::kStatusTownOrder;
    order.mIntegrity = 1;
    order.mPickupPos = start;
    order.mRouteDistance = road->mLength;
    payload = truck.capacity.kg;
    double volume = truck.capacity.m3;
    FitCapacityToMerchandise(&payload, &volume, &order.mQuantity, &goods);
    CalcOrderReward(driver->mThePool, &order, 0, 0);
}

ContractWorld::~ContractWorld() {
    ResetAiWorld();
}

double ContractWorld::balance() const { return driver->mMoney; }

void ContractWorld::updatePose() {
    const auto& position = driver->mPositionCoords;
    pose.x = position.x;
    pose.y = position.y;
    pose.z = position.z + height;
    if (driver->mPosition.IsRoadIdValid()) {
        const auto tangent = GetRoadTangentD(driver->mPosition);
        pose.yaw = std::atan2(tangent.y, tangent.x);
    }
}

void ContractWorld::step(bool move) {
    if (finished()) return;
    constexpr double dt = 0.033;
    gPrevTickTime = gAiTimeCache;
    gAiTimeCache = double(++pose.drive.tick) * dt;
    auto& orders = driver->mTractorOrders->mOrders;
    double penalty = 0;
    if (ExpireOrders(&orders, &penalty)) {
        credit = -penalty;
        expired = true;
    } else {
        const auto previous = driver->mPositionCoords;
        ProcessMove(driver->mThePool, !move);
        const auto& p = driver->mPositionCoords;
        const double ds = std::hypot(p.x - previous.x, p.y - previous.y, p.z - previous.z);
        pose.drive.position_m += ds;
        pose.drive.speed_m_s = ds / dt;
        updatePose();
        if (!IsRouteFinished(driver)) return;
        credit = GetOrderProfit(&orders.front(), 0, 1, nullptr, nullptr);
        orders.clear();
        paid = true;
    }
    SetPlayerMoney(driver->mThePool, balance() + credit);
}
