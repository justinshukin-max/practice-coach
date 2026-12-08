// Helpers shared by the core .cpp files (not part of the public API).
#pragma once

#include "Core.hpp"

namespace pcoach::detail {

bool parseInt(std::string_view s, int& out);
bool parseFloat(std::string_view s, float& out);
bool isGameplay(Kind k);
bool isStateEvent(Kind k);
// objects that may be copied into a drill station (gameplay + looks, never triggers)
bool isCopyable(Kind k);
bool isMovementTrigger(int id);

struct Tracker {
    PlayerState st;
    float lastModeY = -1, lastModeX = -1;
    float lastGravityY = -1, lastGravityX = -1;
    double apply(Obj const& o); // returns how much it changed (0 = nothing)
};

Tracker trackerAt(ParsedLevel const& level, float x);
double modeFactor(PlayerState const& st);
float estimateSpawnY(ParsedLevel const& level, Tracker const& tr, float x);
bool gameplayIsDynamic(ParsedLevel const& level, float x0, float x1);
} // namespace pcoach::detail

namespace pcoach {
std::string addedObjectString(AddedObj const& a, float dx);
}

namespace pcoach::detail {

} // namespace pcoach::detail
