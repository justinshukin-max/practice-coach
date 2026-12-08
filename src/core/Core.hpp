// Practice Coach - core logic (no Geode / GD dependencies, so it can be unit tested on any PC).
//
// Pipeline:
//   plain level string  --parseLevel-->  ParsedLevel
//   ParsedLevel (+ optional Recording of your own attempts) --analyze--> Analysis (hard sections)
//   ParsedLevel + Analysis --buildPracticeLevelString--> new level string with start positions + labels
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pcoach {

// Same numbering GD uses for start positions (LevelSettingsObject kA2 / kA4).
enum class Mode : int { Cube = 0, Ship = 1, Ball = 2, Ufo = 3, Wave = 4, Robot = 5, Spider = 6, Swing = 7 };
enum class Speed : int { Normal = 0, Slow = 1, Fast = 2, Faster = 3, Fastest = 4 };

enum class Kind : uint8_t {
    Other,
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

// id -> what the object does in gameplay.
using Classifier = std::function<ObjInfo(int id)>;

// Table of IDs whose exact meaning matters (portals with their target mode/speed, orbs, pads,
// start positions, text). Sets `known` to false for anything else.
ObjInfo classifySpecialId(int id, bool& known);
// Special table + a small table of common spikes/saws/blocks; unknown IDs count as decoration.
// Used by the offline tests. In game the mod asks GD itself what type each object is instead.
ObjInfo classifyOffline(int id);

struct PlayerState {
    Mode mode = Mode::Cube;
    Speed speed = Speed::Normal;
    bool mini = false;
    bool flipped = false;  // upside-down gravity
    bool mirrored = false; // mirror portal
    bool dual = false;
};

double unitsPerSecond(Speed s);
char const* modeName(Mode m);
char const* speedName(Speed s);
bool isFlyingMode(Mode m);

struct Obj {
    int id = 0;
    float x = 0, y = 0;
    Kind kind = Kind::Other;
    int param = 0;
};

struct ParsedLevel {
    std::string header;                  // level settings segment (kS38,...,kA2,...)
    std::vector<std::string> rawObjects; // every object string exactly as in the original
    std::vector<int> rawIds;             // object id per raw object (0 if unparsable)
    std::vector<Obj> objects;            // gameplay-relevant objects only, sorted by x
    PlayerState start;
    bool platformer = false;
    bool twoPlayer = false;
    float maxX = 0;
};

// `plain` is the *decompressed* level string. Returns nullopt + error text on failure.
std::optional<ParsedLevel> parseLevel(std::string_view plain, Classifier const& classify, std::string* error);

// Converts between x position and seconds, following speed portals in order.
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

// What we know about where/how you play the level (recorded by the mod while you play).
struct Recording {
    struct Sample {
        float x = 0, y = 0;
        PlayerState state;
    };
    std::map<int, int> deaths;      // key = x / 30 (one block), value = death count
    std::map<int, Sample> path;     // key = x / 15 (half block), value = latest alive sample
    int attempts = 0;

    bool empty() const { return deaths.empty() && path.empty(); }
    std::string serialize() const;
    static Recording deserialize(std::string_view s);
    void addDeath(float x);
    void addSample(float x, float y, PlayerState const& st);
    std::optional<Sample> nearestSample(float x, float maxDist) const;
    int deathsBetween(float x0, float x1) const;
};

struct AnalyzerConfig {
    int maxSections = 5;
    float sectionSeconds = 4.0f; // length of each practice section
    float leadSeconds = 1.0f;    // start position this long before the hard part begins
    float minGapSeconds = 1.0f;  // minimum gap between two sections
};

struct Section {
    int rank = 0;            // 1 = hardest
    float leadX = 0;         // where the start position goes
    float startX = 0;        // where the hard part begins
    float endX = 0;          // where the section ends (coach loops back here)
    float startTime = 0;     // seconds from level start
    float endTime = 0;
    double score = 0;        // difficulty score (higher = harder)
    PlayerState state;       // player state at the start position
    float spawnY = 105;      // y of the start position
    bool fromRecording = false; // state + y taken from your own recorded run (exact) instead of estimated
    bool ambiguous = false;  // conflicting portals near the start (fake / split paths)
    int deaths = 0;          // your recorded deaths inside this section
    std::string reasons;     // short human readable "why is this hard"
};

struct Analysis {
    std::vector<Section> sections; // sorted by position in the level
    std::vector<float> heat;       // difficulty per bucket
    float bucketSeconds = 0.5f;
    float levelSeconds = 0;
    std::string summary;
};

Analysis analyze(ParsedLevel const& level, AnalyzerConfig const& cfg, Recording const* rec);

struct GenOptions {
    bool stripExistingStartPos = true;
    bool addLabels = true;
};

// Full original level + one (disabled) start position per section + text labels.
std::string buildPracticeLevelString(ParsedLevel const& level, Analysis const& analysis, GenOptions const& opt);

// Text objects store their text as base64. GD uses the URL-safe alphabet; this pads the text with
// spaces so the encoding contains no '+', '/', '-', '_' or '=' and therefore reads the same either way.
std::string encodeTextObjectString(std::string text);
std::string base64Encode(std::string_view in);
std::string base64Decode(std::string_view in); // accepts standard and URL-safe alphabets

// Everything the in-game coach needs to know about a generated practice level.
struct CoachSession {
    int sourceLevelID = 0;
    std::string sourceName;
    struct Entry {
        float leadX, endX, spawnY;
        int rank;
        std::string reasons;
        PlayerState state; // lets the coach rebuild the start position if the level's one is missing
    };
    std::vector<Entry> sections;
    std::string serialize() const;
    static std::optional<CoachSession> deserialize(std::string_view s);
};

std::string fmtNum(double v);
std::vector<std::string_view> split(std::string_view s, char sep);

} // namespace pcoach
