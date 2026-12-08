// Where is the player, in which mode, at a given x?
#include "Internal.hpp"

#include <algorithm>
#include <cmath>

namespace pcoach {
namespace detail {

double Tracker::apply(Obj const& o) {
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

Tracker trackerAt(ParsedLevel const& level, float x) {
    Tracker t;
    t.st = level.start;
    for (auto const& o : level.objects) {
        if (o.x >= x) break;
        if (isStateEvent(o.kind)) t.apply(o);
    }
    return t;
}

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

static bool overlapsGeometry(std::vector<Obj const*> const& nearby, float x, float y) {
    for (auto o : nearby) {
        if (o->kind != Kind::Solid && o->kind != Kind::Hazard) continue;
        if (std::abs(o->x - x) < 24 && std::abs(o->y - y) < 24) return true;
    }
    return false;
}

float estimateSpawnY(ParsedLevel const& level, Tracker const& tr, float x) {
    std::vector<Obj const*> nearby;
    auto it = std::lower_bound(level.objects.begin(), level.objects.end(), x - 40,
                               [](Obj const& o, float v) { return o.x < v; });
    for (; it != level.objects.end() && it->x <= x + 40; ++it) nearby.push_back(&*it);

    auto freeAbove = [&](float y) {
        for (int i = 0; i < 300 && overlapsGeometry(nearby, x, y); ++i) y += 30;
        return y;
    };
    if (isFlyingMode(tr.st.mode)) {
        // GD builds the fly area around the portal that started this mode
        float y = tr.lastModeY > 0 ? tr.lastModeY : 165.f;
        if (overlapsGeometry(nearby, x, y)) {
            for (int d = 30; d <= 150; d += 30) {
                if (!overlapsGeometry(nearby, x, y + d)) return y + d;
                if (y - d >= 105 && !overlapsGeometry(nearby, x, y - d)) return y - d;
            }
        }
        return std::max(y, 105.f);
    }
    float base = 105.f;
    if (tr.st.flipped && tr.lastGravityY > 0) base = tr.lastGravityY;
    else if (tr.lastModeY > 0 && x - tr.lastModeX < 3 * 311.58f) base = tr.lastModeY;
    return freeAbove(std::max(base, 105.f));
}

bool gameplayIsDynamic(ParsedLevel const& level, float x0, float x1) {
    if (level.targetedGroups.empty()) return false;
    auto it = std::lower_bound(level.rawByX.begin(), level.rawByX.end(), x0,
                               [&](uint32_t i, float v) { return level.raw[i].x < v; });
    for (; it != level.rawByX.end(); ++it) {
        auto const& r = level.raw[*it];
        if (r.x > x1) break;
        if (!isGameplay(r.kind)) continue;
        for (uint32_t g = 0; g < r.groupCount; ++g) {
            if (level.targetedGroups.count(level.groupPool[r.groupStart + g])) return true;
        }
    }
    return false;
}

} // namespace detail

using namespace detail;

Entry entryAt(ParsedLevel const& level, float x, float untilX, Profile const* profile) {
    Entry e;
    e.x = std::max(0.f, x);
    // A portal between here and the hard part: start just after it, so you're in the right mode.
    // (A cube spawned on the ground would otherwise run underneath a wave portal up in the air.)
    for (auto const& o : level.objects) {
        if (o.x <= e.x) continue;
        if (o.x > untilX) break;
        if (isStateEvent(o.kind) || o.kind == Kind::Teleport) e.x = o.x + 20;
    }
    // conflicting portals right here = split / fake paths
    for (size_t i = 0; i < level.objects.size(); ++i) {
        auto const& o = level.objects[i];
        if (o.x < e.x - 60) continue;
        if (o.x > e.x + 30) break;
        if (!isStateEvent(o.kind)) continue;
        for (size_t j = i + 1; j < level.objects.size() && level.objects[j].x <= o.x + 15; ++j) {
            auto const& o2 = level.objects[j];
            if (o2.kind == o.kind && o2.param != o.param) e.ambiguous = true;
        }
    }
    Tracker t = trackerAt(level, e.x);
    e.state = t.st;
    if (profile) {
        if (auto smp = profile->rec.nearestSample(e.x, 45.f)) {
            e.exact = true;
            e.state = smp->state;
            e.y = smp->y;
            e.x = smp->x;
            return e;
        }
    }
    e.y = estimateSpawnY(level, t, e.x);
    return e;
}

} // namespace pcoach
