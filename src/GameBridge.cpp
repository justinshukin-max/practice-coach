#include "GameBridge.hpp"

#include <unordered_map>

using namespace geode::prelude;

namespace pcoach::bridge {

ObjInfo classify(int id) {
    bool known = false;
    auto special = classifySpecialId(id, known);
    if (known) return special;

    static std::unordered_map<int, ObjInfo> cache;
    if (auto it = cache.find(id); it != cache.end()) return it->second;

    ObjInfo info{Kind::Deco, 0};
    // Ask the game what this object is. createWithKey returns an autoreleased object (or null for
    // IDs that don't exist), so nothing leaks.
    if (auto obj = GameObject::createWithKey(id)) {
        switch (obj->m_objectType) {
            case GameObjectType::Solid:
            case GameObjectType::Slope:
            case GameObjectType::Breakable:
                info.kind = Kind::Solid;
                break;
            case GameObjectType::Hazard:
            case GameObjectType::AnimatedHazard:
                info.kind = Kind::Hazard;
                break;
            case GameObjectType::YellowJumpPad:
            case GameObjectType::PinkJumpPad:
            case GameObjectType::GravityPad:
            case GameObjectType::RedJumpPad:
            case GameObjectType::SpiderPad:
                info.kind = Kind::Pad;
                break;
            case GameObjectType::YellowJumpRing:
            case GameObjectType::PinkJumpRing:
            case GameObjectType::GravityRing:
            case GameObjectType::GreenRing:
            case GameObjectType::DropRing:
            case GameObjectType::RedJumpRing:
            case GameObjectType::CustomRing:
            case GameObjectType::DashRing:
            case GameObjectType::GravityDashRing:
            case GameObjectType::SpiderOrb:
            case GameObjectType::TeleportOrb:
                info.kind = Kind::Orb;
                break;
            case GameObjectType::TeleportPortal:
                info.kind = Kind::Teleport;
                break;
            default:
                info.kind = Kind::Deco;
                break;
        }
    } else {
        info = classifyOffline(id);
    }
    cache[id] = info;
    return info;
}

std::optional<std::string> decompressLevelString(std::string const& data, std::string* error) {
    if (data.empty()) {
        if (error) *error = "The server sent no level data.";
        return std::nullopt;
    }
    // Plain (uncompressed) level strings start with the settings ("kS..") or an object ("1,")
    if (data.rfind("kS", 0) == 0 || data.rfind("kA", 0) == 0 || data.rfind("1,", 0) == 0) return data;

    std::string out = ZipUtils::decompressString(data, false, 0);
    if (out.empty()) {
        if (error) *error = "Couldn't unpack the level data.";
        return std::nullopt;
    }
    return out;
}

std::string compressLevelString(std::string const& plain) {
    // gzip + URL-safe base64, no XOR - the format GD keeps editor levels in.
    // 2.2091 added the compression level argument; 6 is zlib's default.
    return ZipUtils::compressString(plain, false, 6, 0);
}

// ---- saved data

static constexpr size_t MAX_RECORDED_LEVELS = 40;

Recording loadRecording(int levelID) {
    if (levelID <= 0) return {};
    auto str = Mod::get()->getSavedValue<std::string>(fmt::format("rec-{}", levelID), "");
    return Recording::deserialize(str);
}

void saveRecording(int levelID, Recording const& rec) {
    if (levelID <= 0) return;
    auto mod = Mod::get();
    // keep the list of recorded levels bounded so the save file can't grow forever
    auto index = mod->getSavedValue<std::string>("rec-index", "");
    std::vector<std::string> ids;
    for (auto part : split(index, ',')) {
        if (!part.empty() && part != std::to_string(levelID)) ids.emplace_back(part);
    }
    ids.push_back(std::to_string(levelID));
    while (ids.size() > MAX_RECORDED_LEVELS) {
        mod->setSavedValue<std::string>(fmt::format("rec-{}", ids.front()), "");
        ids.erase(ids.begin());
    }
    std::string newIndex;
    for (auto& id : ids) {
        if (!newIndex.empty()) newIndex += ',';
        newIndex += id;
    }
    mod->setSavedValue<std::string>("rec-index", newIndex);
    mod->setSavedValue<std::string>(fmt::format("rec-{}", levelID), rec.serialize());
}

std::optional<CoachSession> loadSession(int sourceLevelID) {
    if (sourceLevelID <= 0) return std::nullopt;
    auto str = Mod::get()->getSavedValue<std::string>(fmt::format("session-{}", sourceLevelID), "");
    if (str.empty()) return std::nullopt;
    return CoachSession::deserialize(str);
}

void saveSession(CoachSession const& session) {
    Mod::get()->setSavedValue<std::string>(fmt::format("session-{}", session.sourceLevelID), session.serialize());
}

// ---- live game state

PlayerState stateOf(GJBaseGameLayer* layer, PlayerObject* p) {
    PlayerState st;
    // same order GD itself uses when it creates a start position from the player
    if (p->m_isShip) st.mode = Mode::Ship;
    else if (p->m_isBall) st.mode = Mode::Ball;
    else if (p->m_isBird) st.mode = Mode::Ufo;
    else if (p->m_isDart) st.mode = Mode::Wave;
    else if (p->m_isRobot) st.mode = Mode::Robot;
    else if (p->m_isSpider) st.mode = Mode::Spider;
    else if (p->m_isSwing) st.mode = Mode::Swing;
    else st.mode = Mode::Cube;

    float sp = p->m_playerSpeed; // 0.7, 0.9, 1.1, 1.3, 1.6
    if (sp < 0.8f) st.speed = Speed::Slow;
    else if (sp < 1.0f) st.speed = Speed::Normal;
    else if (sp < 1.2f) st.speed = Speed::Fast;
    else if (sp < 1.45f) st.speed = Speed::Faster;
    else st.speed = Speed::Fastest;

    st.mini = p->m_vehicleSize < 1.0f;
    st.flipped = p->m_isUpsideDown;
    st.mirrored = layer->m_gameState.m_isFlipped;
    st.dual = layer->m_gameState.m_isDualMode;
    return st;
}

int recordingIDFor(GJGameLevel* level) {
    if (!level) return 0;
    int id = level->m_levelID.value();
    if (id > 0) return id;
    // a local copy (e.g. a practice level made by this mod) shares the recording of the original
    if (level->m_levelType == GJLevelType::Editor) {
        int original = level->m_originalLevel.value();
        if (original > 0) return original;
    }
    return 0;
}

} // namespace pcoach::bridge
