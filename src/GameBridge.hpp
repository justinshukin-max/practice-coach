// Glue between the pure coach logic (core/) and Geometry Dash.
#pragma once

#include "core/Core.hpp"

#include <Geode/Geode.hpp>

namespace pcoach::bridge {

// Special-ID table first, then GD's own object type (cached per object ID).
ObjInfo classify(int id);

std::optional<std::string> decompressLevelString(std::string const& data, std::string* error);
std::string compressLevelString(std::string const& plain);

PlayerState stateOf(GJBaseGameLayer* layer, PlayerObject* player);

// The online level whose data a play session belongs to (0 = don't record).
// The Runs level is the original level, so it counts; the Drills level is rearranged, so it doesn't.
int recordingIDFor(GJGameLevel* level);
bool isDrillsLevel(GJGameLevel* level);

// ---- saved data (in the mod's save folder)
Profile loadProfile(int levelID);
void saveProfile(int levelID, Profile const& profile);
PracticeStats loadStats(int levelID);
void saveStats(int levelID, PracticeStats const& stats);
std::optional<CoachSession> loadSession(int levelID, CoachSession::Role role);
void saveSession(CoachSession const& session);
Difficulty loadDifficulty(int levelID);
void saveDifficulty(int levelID, Difficulty d);
// the original level data, so the coach can redesign the practice levels any time, offline
void cacheOriginal(int levelID, std::string const& levelString);
bool hasOriginal(int levelID);

// ---- the practice set: "Drills <name>" (new level of drill stations) + "Runs <name>" (original + start positions)
GJGameLevel* findPracticeLevel(int sourceID, CoachSession::Role role);

struct BuildResult {
    bool ok = false;
    std::string message;
    GJGameLevel* drills = nullptr;
    GJGameLevel* runs = nullptr;
    std::string summary;
    int drillCount = 0, runCount = 0, exactStarts = 0, totalStarts = 0;
};
// Creates the levels if they don't exist yet (needs `info`, the online level, for song/settings),
// otherwise redesigns them in place with everything the coach knows now.
BuildResult buildPracticeSet(int sourceID, std::string const& sourceName, GJGameLevel* info, Difficulty difficulty);

} // namespace pcoach::bridge
