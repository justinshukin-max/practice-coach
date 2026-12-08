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

bool blocksSpace(Kind k) {
    return isGameplay(k);
}

} // namespace

Remix remixLevel(ParsedLevel const& level, Analysis const& analysis, Profile const* profile, Difficulty d) {
    Remix r;
    r.drop.assign(level.raw.size(), 0);
    if (d == Difficulty::Original) return r;

    if (d == Difficulty::Nerfed) {
        int killers = 0, scrapes = 0, crowded = 0;
        // 1) the hazards that kill you the most
        if (profile) {
            for (auto const& [key, count] : profile->killers) {
                if (count < 2) continue;
                float kx = key.first * 15.f, ky = key.second * 15.f;
                forRawNear(level, kx - 20, kx + 20, [&](uint32_t i, RawObj const& o) {
                    if (o.kind == Kind::Hazard && !r.drop[i] && std::abs(o.y - ky) <= 20) {
                        r.drop[i] = 1;
                        killers++;
                    }
                });
            }
        }
        // 2) hazards right next to the path your successful runs take (the ones you barely dodge)
        //    (only in the hard parts, so the rest of the level still feels like the level)
        if (profile && !profile->envelope.empty()) {
            for (auto const& sec : analysis.sections) {
                forRawNear(level, sec.leadX, sec.endX, [&](uint32_t i, RawObj const& o) {
                    if (o.kind != Kind::Hazard || r.drop[i]) return;
                    float lo, hi;
                    if (!bandAt(*profile, o.x, 2, 1, lo, hi)) return;
                    if (o.y >= lo - 35 && o.y <= hi + 35) {
                        r.drop[i] = 1;
                        scrapes++;
                    }
                });
            }
        }
        // 3) thin out crowded hazards in the hard parts (every third one that has a neighbour)
        for (auto const& sec : analysis.sections) {
            std::vector<uint32_t> hz;
            forRawNear(level, sec.leadX, sec.endX, [&](uint32_t i, RawObj const& o) {
                if (o.kind == Kind::Hazard && !r.drop[i]) hz.push_back(i);
            });
            int n = 0;
            for (uint32_t i : hz) {
                auto const& o = level.raw[i];
                bool crowdedHere = false;
                for (uint32_t j : hz) {
                    if (j != i && std::abs(level.raw[j].x - o.x) <= 31 && std::abs(level.raw[j].y - o.y) <= 31) {
                        crowdedHere = true;
                        break;
                    }
                }
                if (crowdedHere && (++n % 3 == 0)) {
                    r.drop[i] = 1;
                    crowded++;
                }
            }
        }
        r.removed = killers + scrapes + crowded;
        char buf[200];
        std::snprintf(buf, sizeof(buf), "Nerfed level: removed %d hazards (%d that killed you most, %d next to your path, %d from crowded spots).",
                      r.removed, killers, scrapes, crowded);
        r.summary = buf;
        return r;
    }

    // Buffed: tighten the space around your proven path
    constexpr float MARGIN = 45.f; // center distance: half your icon + half a spike + sampling slack
    for (auto const& sec : analysis.sections) {
        if (sec.dynamic || sec.state.dual) {
            r.lockedSections++;
            continue;
        }
        int addedHere = 0;
        for (float x = sec.startX; x < sec.endX && addedHere < 60; x += 60) {
            float lo, hi;
            if (!profile || !bandAt(*profile, x, 3, 2, lo, hi)) continue;
            struct Cand {
                float y, rot;
            };
            Cand cands[2] = {{hi + MARGIN, 180.f}, {lo - MARGIN, 0.f}};
            for (auto const& c : cands) {
                if (c.y < 105 || c.y > 3000) continue; // below the ground / silly high
                bool free = true;
                forRawNear(level, x - 40, x + 40, [&](uint32_t, RawObj const& o) {
                    if (blocksSpace(o.kind) && std::abs(o.y - c.y) < 40) free = false;
                });
                for (auto const& a : r.add)
                    if (std::abs(a.x - x) < 30 && std::abs(a.y - c.y) < 30) free = false;
                if (!free) continue;
                r.add.push_back(AddedObj{8, x, c.y, c.rot});
                addedHere++;
            }
        }
        if (addedHere == 0) r.lockedSections++;
    }
    r.added = static_cast<int>(r.add.size());
    char buf[200];
    if (r.added == 0) {
        std::snprintf(buf, sizeof(buf), "Buffed level: play the real level a few times first - the coach only adds spikes where "
                                        "your successful runs prove it stays possible.");
    } else {
        std::snprintf(buf, sizeof(buf), "Buffed level: added %d spikes around the path your successful runs take%s.", r.added,
                      r.lockedSections ? " (some parts need more of your runs first)" : "");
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
