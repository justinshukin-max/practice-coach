// Nerfed / Buffed: changes to the level's objects that keep it possible.
#include "Internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pcoach {

using namespace detail;

namespace {

template <class F>
void forRawNear(ParsedLevel const& level, float x0, float x1, F&& f) {
    auto it = std::lower_bound(level.rawByX.begin(), level.rawByX.end(), x0,
                               [&](uint32_t i, float v) { return level.raw[i].x < v; });
    for (; it != level.rawByX.end() && level.raw[*it].x <= x1; ++it) f(*it, level.raw[*it]);
}

// lowest / highest y of your successful runs across x +- span, only if every slice has >= minRuns runs
bool bandAt(Profile const& p, float x, int span, int minRuns, float& lo, float& hi) {
    int k = static_cast<int>(x / 15.f);
    bool any = false;
    for (int d = -span; d <= span; ++d) {
        auto it = p.envelope.find(k + d);
        if (it == p.envelope.end() || it->second.n < minRuns) return false;
        if (!any) {
            lo = it->second.lo;
            hi = it->second.hi;
            any = true;
        } else {
            lo = std::min(lo, it->second.lo);
            hi = std::max(hi, it->second.hi);
        }
    }
    return any;
}


} // namespace

// player state at x: from your own runs when known, otherwise from the portals
static PlayerState stateAtX(ParsedLevel const& level, std::vector<std::pair<float, PlayerState>> const& changes, Profile const* p, float x) {
    if (p) {
        auto it = p->starts.find(static_cast<int>(x / 15.f));
        if (it != p->starts.end()) return it->second.state;
    }
    PlayerState st = level.start;
    auto it = std::upper_bound(changes.begin(), changes.end(), x, [](float v, auto const& c) { return v < c.first; });
    if (it != changes.begin()) st = (it - 1)->second;
    return st;
}

Remix remixLevel(ParsedLevel const& level, Analysis const& analysis, Profile const* profile, Difficulty d) {
    Remix r;
    r.drop.assign(level.raw.size(), 0);
    if (d == Difficulty::Original) return r;

    std::vector<std::pair<float, PlayerState>> changes;
    {
        Tracker t;
        t.st = level.start;
        for (auto const& o : level.objects) {
            if (!isStateEvent(o.kind)) continue;
            if (t.apply(o) != 0) changes.emplace_back(o.x, t.st);
        }
    }
    bool havePath = profile && !profile->envelope.empty();

    if (d == Difficulty::Nerfed) {
        // How creators nerf: wider ship/wave gaps, fewer spikes, fewer tight timings, no traps.
        // Here: only REMOVE things, so it can't become impossible.
        int killers = 0, scrapes = 0, crowded = 0, ceilings = 0;
        // 1) every hazard that has killed you
        if (profile) {
            for (auto const& [key, count] : profile->killers) {
                float kx = key.first * 15.f, ky = key.second * 15.f;
                forRawNear(level, kx - 20, kx + 20, [&](uint32_t i, RawObj const& o) {
                    if (o.kind == Kind::Hazard && !r.drop[i] && std::abs(o.y - ky) <= 20) {
                        r.drop[i] = 1;
                        killers++;
                    }
                });
            }
        }
        if (havePath) {
            for (uint32_t i = 0; i < level.raw.size(); ++i) {
                auto const& o = level.raw[i];
                if (r.drop[i] || (o.kind != Kind::Hazard && o.kind != Kind::Solid)) continue;
                float lo, hi;
                if (o.kind == Kind::Hazard) {
                    // 2) hazards next to (or that you jump over on) the path your runs take
                    if (bandAt(*profile, o.x, 2, 1, lo, hi) && o.y >= lo - 40 && o.y <= hi + 40) {
                        r.drop[i] = 1;
                        scrapes++;
                    }
                    continue;
                }
                // 3) wider gaps: blocks hanging over your path (and wave floors). Never floors you stand on.
                if (!bandAt(*profile, o.x, 1, 2, lo, hi)) continue;
                auto st = stateAtX(level, changes, profile, o.x);
                if (st.mode == Mode::Ball || st.mode == Mode::Spider || st.dual) continue; // they use ceilings
                bool over = st.flipped ? (o.y < lo - 20 && o.y > lo - 150) : (o.y > hi + 20 && o.y < hi + 150);
                bool under = st.flipped ? (o.y > hi + 20 && o.y < hi + 150) : (o.y < lo - 20 && o.y > lo - 150);
                if (over || (st.mode == Mode::Wave && under)) {
                    r.drop[i] = 1;
                    ceilings++;
                }
            }
        }
        // 4) half of the spikes in crowded spots of the hard parts
        for (auto const& sec : analysis.sections) {
            std::vector<uint32_t> hz;
            forRawNear(level, sec.leadX, sec.endX, [&](uint32_t i, RawObj const& o) {
                if (o.kind == Kind::Hazard && !r.drop[i]) hz.push_back(i);
            });
            int n = 0;
            for (uint32_t i : hz) {
                auto const& o = level.raw[i];
                bool crowdedHere = false;
                for (uint32_t j : hz)
                    if (j != i && std::abs(level.raw[j].x - o.x) <= 31 && std::abs(level.raw[j].y - o.y) <= 31) {
                        crowdedHere = true;
                        break;
                    }
                if (crowdedHere && (++n % 2 == 0)) {
                    r.drop[i] = 1;
                    crowded++;
                }
            }
        }
        r.removed = killers + scrapes + crowded;
        r.removedBlocks = ceilings;
        char buf[260];
        std::snprintf(buf, sizeof(buf),
                      "NERFED: removed %d hazards (%d that killed you, %d along your path, %d from crowded spots) and %d blocks "
                      "over your path.%s",
                      r.removed, killers, scrapes, crowded, ceilings,
                      havePath ? "" : " Play the real level so it can open up the path you take.");
        r.summary = buf;
        return r;
    }

    // Buffed - how creators buff: tighter ship/wave gaps, extra spikes. Here: spikes tight around the band
    // your successful runs went through, never inside it, so your proven path stays possible.
    constexpr float MARGIN = 45.f; // center distance: half your icon + half a spike + sampling slack
    if (havePath) {
        for (float x = 30; x < level.maxX && r.add.size() < 1500; x += 30) {
            float lo, hi;
            if (!bandAt(*profile, x, 2, 2, lo, hi)) continue;
            auto st = stateAtX(level, changes, profile, x);
            if (st.dual) continue; // the second icon's path isn't known
            struct Cand {
                float y, rot;
            };
            Cand cands[2] = {{hi + MARGIN, 180.f}, {lo - MARGIN, 0.f}};
            for (auto const& c : cands) {
                if (c.y < 105 || c.y > 3000) continue; // in the ground / silly high
                bool free = true;
                forRawNear(level, x - 35, x + 35, [&](uint32_t, RawObj const& o) {
                    if (isGameplay(o.kind) && std::abs(o.y - c.y) < 35) free = false;
                });
                if (!free) continue;
                r.add.push_back(AddedObj{8, x, c.y, c.rot});
            }
        }
    }
    r.added = static_cast<int>(r.add.size());
    char buf[260];
    if (r.added == 0) {
        std::snprintf(buf, sizeof(buf), "BUFFED: play the real level a few times first - spikes only go where your successful runs "
                                        "prove it stays possible.");
    } else {
        std::snprintf(buf, sizeof(buf), "BUFFED: added %d spikes tight around the path your successful runs take.", r.added);
    }
    r.summary = buf;
    return r;
}

std::string addedObjectString(AddedObj const& a, float dx) {
    std::string s = "1," + std::to_string(a.id) + ",2," + fmtNum(a.x + dx) + ",3," + fmtNum(a.y);
    if (a.rotation != 0) s += ",6," + fmtNum(a.rotation);
    return s;
}

} // namespace pcoach
