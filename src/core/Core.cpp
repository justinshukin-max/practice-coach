#include "Internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace pcoach {

using namespace detail;

// ---------------------------------------------------------------- small helpers

std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find(sep, start);
        if (pos == std::string_view::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

bool detail::parseInt(std::string_view s, int& out) {
    if (s.empty() || s.size() > 15) return false;
    std::string tmp(s);
    char* end = nullptr;
    long v = std::strtol(tmp.c_str(), &end, 10);
    if (end == tmp.c_str()) return false;
    out = static_cast<int>(v);
    return true;
}

bool detail::parseFloat(std::string_view s, float& out) {
    if (s.empty() || s.size() > 40) return false;
    std::string tmp(s);
    char* end = nullptr;
    double v = std::strtod(tmp.c_str(), &end);
    // GD levels are at most a few hundred thousand units long; anything wild is corrupt data
    if (end == tmp.c_str() || !std::isfinite(v) || std::abs(v) > 1e7) return false;
    out = static_cast<float>(v);
    return true;
}

std::string fmtNum(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    if (s == "-0") s = "0";
    return s;
}

double unitsPerSecond(Speed s) {
    // Horizontal speed of the player in GD units per second (1 block = 30 units).
    switch (s) {
        case Speed::Slow: return 251.16;
        case Speed::Normal: return 311.58;
        case Speed::Fast: return 387.42;
        case Speed::Faster: return 468.0;
        case Speed::Fastest: return 576.0;
    }
    return 311.58;
}

char const* modeName(Mode m) {
    switch (m) {
        case Mode::Cube: return "cube";
        case Mode::Ship: return "ship";
        case Mode::Ball: return "ball";
        case Mode::Ufo: return "ufo";
        case Mode::Wave: return "wave";
        case Mode::Robot: return "robot";
        case Mode::Spider: return "spider";
        case Mode::Swing: return "swing";
    }
    return "cube";
}

char const* speedName(Speed s) {
    switch (s) {
        case Speed::Slow: return "0.5x";
        case Speed::Normal: return "1x";
        case Speed::Fast: return "2x";
        case Speed::Faster: return "3x";
        case Speed::Fastest: return "4x";
    }
    return "1x";
}

bool isFlyingMode(Mode m) {
    return m == Mode::Ship || m == Mode::Ufo || m == Mode::Wave || m == Mode::Swing;
}


std::string fmtTime(double seconds) {
    if (!(seconds >= 0)) seconds = 0;
    int s = static_cast<int>(seconds);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d:%02d", s / 60, s % 60);
    return buf;
}

std::string describeState(PlayerState const& st) {
    std::string s = modeName(st.mode);
    if (st.mini) s += " mini";
    if (st.dual) s += " dual";
    if (st.flipped) s += " upside-down";
    if (st.mirrored) s += " mirrored";
    s += std::string(" ") + speedName(st.speed);
    return s;
}

// ---------------------------------------------------------------- object table

ObjInfo classifySpecialId(int id, bool& known) {
    known = true;
    switch (id) {
        // game mode portals
        case 12: return {Kind::ModePortal, (int)Mode::Cube};
        case 13: return {Kind::ModePortal, (int)Mode::Ship};
        case 47: return {Kind::ModePortal, (int)Mode::Ball};
        case 111: return {Kind::ModePortal, (int)Mode::Ufo};
        case 660: return {Kind::ModePortal, (int)Mode::Wave};
        case 745: return {Kind::ModePortal, (int)Mode::Robot};
        case 1331: return {Kind::ModePortal, (int)Mode::Spider};
        case 1933: return {Kind::ModePortal, (int)Mode::Swing};
        // speed portals
        case 200: return {Kind::SpeedPortal, (int)Speed::Slow};
        case 201: return {Kind::SpeedPortal, (int)Speed::Normal};
        case 202: return {Kind::SpeedPortal, (int)Speed::Fast};
        case 203: return {Kind::SpeedPortal, (int)Speed::Faster};
        case 1334: return {Kind::SpeedPortal, (int)Speed::Fastest};
        // gravity / size / mirror / dual
        case 10: return {Kind::GravityPortal, 0};
        case 11: return {Kind::GravityPortal, 1};
        case 2926: return {Kind::GravityPortal, 2};
        case 99: return {Kind::SizePortal, 0};
        case 101: return {Kind::SizePortal, 1};
        case 45: return {Kind::MirrorPortal, 1};
        case 46: return {Kind::MirrorPortal, 0};
        case 286: return {Kind::DualPortal, 1};
        case 287: return {Kind::DualPortal, 0};
        case 747: return {Kind::Teleport, 0};
        // orbs (click)
        case 36: case 84: case 141: case 1022: case 1330: case 1333: case 1594:
        case 1704: case 1751: case 3004: case 3027:
            return {Kind::Orb, 0};
        // pads
        case 35: case 67: case 140: case 1332: case 3005:
            return {Kind::Pad, 0};
        case 31: return {Kind::StartPos, 0};
        case 914: return {Kind::Text, 0};
        // triggers (never copied into drill stations)
        case 22: case 23: case 24: case 25: case 26: case 27: case 28: case 29: case 30: case 32: case 33:
        case 55: case 56: case 57: case 58: case 59: case 104: case 105: case 221: case 717: case 718:
        case 743: case 744: case 899: case 900: case 901: case 915: case 1006: case 1007: case 1049:
        case 1268: case 1346: case 1347: case 1520: case 1585: case 1595: case 1611: case 1612: case 1613:
        case 1615: case 1616: case 1811: case 1812: case 1814: case 1815: case 1817: case 1818: case 1819:
        case 1912: case 1913: case 1914: case 1915: case 1916: case 1917: case 1931: case 1932: case 1934:
        case 1935: case 2015: case 2016: case 2062: case 2066: case 2067: case 2068: case 2925: case 2999:
            return {Kind::Trigger, 0};
        default: break;
    }
    // 2.2 trigger ID ranges (shaders, area/enter effects, camera, items, time, sfx, ...)
    if ((id >= 2899 && id <= 2924) || (id >= 3006 && id <= 3033) || (id >= 3600 && id <= 3699)) {
        return {Kind::Trigger, 0};
    }
    known = false;
    return {};
}

ObjInfo classifyOffline(int id) {
    bool known = false;
    auto info = classifySpecialId(id, known);
    if (known) return info;
    static const std::set<int> hazards = {
        8, 9, 39, 61, 103, 243, 244, 363, 364, 365, 366, 367, 368, 392, 446, 447, 667,
        88, 89, 98, 397, 398, 399, 678, 679, 680, 740, 741, 742, 1705, 1706, 1707, 1708, 1709, 1710,
    };
    static const std::set<int> solids = {1, 2, 3, 4, 5, 6, 7, 40, 62, 63, 64, 65, 66, 68, 69, 70, 71, 72, 74, 75, 76, 77, 78, 81, 82, 83};
    if (hazards.count(id)) return {Kind::Hazard, 0};
    if (solids.count(id)) return {Kind::Solid, 0};
    return {Kind::Deco, 0};
}

bool detail::isGameplay(Kind k) {
    switch (k) {
        case Kind::Solid: case Kind::Hazard: case Kind::Orb: case Kind::Pad:
        case Kind::ModePortal: case Kind::SpeedPortal: case Kind::GravityPortal:
        case Kind::SizePortal: case Kind::MirrorPortal: case Kind::DualPortal:
        case Kind::Teleport:
            return true;
        default:
            return false;
    }
}

bool detail::isStateEvent(Kind k) {
    return k == Kind::ModePortal || k == Kind::SpeedPortal || k == Kind::GravityPortal ||
           k == Kind::SizePortal || k == Kind::MirrorPortal || k == Kind::DualPortal;
}

// move, rotate, follow, toggle, scale, follow player Y, touch/count/collision/on-death toggles,
// advanced follow, area/enter move/rotate/scale, keyframe animation, toggle orb
bool detail::isMovementTrigger(int id) {
    switch (id) {
        case 901: case 1346: case 1347: case 1049: case 2067: case 1814: case 1595: case 1611: case 1811:
        case 1812: case 1815: case 3016: case 3006: case 3007: case 3008: case 3011: case 3012: case 3013:
        case 3017: case 3018: case 3019: case 3032: case 3033: case 3609: case 1594:
            return true;
        default:
            return false;
    }
}

bool detail::isCopyable(Kind k) {
    return isGameplay(k) || k == Kind::Deco || k == Kind::Text;
}

// ---------------------------------------------------------------- parsing

std::optional<ParsedLevel> parseLevel(std::string_view plain, Classifier const& classify, std::string* error) {
    auto fail = [&](char const* msg) -> std::optional<ParsedLevel> {
        if (error) *error = msg;
        return std::nullopt;
    };
    if (plain.empty()) return fail("The level data is empty.");

    ParsedLevel level;
    auto segments = split(plain, ';');
    size_t first = 0;
    if (!segments.empty() && !(segments[0].size() > 1 && segments[0][0] == '1' && segments[0][1] == ',')) {
        level.header = std::string(segments[0]);
        first = 1;
        auto kv = split(segments[0], ',');
        for (size_t i = 0; i + 1 < kv.size(); i += 2) {
            int v = 0;
            if (!parseInt(kv[i + 1], v)) continue;
            auto key = kv[i];
            if (key == "kA2") level.start.mode = static_cast<Mode>(std::clamp(v, 0, 7));
            else if (key == "kA4") level.start.speed = static_cast<Speed>(std::clamp(v, 0, 4));
            else if (key == "kA3") level.start.mini = v != 0;
            else if (key == "kA8") level.start.dual = v != 0;
            else if (key == "kA11") level.start.flipped = v != 0;
            else if (key == "kA63") level.start.mirrored = v != 0;
            else if (key == "kA22") level.platformer = v != 0;
            else if (key == "kA10") level.twoPlayer = v != 0;
        }
    }

    level.rawObjects.reserve(segments.size());
    level.rawIds.reserve(segments.size());
    level.raw.reserve(segments.size());
    for (size_t s = first; s < segments.size(); ++s) {
        auto seg = segments[s];
        if (seg.empty()) continue;
        level.rawObjects.emplace_back(seg);
        auto kv = split(seg, ',');
        RawObj ro;
        bool hasId = false, noTouch = false;
        int targets[2] = {0, 0}, nTargets = 0;
        ro.groupStart = static_cast<uint32_t>(level.groupPool.size());
        for (size_t i = 0; i + 1 < kv.size(); i += 2) {
            auto key = kv[i];
            auto val = kv[i + 1];
            if (key == "1") hasId = parseInt(val, ro.id);
            else if (key == "2") parseFloat(val, ro.x);
            else if (key == "3") parseFloat(val, ro.y);
            else if (key == "121") noTouch = val == "1"; // "no touch": the player passes through it
            else if (key == "57") {                     // groups "1.2.3"
                for (auto g : split(val, '.')) {
                    int gid = 0;
                    if (parseInt(g, gid) && gid > 0 && ro.groupCount < 64) {
                        level.groupPool.push_back(gid);
                        ro.groupCount++;
                    }
                }
            } else if (key == "51" || key == "71") { // target group(s) of triggers / toggle orbs
                int gid = 0;
                if (parseInt(val, gid) && gid > 0 && nTargets < 2) targets[nTargets++] = gid;
            }
        }
        // only triggers that MOVE or TOGGLE objects make a part "moving" (color, fade, pulse, camera... don't)
        if (hasId && isMovementTrigger(ro.id)) {
            for (int t = 0; t < nTargets; ++t) level.targetedGroups.insert(targets[t]);
        }
        if (!hasId) ro.id = 0;
        level.rawIds.push_back(ro.id);
        if (hasId) {
            level.maxX = std::max(level.maxX, ro.x);
            auto info = classify(ro.id);
            if (noTouch && (info.kind == Kind::Solid || info.kind == Kind::Hazard)) info.kind = Kind::Deco;
            ro.kind = info.kind;
            if (isGameplay(info.kind)) {
                level.objects.push_back(Obj{ro.id, ro.x, ro.y, info.kind, info.param,
                                            static_cast<uint32_t>(level.raw.size())});
            }
        }
        level.raw.push_back(ro);
    }
    if (level.rawObjects.empty()) return fail("The level has no objects.");
    std::stable_sort(level.objects.begin(), level.objects.end(), [](Obj const& a, Obj const& b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    level.rawByX.resize(level.raw.size());
    for (uint32_t i = 0; i < level.rawByX.size(); ++i) level.rawByX[i] = i;
    std::stable_sort(level.rawByX.begin(), level.rawByX.end(),
                     [&](uint32_t a, uint32_t b) { return level.raw[a].x < level.raw[b].x; });
    return level;
}

// ---------------------------------------------------------------- timeline

Timeline::Timeline(ParsedLevel const& level) {
    m_segs.push_back({0.0, 0.0, unitsPerSecond(level.start.speed), level.start.speed});
    for (auto const& o : level.objects) {
        if (o.kind != Kind::SpeedPortal || o.x <= 0) continue;
        auto& last = m_segs.back();
        auto sp = static_cast<Speed>(o.param);
        double t = last.t0 + (o.x - last.x0) / last.v;
        if (o.x - last.x0 < 1.0) {
            // two portals at (almost) the same x: the later one in the list wins
            last.v = unitsPerSecond(sp);
            last.speed = sp;
            continue;
        }
        if (sp == last.speed) continue;
        m_segs.push_back({o.x, t, unitsPerSecond(sp), sp});
    }
}

double Timeline::timeAt(double x) const {
    auto it = std::upper_bound(m_segs.begin(), m_segs.end(), x, [](double v, Seg const& s) { return v < s.x0; });
    auto const& seg = (it == m_segs.begin()) ? m_segs.front() : *(it - 1);
    return seg.t0 + (x - seg.x0) / seg.v;
}

double Timeline::xAt(double t) const {
    auto it = std::upper_bound(m_segs.begin(), m_segs.end(), t, [](double v, Seg const& s) { return v < s.t0; });
    auto const& seg = (it == m_segs.begin()) ? m_segs.front() : *(it - 1);
    return seg.x0 + (t - seg.t0) * seg.v;
}

Speed Timeline::speedAt(double x) const {
    auto it = std::upper_bound(m_segs.begin(), m_segs.end(), x, [](double v, Seg const& s) { return v < s.x0; });
    auto const& seg = (it == m_segs.begin()) ? m_segs.front() : *(it - 1);
    return seg.speed;
}

// ---------------------------------------------------------------- base64 / text

static char const* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64Encode(std::string_view in) {
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        uint32_t v = (uint8_t)in[i] << 16 | (uint8_t)in[i + 1] << 8 | (uint8_t)in[i + 2];
        out += B64[v >> 18 & 63];
        out += B64[v >> 12 & 63];
        out += B64[v >> 6 & 63];
        out += B64[v & 63];
    }
    if (i + 1 == in.size()) {
        uint32_t v = (uint8_t)in[i] << 16;
        out += B64[v >> 18 & 63];
        out += B64[v >> 12 & 63];
        out += "==";
    } else if (i + 2 == in.size()) {
        uint32_t v = (uint8_t)in[i] << 16 | (uint8_t)in[i + 1] << 8;
        out += B64[v >> 18 & 63];
        out += B64[v >> 12 & 63];
        out += B64[v >> 6 & 63];
        out += '=';
    }
    return out;
}

std::string base64Decode(std::string_view in) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+' || c == '-') return 62;
        if (c == '/' || c == '_') return 63;
        return -1;
    };
    std::string out;
    uint32_t acc = 0;
    int bits = 0;
    for (char c : in) {
        int v = val(c);
        if (v < 0) continue;
        acc = acc << 6 | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>(acc >> bits & 0xFF);
        }
    }
    return out;
}

std::string encodeTextObjectString(std::string text) {
    for (auto& ch : text) {
        if (static_cast<unsigned char>(ch) < 32 || static_cast<unsigned char>(ch) > 126) ch = ' ';
    }
    for (int tries = 0; tries < 12; ++tries) {
        if (text.size() % 3 == 0) {
            auto enc = base64Encode(text);
            if (enc.find_first_of("+/=") == std::string::npos) return enc;
        }
        text += ' ';
    }
    // fall back to swapping characters that produce the ambiguous symbols
    for (auto& ch : text) {
        if (ch == '?' || ch == '>' || ch == '~') ch = ' ';
    }
    while (text.size() % 3) text += ' ';
    auto enc = base64Encode(text);
    for (int round = 0; round < 3 && enc.find_first_of("+/") != std::string::npos; ++round) {
        // replace the 3-byte group that produced the symbol with spaces
        size_t pos = enc.find_first_of("+/");
        size_t group = pos / 4;
        for (size_t k = 0; k < 3; ++k) text[group * 3 + k] = ' ';
        enc = base64Encode(text);
    }
    return enc;
}

} // namespace pcoach
