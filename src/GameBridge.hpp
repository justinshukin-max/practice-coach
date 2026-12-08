// Glue between the pure coach logic (core/) and Geometry Dash.
#pragma once

#include "core/Core.hpp"

#include <Geode/Geode.hpp>

namespace pcoach::bridge {

// Special-ID table first, then GD's own object type (cached per object ID).
ObjInfo classify(int id);

// Level strings from the servers are gzip + base64. Very old levels may be plain text.
std::optional<std::string> decompressLevelString(std::string const& data, std::string* error);
std::string compressLevelString(std::string const& plain);

// Your attempts on a level (deaths + where you were), saved with the mod's data.
Recording loadRecording(int levelID);
void saveRecording(int levelID, Recording const& rec);

// Sections of a generated practice level, keyed by the ID of the level it was made from.
std::optional<CoachSession> loadSession(int sourceLevelID);
void saveSession(CoachSession const& session);

PlayerState stateOf(GJBaseGameLayer* layer, PlayerObject* player);

// The online level ID whose data a play session belongs to (0 = don't record).
int recordingIDFor(GJGameLevel* level);

} // namespace pcoach::bridge
