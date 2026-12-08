#include "Core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <set>
#include <unordered_map>

namespace pcoach {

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

static bool parseInt(std::string_view s, int& out) {
    if (s.empty() || s.size() > 15) return false;
    std::string tmp(s);
    char* end = nullptr;
    long v = std::strtol(tmp.c_str(), &end, 10);
    if (end == tmp.c_str()) return false;
    out = static_cast<int>(v);
    return true;
}

static bool parseFloat(std::string_view s, float& out) {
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
        // pads (no click, but timing / position matters)
        case 35: case 67: case 140: case 1332: case 3005:
            return {Kind::Pad, 0};
        case 31: return {Kind::StartPos, 0};
        case 914: return {Kind::Text, 0};
        default: break;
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

static bool isGameplay(Kind k) {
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

static bool isStateEvent(Kind k) {
    return k == Kind::ModePortal || k == Kind::SpeedPortal || k == Kind::GravityPortal ||
           k == Kind::SizePortal || k == Kind::MirrorPortal || k == Kind::DualPortal;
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
    // The first segment is the level settings ("kS38,...,kA2,0,...") unless it is an object ("1,...").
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
    for (size_t s = first; s < segments.size(); ++s) {
        auto seg = segments[s];
        if (seg.empty()) continue;
        level.rawObjects.emplace_back(seg);
        auto kv = split(seg, ',');
        int id = 0;
        float x = 0, y = 0;
        bool hasId = false, noTouch = false;
        for (size_t i = 0; i + 1 < kv.size(); i += 2) {
            auto key = kv[i];
            if (key == "1") hasId = parseInt(kv[i + 1], id);
            else if (key == "2") parseFloat(kv[i + 1], x);
            else if (key == "3") parseFloat(kv[i + 1], y);
            else if (key == "121") noTouch = kv[i + 1] == "1"; // "no touch": the player passes through it
        }
        level.rawIds.push_back(hasId ? id : 0);
        if (!hasId) continue;
        level.maxX = std::max(level.maxX, x);
        auto info = classify(id);
        if (noTouch && (info.kind == Kind::Solid || info.kind == Kind::Hazard)) continue;
        if (isGameplay(info.kind)) {
            level.objects.push_back(Obj{id, x, y, info.kind, info.param});
        }
    }
    if (level.rawObjects.empty()) return fail("The level has no objects.");
    std::stable_sort(level.objects.begin(), level.objects.end(), [](Obj const& a, Obj const& b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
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

// ---------------------------------------------------------------- state tracking

namespace {
struct Tracker {
    PlayerState st;
    float lastModeY = -1, lastModeX = -1;
    float lastGravityY = -1, lastGravityX = -1;

    // returns how much this event changed (0 = nothing changed)
    double apply(Obj const& o) {
        switch (o.kind) {
            case Kind::ModePortal: {
                auto m = static_cast<Mode>(o.param);
                lastModeY = o.y;
                lastModeX = o.x;
                if (m == st.mode) return 0;
                st.mode = m;
                return 1.5;
            }
            case Kind::SpeedPortal: {
                auto s = static_cast<Speed>(o.param);
                if (s == st.speed) return 0;
                st.speed = s;
                return 0.8;
            }
            case Kind::GravityPortal: {
                lastGravityY = o.y;
                lastGravityX = o.x;
                bool f = o.param == 2 ? !st.flipped : o.param == 1;
                if (f == st.flipped) return 0;
                st.flipped = f;
                return 1.0;
            }
            case Kind::SizePortal: {
                bool m = o.param == 1;
                if (m == st.mini) return 0;
                st.mini = m;
                return 0.6;
            }
            case Kind::MirrorPortal: {
                bool m = o.param == 1;
                if (m == st.mirrored) return 0;
                st.mirrored = m;
                return 1.2;
            }
            case Kind::DualPortal: {
                bool d = o.param == 1;
                if (d == st.dual) return 0;
                st.dual = d;
                return 1.5;
            }
            default:
                return 0;
        }
    }
};

double modeFactor(PlayerState const& st) {
    double f = 1.0;
    switch (st.mode) {
        case Mode::Cube: f = 1.0; break;
        case Mode::Ship: f = 1.25; break;
        case Mode::Ball: f = 1.15; break;
        case Mode::Ufo: f = 1.2; break;
        case Mode::Wave: f = 1.5; break;
        case Mode::Robot: f = 1.15; break;
        case Mode::Spider: f = 1.25; break;
        case Mode::Swing: f = 1.35; break;
    }
    if (st.mini && (st.mode == Mode::Wave || st.mode == Mode::Ship || st.mode == Mode::Swing)) f *= 1.15;
    if (st.dual) f *= 1.3;
    if (st.mirrored) f *= 1.1;
    return f;
}

Tracker trackerAt(ParsedLevel const& level, float x) {
    Tracker t;
    t.st = level.start;
    for (auto const& o : level.objects) {
        if (o.x >= x) break;
        if (isStateEvent(o.kind)) t.apply(o);
    }
    return t;
}

bool overlapsGeometry(std::vector<Obj const*> const& nearby, float x, float y) {
    for (auto o : nearby) {
        if (o->kind != Kind::Solid && o->kind != Kind::Hazard) continue;
        if (std::abs(o->x - x) < 24 && std::abs(o->y - y) < 24) return true;
    }
    return false;
}

// Best guess of where the player is when no recording exists.
float estimateSpawnY(ParsedLevel const& level, Tracker const& tr, float x) {
    std::vector<Obj const*> nearby;
    for (auto const& o : level.objects) {
        if (o.x < x - 40) continue;
        if (o.x > x + 40) break;
        nearby.push_back(&o);
    }
    auto freeAbove = [&](float y) {
        for (int i = 0; i < 300 && overlapsGeometry(nearby, x, y); ++i) y += 30;
        return y;
    };
    if (isFlyingMode(tr.st.mode)) {
        // GD builds the fly area around the portal that started this mode
        float y = tr.lastModeY > 0 ? tr.lastModeY : 165.f;
        if (overlapsGeometry(nearby, x, y)) {
            // try nearby free spots, closest first
            for (int d = 30; d <= 150; d += 30) {
                if (!overlapsGeometry(nearby, x, y + d)) return y + d;
                if (y - d >= 105 && !overlapsGeometry(nearby, x, y - d)) return y - d;
            }
        }
        return std::max(y, 105.f);
    }
    // ground modes: if this mode (or gravity) started recently, the player is near that portal's height
    float base = 105.f;
    if (tr.st.flipped && tr.lastGravityY > 0) base = tr.lastGravityY;
    else if (tr.lastModeY > 0 && x - tr.lastModeX < 3 * 311.58f) base = tr.lastModeY;
    return freeAbove(std::max(base, 105.f));
}

std::string describe(PlayerState const& st) {
    std::string s = modeName(st.mode);
    if (st.mini) s += " mini";
    if (st.dual) s += " dual";
    if (st.flipped) s += " upside-down";
    if (st.mirrored) s += " mirrored";
    s += std::string(" ") + speedName(st.speed);
    return s;
}
} // namespace

// ---------------------------------------------------------------- recording

void Recording::addDeath(float x) {
    if (x < 0) return;
    deaths[static_cast<int>(x / 30.f)]++;
}

void Recording::addSample(float x, float y, PlayerState const& st) {
    if (x < 0) return;
    path[static_cast<int>(x / 15.f)] = Sample{x, y, st};
}

std::optional<Recording::Sample> Recording::nearestSample(float x, float maxDist) const {
    if (path.empty()) return std::nullopt;
    int key = static_cast<int>(x / 15.f);
    std::optional<Sample> best;
    float bestD = maxDist;
    for (int k = key - 4; k <= key + 4; ++k) {
        auto it = path.find(k);
        if (it == path.end()) continue;
        float d = std::abs(it->second.x - x);
        if (d <= bestD) {
            bestD = d;
            best = it->second;
        }
    }
    return best;
}

int Recording::deathsBetween(float x0, float x1) const {
    int total = 0;
    for (auto it = deaths.lower_bound(static_cast<int>(x0 / 30.f)); it != deaths.end() && it->first * 30.f < x1; ++it) {
        total += it->second;
    }
    return total;
}

std::string Recording::serialize() const {
    std::string s = "v1|" + std::to_string(attempts) + "|";
    bool firstItem = true;
    for (auto& [k, c] : deaths) {
        if (!firstItem) s += ',';
        firstItem = false;
        s += std::to_string(k) + ":" + std::to_string(c);
    }
    s += "|";
    firstItem = true;
    for (auto& [k, p] : path) {
        if (!firstItem) s += ',';
        firstItem = false;
        int flags = (p.state.mini ? 1 : 0) | (p.state.flipped ? 2 : 0) | (p.state.mirrored ? 4 : 0) | (p.state.dual ? 8 : 0);
        s += std::to_string(k) + ":" + fmtNum(p.x) + ":" + fmtNum(p.y) + ":" + std::to_string((int)p.state.mode) + ":" +
             std::to_string((int)p.state.speed) + ":" + std::to_string(flags);
    }
    return s;
}

Recording Recording::deserialize(std::string_view s) {
    Recording r;
    auto parts = split(s, '|');
    if (parts.size() < 4 || parts[0] != "v1") return r;
    parseInt(parts[1], r.attempts);
    if (!parts[2].empty()) {
        for (auto item : split(parts[2], ',')) {
            auto kv = split(item, ':');
            int k = 0, c = 0;
            if (kv.size() == 2 && parseInt(kv[0], k) && parseInt(kv[1], c)) r.deaths[k] = c;
        }
    }
    if (!parts[3].empty()) {
        for (auto item : split(parts[3], ',')) {
            auto f = split(item, ':');
            if (f.size() != 6) continue;
            int k = 0, mode = 0, speed = 0, flags = 0;
            Sample smp;
            if (!parseInt(f[0], k) || !parseFloat(f[1], smp.x) || !parseFloat(f[2], smp.y) || !parseInt(f[3], mode) ||
                !parseInt(f[4], speed) || !parseInt(f[5], flags))
                continue;
            smp.state.mode = static_cast<Mode>(std::clamp(mode, 0, 7));
            smp.state.speed = static_cast<Speed>(std::clamp(speed, 0, 4));
            smp.state.mini = flags & 1;
            smp.state.flipped = flags & 2;
            smp.state.mirrored = flags & 4;
            smp.state.dual = flags & 8;
            r.path[k] = smp;
        }
    }
    return r;
}

// ---------------------------------------------------------------- analysis

Analysis analyze(ParsedLevel const& level, AnalyzerConfig const& cfg, Recording const* rec) {
    Analysis out;
    Timeline tl(level);
    float const b = out.bucketSeconds;
    float endX = level.maxX + 60.f;
    out.levelSeconds = static_cast<float>(tl.timeAt(endX));
    if (!std::isfinite(out.levelSeconds) || out.levelSeconds < 0) out.levelSeconds = 0;
    // cap at 3 hours of level, far beyond anything real, so corrupt data can't explode memory
    out.levelSeconds = std::min(out.levelSeconds, 3.f * 3600.f);
    size_t n = std::max<size_t>(1, static_cast<size_t>(std::ceil(out.levelSeconds / b)));

    std::vector<double> orbs(n, 0), pads(n, 0), hazards(n, 0), solids(n, 0), changes(n, 0), factor(n, 1.0), deaths(n, 0);
    auto bucketOf = [&](double x) {
        double t = tl.timeAt(x);
        if (t < 0) t = 0;
        return std::min(n - 1, static_cast<size_t>(t / b));
    };

    Tracker tr;
    tr.st = level.start;
    for (auto const& o : level.objects) {
        size_t i = bucketOf(o.x);
        switch (o.kind) {
            case Kind::Orb: orbs[i] += 1; break;
            case Kind::Pad: pads[i] += 1; break;
            case Kind::Hazard: hazards[i] += 1; break;
            case Kind::Solid: solids[i] += 1; break;
            case Kind::Teleport: changes[i] += 0.8; break;
            default:
                if (isStateEvent(o.kind)) changes[i] += tr.apply(o);
                break;
        }
    }
    // state (game mode etc.) at the start of every bucket
    {
        Tracker t2;
        t2.st = level.start;
        size_t oi = 0;
        for (size_t i = 0; i < n; ++i) {
            double x = tl.xAt(i * b);
            while (oi < level.objects.size() && level.objects[oi].x < x) {
                if (isStateEvent(level.objects[oi].kind)) t2.apply(level.objects[oi]);
                ++oi;
            }
            factor[i] = modeFactor(t2.st);
        }
    }
    if (rec) {
        for (auto& [k, c] : rec->deaths) {
            size_t i = bucketOf(k * 30.0 + 15.0);
            deaths[i] += c;
        }
    }

    out.heat.resize(n);
    for (size_t i = 0; i < n; ++i) {
        double raw = orbs[i] * 1.0 + pads[i] * 0.5 + changes[i] + 0.12 * std::min(hazards[i], 25.0) +
                     0.04 * std::min(solids[i], 40.0);
        out.heat[i] = static_cast<float>(raw * factor[i] / b);
    }

    // sliding windows: mean "how much happens" + a big bonus where YOU actually die
    size_t W = std::max<size_t>(1, static_cast<size_t>(std::lround(cfg.sectionSeconds / b)));
    W = std::min(W, n);
    size_t gap = static_cast<size_t>(std::lround(cfg.minGapSeconds / b));
    std::vector<double> win(n - W + 1, 0), winDeaths(n - W + 1, 0);
    {
        double acc = 0;
        for (size_t i = 0; i < W; ++i) acc += out.heat[i];
        win[0] = acc / W;
        for (size_t i = 1; i + W <= n; ++i) {
            acc += out.heat[i + W - 1] - out.heat[i - 1];
            win[i] = acc / W;
        }
        // deaths count fully in the middle of a window and half at its edges, so the section
        // ends up centred on the spot where you die instead of ending right after it
        for (size_t i = 0; i + W <= n; ++i) {
            double d = 0, half = W / 2.0;
            for (size_t k = 0; k < W; ++k) {
                if (deaths[i + k] == 0) continue;
                double dist = std::abs((k + 0.5) - half) / half; // 0 centre .. 1 edge
                d += deaths[i + k] * (1.0 - 0.5 * dist);
            }
            winDeaths[i] = d;
        }
        double maxWinDeaths = *std::max_element(winDeaths.begin(), winDeaths.end());
        double maxWin = *std::max_element(win.begin(), win.end());
        if (maxWinDeaths > 0) {
            // the window where you die the most gets a bonus 1.5x the hardest analysed window
            double bonus = 1.5 * std::max(maxWin, 1.0);
            for (size_t i = 0; i < win.size(); ++i) win[i] += bonus * winDeaths[i] / maxWinDeaths;
        }
    }
    std::vector<size_t> order(win.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t c) { return win[a] > win[c]; });

    std::vector<size_t> picked;
    double best = win.empty() ? 0 : win[order[0]];
    for (size_t idx : order) {
        if ((int)picked.size() >= cfg.maxSections) break;
        if (win[idx] <= 0 || win[idx] < best * 0.2) break;
        bool clash = false;
        for (size_t p : picked) {
            size_t d = idx > p ? idx - p : p - idx;
            if (d < W + gap) {
                clash = true;
                break;
            }
        }
        if (!clash) picked.push_back(idx);
    }

    int rank = 0;
    for (size_t idx : picked) {
        Section sec;
        sec.rank = ++rank;
        sec.score = win[idx];
        sec.startTime = static_cast<float>(idx * b);
        sec.endTime = static_cast<float>(std::min<double>((idx + W) * b, out.levelSeconds));
        float leadT = std::max(0.f, sec.startTime - cfg.leadSeconds);
        sec.startX = static_cast<float>(tl.xAt(sec.startTime));
        sec.endX = static_cast<float>(std::min<double>(tl.xAt(sec.endTime), endX));
        sec.leadX = static_cast<float>(tl.xAt(leadT));
        if (sec.leadX < 0) sec.leadX = 0;
        // If a portal sits between the start position and the hard part, put the start position just
        // after it. Otherwise e.g. a cube spawned on the ground could run underneath a wave portal
        // that is up in the air and never enter the wave part at all.
        for (auto const& o : level.objects) {
            if (o.x <= sec.leadX) continue;
            if (o.x > sec.startX + 60) break;
            if (isStateEvent(o.kind) || o.kind == Kind::Teleport) sec.leadX = o.x + 20;
        }

        Tracker t = trackerAt(level, sec.leadX);
        sec.state = t.st;
        // conflicting portals right around the start = split or fake paths, state is a guess
        for (auto const& o : level.objects) {
            if (o.x < sec.leadX - 60) continue;
            if (o.x > sec.leadX + 30) break;
            if (!isStateEvent(o.kind)) continue;
            for (auto const& o2 : level.objects) {
                if (o2.x > o.x + 15) break;
                if (&o2 != &o && o2.kind == o.kind && o2.param != o.param && std::abs(o2.x - o.x) < 15) sec.ambiguous = true;
            }
        }
        std::optional<Recording::Sample> smp;
        if (rec) smp = rec->nearestSample(sec.leadX, 45.f);
        if (smp) {
            sec.fromRecording = true;
            sec.state = smp->state;
            sec.spawnY = smp->y;
            sec.leadX = smp->x;
        } else {
            sec.spawnY = estimateSpawnY(level, t, sec.leadX);
        }
        if (rec) sec.deaths = rec->deathsBetween(sec.startX, sec.endX);

        // why is it hard?
        double o = 0, p = 0, c = 0;
        size_t i0 = idx, i1 = std::min(n, idx + W);
        for (size_t i = i0; i < i1; ++i) {
            o += orbs[i];
            p += pads[i];
            c += changes[i] > 0 ? 1 : 0;
        }
        std::string r = describe(sec.state);
        auto add = [&](double v, char const* what) {
            if (v >= 1) r += ", " + std::to_string((int)std::lround(v)) + " " + what;
        };
        add(o, "orbs");
        add(p, "pads");
        add(c, "portal changes");
        if (sec.deaths > 0) r += ", you died here " + std::to_string(sec.deaths) + "x";
        sec.reasons = r;
        out.sections.push_back(std::move(sec));
    }
    std::sort(out.sections.begin(), out.sections.end(), [](Section const& a, Section const& c) { return a.startX < c.startX; });

    char buf[160];
    std::snprintf(buf, sizeof(buf), "%d sections picked from a %.0f second level%s.", (int)out.sections.size(),
                  out.levelSeconds, (rec && !rec->empty()) ? " (using your recorded attempts)" : "");
    out.summary = buf;
    return out;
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

// ---------------------------------------------------------------- generation

static std::string startPosString(Section const& s) {
    std::string out = "1,31,2," + fmtNum(s.leadX) + ",3," + fmtNum(s.spawnY);
    out += ",kA2," + std::to_string((int)s.state.mode);
    out += ",kA3," + std::to_string(s.state.mini ? 1 : 0);
    out += ",kA4," + std::to_string((int)s.state.speed);
    out += ",kA8," + std::to_string(s.state.dual ? 1 : 0);
    out += ",kA11," + std::to_string(s.state.flipped ? 1 : 0);
    out += ",kA63," + std::to_string(s.state.mirrored ? 1 : 0);
    // disabled, so playing the level normally still starts at the beginning.
    // The coach picks the start position for you.
    out += ",kA21,1";
    return out;
}

static std::string textString(float x, float y, std::string const& text, float scale) {
    return "1,914,2," + fmtNum(x) + ",3," + fmtNum(y) + ",32," + fmtNum(scale) + ",31," + encodeTextObjectString(text);
}

std::string buildPracticeLevelString(ParsedLevel const& level, Analysis const& analysis, GenOptions const& opt) {
    std::string out;
    size_t total = level.header.size() + 64;
    for (auto& r : level.rawObjects) total += r.size() + 1;
    out.reserve(total + analysis.sections.size() * 400);

    out += level.header;
    out += ';';
    for (size_t i = 0; i < level.rawObjects.size(); ++i) {
        if (opt.stripExistingStartPos && level.rawIds[i] == 31) continue;
        out += level.rawObjects[i];
        out += ';';
    }
    size_t number = 0;
    for (auto const& s : analysis.sections) {
        ++number;
        out += startPosString(s);
        out += ';';
        if (!opt.addLabels) continue;
        float labelY = s.spawnY + 150;
        out += textString(s.leadX, labelY, "SECTION " + std::to_string(number) + " - HARDEST #" + std::to_string(s.rank), 0.6f);
        out += ';';
        out += textString(s.leadX, labelY - 30, s.reasons, 0.35f);
        out += ';';
        out += textString(s.endX, labelY, "END " + std::to_string(number), 0.5f);
        out += ';';
    }
    return out;
}

// ---------------------------------------------------------------- coach session

std::string CoachSession::serialize() const {
    std::string s = "v1|" + std::to_string(sourceLevelID) + "|" + base64Encode(sourceName) + "|";
    bool first = true;
    for (auto const& e : sections) {
        if (!first) s += ';';
        first = false;
        int flags = (e.state.mini ? 1 : 0) | (e.state.flipped ? 2 : 0) | (e.state.mirrored ? 4 : 0) | (e.state.dual ? 8 : 0);
        s += fmtNum(e.leadX) + "," + fmtNum(e.endX) + "," + fmtNum(e.spawnY) + "," + std::to_string(e.rank) + "," +
             base64Encode(e.reasons) + "," + std::to_string((int)e.state.mode) + "," + std::to_string((int)e.state.speed) + "," +
             std::to_string(flags);
    }
    return s;
}

std::optional<CoachSession> CoachSession::deserialize(std::string_view s) {
    auto parts = split(s, '|');
    if (parts.size() != 4 || parts[0] != "v1") return std::nullopt;
    CoachSession cs;
    if (!parseInt(parts[1], cs.sourceLevelID)) return std::nullopt;
    cs.sourceName = base64Decode(parts[2]);
    if (!parts[3].empty()) {
        for (auto item : split(parts[3], ';')) {
            auto f = split(item, ',');
            if (f.size() != 8) continue;
            Entry e{};
            int mode = 0, speed = 0, flags = 0;
            if (!parseFloat(f[0], e.leadX) || !parseFloat(f[1], e.endX) || !parseFloat(f[2], e.spawnY) || !parseInt(f[3], e.rank) ||
                !parseInt(f[5], mode) || !parseInt(f[6], speed) || !parseInt(f[7], flags))
                continue;
            e.reasons = base64Decode(f[4]);
            e.state.mode = static_cast<Mode>(std::clamp(mode, 0, 7));
            e.state.speed = static_cast<Speed>(std::clamp(speed, 0, 4));
            e.state.mini = flags & 1;
            e.state.flipped = flags & 2;
            e.state.mirrored = flags & 4;
            e.state.dual = flags & 8;
            cs.sections.push_back(std::move(e));
        }
    }
    if (cs.sections.empty()) return std::nullopt;
    return cs;
}

} // namespace pcoach
