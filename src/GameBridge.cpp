#include "GameBridge.hpp"

#include <Geode/utils/file.hpp>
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
            case GameObjectType::Decoration:
            case GameObjectType::Collectible:
            case GameObjectType::SecretCoin:
            case GameObjectType::UserCoin:
                info.kind = Kind::Deco;
                break;
            // triggers, collision blocks, enter effects, ... - never copied into drill stations
            default:
                info.kind = Kind::Other;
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

bool isDrillsLevel(GJGameLevel* level) {
    return level && level->m_levelType == GJLevelType::Editor && std::string_view(level->m_levelName).starts_with("Drills ");
}

int recordingIDFor(GJGameLevel* level) {
    if (!level || isDrillsLevel(level)) return 0;
    int id = level->m_levelID.value();
    if (id > 0) return id;
    // a local copy of an online level (the Runs level, or your own copy) has the same layout
    if (level->m_levelType == GJLevelType::Editor) {
        int original = level->m_originalLevel.value();
        if (original > 0) return original;
    }
    return 0;
}

// ---------------------------------------------------------------- files

static std::optional<std::string> readFile(char const* folder, int id) {
    auto path = Mod::get()->getSaveDir().join(folder).join(fmt::format("{}.txt", id));
    auto res = file::readString(path);
    if (!res) return std::nullopt;
    return std::move(res).unwrap();
}

static void writeFile(char const* folder, int id, std::string const& data) {
    auto dir = Mod::get()->getSaveDir().join(folder);
    (void)file::createDirectoryAll(dir);
    auto res = file::writeString(dir.join(fmt::format("{}.txt", id)), data);
    if (!res) log::error("Couldn't save {}/{}: {}", folder, id, res.unwrapErr());
}

Profile loadProfile(int levelID) {
    if (levelID <= 0) return {};
    if (auto s = readFile("profiles", levelID)) return Profile::deserialize(*s);
    return {};
}

void saveProfile(int levelID, Profile const& profile) {
    if (levelID > 0) writeFile("profiles", levelID, profile.serialize());
}

PracticeStats loadStats(int levelID) {
    return PracticeStats::deserialize(Mod::get()->getSavedValue<std::string>(fmt::format("stats-{}", levelID), ""));
}

void saveStats(int levelID, PracticeStats const& stats) {
    Mod::get()->setSavedValue<std::string>(fmt::format("stats-{}", levelID), stats.serialize());
}

static std::string sessionKey(int levelID, CoachSession::Role role) {
    return fmt::format("session-{}-{}", role == CoachSession::Role::Drills ? "drills" : "runs", levelID);
}

std::optional<CoachSession> loadSession(int levelID, CoachSession::Role role) {
    if (levelID <= 0) return std::nullopt;
    auto s = Mod::get()->getSavedValue<std::string>(sessionKey(levelID, role), "");
    if (s.empty()) return std::nullopt;
    return CoachSession::deserialize(s);
}

void saveSession(CoachSession const& session) {
    Mod::get()->setSavedValue<std::string>(sessionKey(session.sourceLevelID, session.role), session.serialize());
}

Difficulty loadDifficulty(int levelID) {
    int d = Mod::get()->getSavedValue<int>(fmt::format("difficulty-{}", levelID), 0);
    return static_cast<Difficulty>(std::clamp(d, 0, 2));
}

void saveDifficulty(int levelID, Difficulty d) {
    Mod::get()->setSavedValue<int>(fmt::format("difficulty-{}", levelID), static_cast<int>(d));
}

void cacheOriginal(int levelID, std::string const& levelString) {
    if (levelID > 0 && !levelString.empty()) writeFile("originals", levelID, levelString);
}

bool hasOriginal(int levelID) {
    return readFile("originals", levelID).has_value();
}

// ---------------------------------------------------------------- practice set

GJGameLevel* findPracticeLevel(int sourceID, CoachSession::Role role) {
    auto llm = LocalLevelManager::sharedState();
    if (!llm || !llm->m_localLevels) return nullptr;
    std::string_view prefix = role == CoachSession::Role::Drills ? "Drills " : "Runs ";
    for (auto level : CCArrayExt<GJGameLevel*>(llm->m_localLevels)) {
        if (level && level->m_originalLevel.value() == sourceID && std::string_view(level->m_levelName).starts_with(prefix)) {
            return level;
        }
    }
    return nullptr;
}

BuildResult buildPracticeSet(int sourceID, std::string const& sourceName, GJGameLevel* info, Difficulty difficulty) {
    BuildResult r;
    auto fail = [&](std::string msg) {
        r.ok = false;
        r.message = std::move(msg);
        return r;
    };
    auto raw = readFile("originals", sourceID);
    if (!raw) return fail("The coach doesn't have this level's data yet.\nOpen the Coach from the level ID again.");
    std::string err;
    auto plain = decompressLevelString(*raw, &err);
    if (!plain) return fail(err);
    auto parsed = parseLevel(*plain, classify, &err);
    if (!parsed) return fail(err);
    if (parsed->platformer) return fail("This is a platformer level. The coach only works on\nnormal levels that go left to right.");

    auto mod = Mod::get();
    Profile profile = loadProfile(sourceID);
    if (profile.levelLength <= 0) profile.levelLength = parsed->maxX;
    PracticeStats stats = loadStats(sourceID);

    AnalyzerConfig ac;
    ac.maxSections = std::clamp(mod->getSavedValue<int>("popup-sections", 5), 1, 10);
    ac.sectionSeconds = static_cast<float>(std::clamp(mod->getSavedValue<int>("popup-length", 4), 2, 10));
    ac.leadSeconds = static_cast<float>(mod->getSettingValue<double>("lead-seconds"));
    PlanConfig pc;
    pc.baseGoal = static_cast<int>(mod->getSettingValue<int64_t>("reps-goal"));
    pc.microDrills = mod->getSettingValue<bool>("micro-drills");
    applyDifficulty(difficulty, ac, pc);

    Profile const* prof = profile.empty() ? nullptr : &profile;
    auto analysis = analyze(*parsed, ac, prof, &stats);
    if (analysis.sections.empty()) return fail("The coach didn't find any gameplay to practice in this level.");
    auto plan = planPractice(*parsed, analysis, prof, &stats, pc);

    // Nerfed / Buffed change the level itself (only ever removing hazards / adding them away from your path)
    auto remix = remixLevel(*parsed, analysis, prof, difficulty);
    GenOptions gen;
    gen.addLabels = mod->getSettingValue<bool>("labels");
    gen.remix = &remix;
    auto drillsStr = buildDrillsLevel(*parsed, plan, gen);
    auto runsStr = buildRunsLevel(*parsed, plan, gen);

    auto glm = GameLevelManager::sharedState();
    auto makeOrUpdate = [&](CoachSession::Role role, std::string const& str) -> GJGameLevel* {
        GJGameLevel* level = findPracticeLevel(sourceID, role);
        if (!level) {
            GJGameLevel* from = info ? info : findPracticeLevel(sourceID, role == CoachSession::Role::Drills
                                                                              ? CoachSession::Role::Runs
                                                                              : CoachSession::Role::Drills);
            if (!from) return nullptr;
            level = glm->createNewLevel();
            if (!level) return nullptr;
            // same steps GD uses when you copy a level: song, settings, length, ...
            level->copyLevelInfo(from);
            std::string name = (role == CoachSession::Role::Drills ? "Drills " : "Runs ") + sourceName;
            if (name.size() > 20) name.resize(20);
            level->m_levelName = name;
        }
        level->m_levelString = compressLevelString(str);
        level->m_originalLevel = sourceID;
        return level;
    };
    bool noDrills = drillsStr.empty();
    if (noDrills) {
        // Nothing to cut out yet - still rebuild it, so it never keeps an old design around
        auto text = [](float y, std::string const& t, float scale) {
            return "1,914,2,300,3," + fmtNum(y) + ",32," + fmtNum(scale) + ",31," + encodeTextObjectString(t) + ";";
        };
        drillsStr = parsed->header + ";" + text(285, "NO DRILL STATIONS YET", 0.7f) +
                    text(250, "The coach only starts you where one of your runs really went.", 0.4f) +
                    text(230, "Play the real level (or the Runs level), then come back.", 0.4f) + "1,1,2,15,3,15;";
    }
    if (noDrills ? findPracticeLevel(sourceID, CoachSession::Role::Drills) != nullptr || info : true) {
        r.drills = makeOrUpdate(CoachSession::Role::Drills, drillsStr);
    }
    r.runs = makeOrUpdate(CoachSession::Role::Runs, runsStr);
    if (!r.drills && !r.runs) return fail("GD couldn't create the practice levels.");
    LocalLevelManager::sharedState()->save(false);

    if (r.drills && !noDrills) {
        saveSession(CoachSession::fromDrills(plan.drills, CoachSession::Role::Drills, difficulty, sourceID, sourceName, parsed->maxX));
    } else {
        mod->setSavedValue<std::string>(fmt::format("session-drills-{}", sourceID), "");
    }
    saveSession(CoachSession::fromDrills(plan.runs, CoachSession::Role::Runs, difficulty, sourceID, sourceName, parsed->maxX));
    saveDifficulty(sourceID, difficulty);
    if (profile.levelLength > 0 && !profile.empty()) saveProfile(sourceID, profile);

    r.ok = true;
    r.drillCount = noDrills ? 0 : static_cast<int>(plan.drills.size());
    r.runCount = static_cast<int>(plan.runs.size());
    for (auto const& d : plan.drills) {
        r.totalStarts++;
        r.exactStarts += d.entry.exact ? 1 : 0;
    }
    r.summary = plan.summary;
    if (!remix.summary.empty()) r.summary += "\n" + remix.summary;
    return r;
}

} // namespace pcoach::bridge
