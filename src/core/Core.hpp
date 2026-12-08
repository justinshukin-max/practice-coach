// Practice Coach - core logic (no Geode / GD dependencies, so it can be unit tested on any PC).
//
//   plain level string --parseLevel--> ParsedLevel
//   ParsedLevel + Profile (how YOU play it) + PracticeStats (what you've mastered)
//        --analyze-->        Analysis   (the hard sections, ranked)
//        --planPractice-->   PracticePlan (drills: micro pieces, chains, full sections, death spots, runs)
//        --buildDrillsLevel / buildRunsLevel--> two new level strings
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace pcoach {

// Same numbering GD uses for start positions (LevelSettingsObject kA2 / kA4).
enum class Mode : int { Cube = 0, Ship = 1, Ball = 2, Ufo = 3, Wave = 4, Robot = 5, Spider = 6, Swing = 7 };
enum class Speed : int { Normal = 0, Slow = 1, Fast = 2, Faster = 3, Fastest = 4 };

enum class Kind : uint8_t {
    Other,  // triggers, collision blocks, anything with no direct gameplay or look
    Deco,
    Solid,
    Hazard,
    Orb,
    Pad,
    ModePortal,    // param = Mode
    SpeedPortal,   // param = Speed
    GravityPortal, // param: 0 normal, 1 flipped, 2 toggle
    SizePortal,    // param: 0 normal, 1 mini
    MirrorPortal,  // param: 0 normal, 1 mirrored
    DualPortal,    // param: 0 off, 1 on
    Teleport,
    Trigger,
    StartPos,
    Text,
};

struct ObjInfo {
    Kind kind = Kind::Other;
    int param = 0;
};

using Classifier = std::function<ObjInfo(int id)>;

// IDs whose exact meaning matters (portals + their target, orbs, pads, start pos, text).
ObjInfo classifySpecialId(int id, bool& known);
// Special table + common spikes/saws/blocks; unknown IDs = decoration. Used by tests; in game GD is asked.
ObjInfo classifyOffline(int id);

struct PlayerState {
    Mode mode = Mode::Cube;
    Speed speed = Speed::Normal;
    bool mini = false;
    bool flipped = false;
    bool mirrored = false;
    bool dual = false;
};

double unitsPerSecond(Speed s);
char const* modeName(Mode m);
char const* speedName(Speed s);
bool isFlyingMode(Mode m);
std::string describeState(PlayerState const& st);

struct Obj {
    int id = 0;
    float x = 0, y = 0;
    Kind kind = Kind::Other;
    int param = 0;
    uint32_t raw = 0; // index into ParsedLevel::raw
};

struct RawObj {
    int id = 0;
    float x = 0, y = 0;
    Kind kind = Kind::Other;
    uint32_t groupStart = 0; // into ParsedLevel::groupPool
    uint16_t groupCount = 0;
};

struct ParsedLevel {
    std::string header;
    std::vector<std::string> rawObjects; // object strings exactly as in the original
    std::vector<int> rawIds;
    std::vector<RawObj> raw;              // parsed info per raw object (same index)
    std::vector<uint32_t> rawByX;         // raw indices sorted by x
    std::vector<int> groupPool;
    std::unordered_set<int> targetedGroups; // groups some trigger / orb acts on (moves, toggles, ...)
    std::vector<Obj> objects;             // gameplay-relevant objects, sorted by x
    PlayerState start;
    bool platformer = false;
    bool twoPlayer = false;
    float maxX = 0;
};

std::optional<ParsedLevel> parseLevel(std::string_view plain, Classifier const& classify, std::string* error);

class Timeline {
public:
    explicit Timeline(ParsedLevel const& level);
    double timeAt(double x) const;
    double xAt(double t) const;
    Speed speedAt(double x) const;

private:
    struct Seg {
        double x0, t0, v;
        Speed speed;
    };
    std::vector<Seg> m_segs;
};

// ---------------------------------------------------------------- you (recorded while you play)

struct Recording {
    struct Sample {
        float x = 0, y = 0;
        PlayerState state;
    };
    std::map<int, int> deaths;  // key = x / 30
    std::map<int, Sample> path; // key = x / 15, latest alive sample
    int attempts = 0;

    bool empty() const { return deaths.empty() && path.empty(); }
    std::string serialize() const;
    static Recording deserialize(std::string_view s);
    void addDeath(float x);
    void addSample(float x, float y, PlayerState const& st);
    std::optional<Sample> nearestSample(float x, float maxDist) const;
    int deathsBetween(float x0, float x1) const;
};

struct Attempt {
    enum Result : uint8_t { Abandoned = 0, Died = 1, Completed = 2 };
    float startX = 0, endX = 0;
    Result result = Abandoned;
    bool practice = false;
    std::vector<std::pair<float, bool>> clicks; // (x, pressed) for player 1
    std::vector<Recording::Sample> path;        // every half block - not saved, folded into Profile::envelope/starts
};

struct Profile {
    Recording rec;
    std::vector<Attempt> attempts; // newest last, capped
    int totalAttempts = 0;
    int fromZeroRuns = 0;
    float bestFromZero = 0; // furthest x reached starting from the beginning (normal mode)
    float levelLength = 0;  // max x of the level, for percentages
    // Where your icon was in runs that got THROUGH a spot (key = x / 15): lowest and highest y, and how many
    // runs. A hazard added outside this band can't touch a path you've already proven you can take.
    struct Band {
        float lo = 0, hi = 0;
        int n = 0;
    };
    std::map<int, Band> envelope;
    // Known-good places to start: where a run of yours was AND then kept going (key = x / 15)
    std::map<int, Recording::Sample> starts;
    // What killed you: key = (round(x/15), round(y/15)) of the hazard, value = count
    std::map<std::pair<int, int>, int> killers;

    void addKiller(float x, float y);
    // a place you've really been and got through from (exact start position), if any within maxDist
    std::optional<Recording::Sample> knownStart(float x, float maxDist) const;
    static constexpr size_t MAX_ATTEMPTS = 120;
    static constexpr size_t MAX_CLICKS = 600;

    void addAttempt(Attempt a);
    bool empty() const { return rec.empty() && attempts.empty(); }
    std::string serialize() const;
    static Profile deserialize(std::string_view s);
};

// "You click ~30 ms late here" - compares your attempts that died at a spot with the ones that got through.
struct Insight {
    float x = 0;
    int deaths = 0;
    int passN = 0, dieN = 0;
    float deltaMs = 0; // + = you click later when you die than when you pass
    bool missedClick = false;
    bool extraClick = false;
    std::string text;
};
std::vector<Insight> timingInsights(ParsedLevel const& level, Profile const& profile, size_t maxCount);

// What you've practiced and mastered, per section.
struct SectionStat {
    int reps = 0;     // clean runs
    int deaths = 0;   // deaths while practicing
    int mastered = 0; // how many times you finished all drills of the section
    float seconds = 0;
    float startX = 0, endX = 0; // the stretch of the original level this covers
};
int sectionKey(float startX);
struct PracticeStats {
    std::map<int, SectionStat> sections;
    SectionStat const* find(float startX) const; // tolerant lookup (+-2 keys)
    // highest "mastered" count of a mastered stretch covering at least half of [x0, x1]
    int masteredIn(float x0, float x1) const;
    SectionStat& at(float startX, float endX);
    std::string serialize() const;
    static PracticeStats deserialize(std::string_view s);
};

// ---------------------------------------------------------------- analysis

struct AnalyzerConfig {
    int maxSections = 5;
    float sectionSeconds = 4.0f;
    float leadSeconds = 1.0f;
    float minGapSeconds = 1.0f;
};

struct Section {
    int rank = 0;
    float leadX = 0, startX = 0, endX = 0;
    float startTime = 0, endTime = 0;
    double score = 0;
    PlayerState state;
    float spawnY = 105;
    bool fromRecording = false;
    bool ambiguous = false;
    bool dynamic = false; // gameplay objects here are moved/toggled by triggers -> can't be cut out
    int deaths = 0;
    int mastered = 0;
    std::string reasons;
};

struct Analysis {
    std::vector<Section> sections; // by position
    std::vector<float> heat;
    float bucketSeconds = 0.5f;
    float levelSeconds = 0;
    std::string summary;
};

Analysis analyze(ParsedLevel const& level, AnalyzerConfig const& cfg, Profile const* profile, PracticeStats const* stats);

// Player state + y at an arbitrary x: from your recording when possible, otherwise estimated.
// The x moves to just after any portal between x and untilX, so you start in the right mode.
struct Entry {
    float x = 0, y = 105;
    PlayerState state;
    bool exact = false;
    bool ambiguous = false;
};
Entry entryAt(ParsedLevel const& level, float x, float untilX, Profile const* profile);

// ---------------------------------------------------------------- practice plan

enum class DrillKind : int { DeathSpot = 0, Chunk = 1, Chain = 2, Section = 3, Review = 4, FullRun = 5, RunToEnd = 6 };
char const* drillKindName(DrillKind k);

struct Drill {
    DrillKind kind = DrillKind::Section;
    int section = -1; // index into Analysis::sections (-1 = whole level)
    int part = 0, parts = 0;
    float srcLead = 0, srcStart = 0, srcEnd = 0; // in the original level
    Entry entry;
    int goal = 3;
    bool checkpoint = false; // no start position: practice checkpoint when you reach it (Runs level)
    std::string title, detail;
    float newLead = 0, newEnd = 0; // where it ended up in the generated level
};

// Chosen before you enter a practice level. The level's objects never change (so everything stays
// possible); the practice does: game speed, drill size, how many clean runs, how much help.
enum class Difficulty : int { Original = 0, Nerfed = 1, Buffed = 2 };
char const* difficultyName(Difficulty d);
float difficultyTimeScale(Difficulty d); // 1.0 / 0.8 / 1.1

struct PlanConfig {
    Difficulty difficulty = Difficulty::Original;
    int baseGoal = 3;
    bool microDrills = true;
    float chunkSeconds = 1.3f;
    float chunkStep = 1.0f;
    float chunkLead = 0.5f;
    int maxDrills = 40;
};

struct PracticePlan {
    std::vector<Drill> drills; // the new drill level
    std::vector<Drill> runs;   // the runs level (original + start positions)
    int staticSections = 0, dynamicSections = 0, lockedMicro = 0, checkpointSections = 0;
    std::string summary;
};

void applyDifficulty(Difficulty d, AnalyzerConfig& analyzer, PlanConfig& plan);

PracticePlan planPractice(ParsedLevel const& level, Analysis const& analysis, Profile const* profile,
                          PracticeStats const* stats, PlanConfig const& cfg);

// Nerfed / Buffed change the level itself. Possible by construction:
//  - Nerfed only REMOVES hazards (the ones that kill you most, ones scraping your path, dense clusters).
//  - Buffed only ADDS hazards outside the band your successful runs went through (needs your recorded runs).
struct AddedObj {
    int id = 8;
    float x = 0, y = 0;
    float rotation = 0;
};
struct Remix {
    std::vector<uint8_t> drop; // per raw object
    std::vector<AddedObj> add;
    int removed = 0, removedBlocks = 0, added = 0, lockedSections = 0;
    std::string summary;
};
Remix remixLevel(ParsedLevel const& level, Analysis const& analysis, Profile const* profile, Difficulty d);

struct GenOptions {
    bool stripExistingStartPos = true;
    bool addLabels = true;
    Remix const* remix = nullptr;
};

// A brand-new level made only of drill stations (fills in Drill::newLead/newEnd). Empty if nothing to drill.
std::string buildDrillsLevel(ParsedLevel const& level, PracticePlan& plan, GenOptions const& opt);
// The original level + a start position for every section (fills in newLead/newEnd).
std::string buildRunsLevel(ParsedLevel const& level, PracticePlan& plan, GenOptions const& opt);

std::string encodeTextObjectString(std::string text);
std::string base64Encode(std::string_view in);
std::string base64Decode(std::string_view in);

// What the in-game coach needs for one generated level.
struct CoachSession {
    enum class Role : int { Drills = 0, Runs = 1 };
    struct Item {
        float leadX = 0, endX = 0, spawnY = 105;
        PlayerState state;
        int goal = 3;
        DrillKind kind = DrillKind::Section;
        float srcStart = 0, srcEnd = 0; // stretch of the original level (practice stats)
        bool fullRun = false;
        bool checkpoint = false; // moving blocks / no known start: the coach sets a practice checkpoint when you get there
        std::string title, detail;
    };
    Role role = Role::Drills;
    Difficulty difficulty = Difficulty::Original;
    int sourceLevelID = 0;
    std::string sourceName;
    float levelLength = 0;
    std::vector<Item> items;

    static CoachSession fromDrills(std::vector<Drill> const& drills, Role role, Difficulty difficulty, int sourceID,
                                   std::string const& name, float levelLength);
    std::string serialize() const;
    static std::optional<CoachSession> deserialize(std::string_view s);
};

std::string fmtNum(double v);
std::string fmtTime(double seconds);
std::vector<std::string_view> split(std::string_view s, char sep);

} // namespace pcoach
