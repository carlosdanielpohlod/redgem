#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>

#include "core/math.hpp"

// Interest management: whose poses a machine is told of, so a room's traffic need not grow with
// the square of its size. With a radius set, a pose goes only to the machines with an object of
// their own within it of the object posed (their objects are where they are in the world: a
// player character, a camera rig, whatever the game syncs for them). A machine with no object
// the host knows of (a spectator, a player not spawned yet) is told of everything, as is every
// machine while no radius is set (the default).
// Leaving takes a little more room than entering (kInterestLeaveShare), so an object on the
// edge does not flicker in and out. One coming back in is sent whole for its first few poses
// (kWholePosesOnEntry): the poses it missed said only what changed since the one before, which
// means nothing to a machine that never heard them, and over datagrams a whole pose can be lost
// like any other. From the last whole pose on, what changed adds up again.
// The host hears every pose itself whatever the radius: they arrive there anyway, and its
// scripts (authority, lag compensation, movement validation) go by where everything is. Game
// messages (Network.emit) are never filtered: only poses are.
namespace redgem::net {

// The largest interest radius a game may set, in meters (game.json's network.interest_radius,
// Network.interest_radius). 0, the default, is no filtering: every pose to every machine.
inline constexpr float kMostInterestRadius = 10000.0f;
// How much farther than the radius an object may go before a machine stops hearing of it.
inline constexpr float kInterestLeaveShare = 1.25f;
// How many of an object's poses go whole to a machine it just came back within reach of.
inline constexpr int kWholePosesOnEntry = 3;
// The objects whose places are remembered for this, all machines together, and the
// (machine told, machine posing, object) pairs whose reach is remembered. Past either, what is
// remembered is forgotten and started over: a machine then hears of everything until places are
// known again, and whole poses put its objects right. (A game spawning and destroying objects
// without end would otherwise fill both up.)
inline constexpr std::size_t kMaxInterestObjects = 16384;
inline constexpr std::size_t kMaxInterestReaches = 65536;

// What one pose is to one machine that might be told of it.
enum class PoseReach {
  Skip,    // out of its reach: nothing is sent
  AsSent,  // in reach, and it heard the poses before: what changed is enough
  Whole,   // just came within reach: only the whole pose puts it where the object is
};

class InterestFilter {
 public:
  // The radius, in meters; 0 turns filtering off. A new radius starts every reach over (the
  // next pose in reach goes whole), so changing it mid-game loses nobody's place.
  void set_radius(float radius);
  float radius() const { return radius_; }
  bool enabled() const { return radius_ > 0.0f; }

  // Where machine `peer`'s object `key` is, as its newest pose said (or the host placed it).
  void track(int peer, const std::string& key, Vec3 position);
  // Whether machine `receiver` is told of machine `sender`'s object `key` at `position`, and
  // how. Each answer is remembered: call it once per pose per machine that might be told.
  PoseReach reach(int receiver, int sender, const std::string& key, Vec3 position);
  // Forgets a machine that left: its objects' places, and every reach to or from it (its id
  // may be someone else's next, who knows none of the objects yet).
  void forget(int peer);
  // Forgets every place and reach, keeping the radius (the game ended).
  void clear();

 private:
  struct Reach {
    bool inside = false;
    int whole_owed = 0;  // poses still to go whole, the next one included
  };
  // A machine told, a machine posing, and the posing machine's object.
  using Told = std::tuple<int, int, std::string>;

  // Whether any object of `receiver`'s is known to be anywhere.
  bool anchored(int receiver) const;
  // Whether `position` is within `limit` of any object of `receiver`'s.
  bool near(int receiver, Vec3 position, float limit) const;
  Reach& reach_of(int receiver, int sender, const std::string& key);
  // A machine with nothing of its own known hears of everything, as sent: what changed keeps
  // adding up for it while it does.
  static PoseReach hears_everything(Reach& reach);
  // In reach: whole for the first poses after coming in, as sent from then on.
  static PoseReach in_reach(Reach& reach);
  static PoseReach out_of_reach(Reach& reach);

  float radius_ = 0.0f;
  std::map<int, std::unordered_map<std::string, Vec3>> places_;  // by machine, then object key
  std::size_t objects_ = 0;                                      // places held, all machines together
  std::map<Told, Reach> reaches_;
};

}  // namespace redgem::net
