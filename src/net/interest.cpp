// Interest management (see interest.hpp): who is told of whose poses.

#include "net/interest.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace redgem::net {

void InterestFilter::set_radius(float radius) {
  const float usable = std::isfinite(radius) ? std::clamp(radius, 0.0f, kMostInterestRadius) : 0.0f;
  if (usable == radius_) return;
  radius_ = usable;
  reaches_.clear();  // who is in reach of what is judged again, from whole poses
}

void InterestFilter::track(int peer, const std::string& key, Vec3 position) {
  auto& objects = places_[peer];
  const auto known = objects.find(key);
  if (known != objects.end()) {
    known->second = position;
    return;
  }
  if (objects_ >= kMaxInterestObjects) clear();
  places_[peer][key] = position;
  ++objects_;
}

PoseReach InterestFilter::reach(int receiver, int sender, const std::string& key, Vec3 position) {
  if (!enabled()) return PoseReach::AsSent;
  Reach& reach = reach_of(receiver, sender, key);
  if (!anchored(receiver)) return hears_everything(reach);
  const float limit = reach.inside ? radius_ * kInterestLeaveShare : radius_;
  return near(receiver, position, limit) ? in_reach(reach) : out_of_reach(reach);
}

PoseReach InterestFilter::hears_everything(Reach& reach) {
  reach.inside = true;
  reach.whole_owed = 0;
  return PoseReach::AsSent;
}

PoseReach InterestFilter::in_reach(Reach& reach) {
  if (!reach.inside) {
    reach.inside = true;
    reach.whole_owed = kWholePosesOnEntry;
  }
  if (reach.whole_owed == 0) return PoseReach::AsSent;
  --reach.whole_owed;
  return PoseReach::Whole;
}

PoseReach InterestFilter::out_of_reach(Reach& reach) {
  reach.inside = false;
  reach.whole_owed = 0;
  return PoseReach::Skip;
}

bool InterestFilter::anchored(int receiver) const {
  const auto anchors = places_.find(receiver);
  return anchors != places_.end() && !anchors->second.empty();
}

bool InterestFilter::near(int receiver, Vec3 position, float limit) const {
  const float limit_squared = limit * limit;
  for (const auto& object : places_.at(receiver)) {
    const Vec3 away = position - object.second;
    if (dot(away, away) <= limit_squared) return true;
  }
  return false;
}

InterestFilter::Reach& InterestFilter::reach_of(int receiver, int sender, const std::string& key) {
  const Told told{receiver, sender, key};
  const auto known = reaches_.find(told);
  if (known != reaches_.end()) return known->second;
  if (reaches_.size() >= kMaxInterestReaches) reaches_.clear();
  return reaches_[told];
}

void InterestFilter::forget(int peer) {
  const auto objects = places_.find(peer);
  if (objects != places_.end()) {
    objects_ -= objects->second.size();
    places_.erase(objects);
  }
  for (auto reach = reaches_.begin(); reach != reaches_.end();) {
    const bool its = std::get<0>(reach->first) == peer || std::get<1>(reach->first) == peer;
    reach = its ? reaches_.erase(reach) : std::next(reach);
  }
}

void InterestFilter::clear() {
  places_.clear();
  objects_ = 0;
  reaches_.clear();
}

}  // namespace redgem::net
