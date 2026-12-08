// Everything the coach learns about how you play.
#include "Internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pcoach {

using namespace detail;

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
    detail::parseInt(parts[1], r.attempts);
    if (!parts[2].empty()) {
        for (auto item : split(parts[2], ',')) {
            auto kv = split(item, ':');
            int k = 0, c = 0;
            if (kv.size() == 2 && detail::parseInt(kv[0], k) && detail::parseInt(kv[1], c)) r.deaths[k] = c;
        }
    }
    if (!parts[3].empty()) {
        for (auto item : split(parts[3], ',')) {
            auto f = split(item, ':');
            if (f.size() != 6) continue;
            int k = 0, mode = 0, speed = 0, flags = 0;
            Sample smp;
            if (!detail::parseInt(f[0], k) || !detail::parseFloat(f[1], smp.x) || !detail::parseFloat(f[2], smp.y) || !detail::parseInt(f[3], mode) ||
                !detail::parseInt(f[4], speed) || !detail::parseInt(f[5], flags))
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


// ---------------------------------------------------------------- attempts / profile

std::optional<Recording::Sample> Profile::knownStart(float x, float maxDist) const {
    int key = static_cast<int>(x / 15.f);
    std::optional<Recording::Sample> best;
    float bestD = maxDist;
    for (int k = key - 4; k <= key + 4; ++k) {
        auto it = starts.find(k);
        if (it != starts.end()) {
            float d = std::abs(it->second.x - x);
            if (d <= bestD) {
                bestD = d;
                best = it->second;
            }
            continue;
        }
        // older data: a position sample counts if at least two runs went through there at that height
        auto ps = rec.path.find(k);
        auto env = envelope.find(k);
        if (ps != rec.path.end() && env != envelope.end() && env->second.n >= 2 && ps->second.y >= env->second.lo - 2 &&
            ps->second.y <= env->second.hi + 2) {
            float d = std::abs(ps->second.x - x);
            if (d <= bestD) {
                bestD = d;
                best = ps->second;
            }
        }
    }
    return best;
}

void Profile::addKiller(float x, float y) {
    killers[{static_cast<int>(std::lround(x / 15.f)), static_cast<int>(std::lround(y / 15.f))}]++;
}

void Profile::addAttempt(Attempt a) {
    if (a.result == Attempt::Abandoned) return;
    // the part of this run that clearly got through (not the last moments before a death)
    float safeUntil = a.result == Attempt::Completed ? 1e9f : a.endX - 120.f;
    for (auto const& smp : a.path) {
        if (smp.x > safeUntil) break;
        int k = static_cast<int>(smp.x / 15.f);
        auto& b = envelope[k];
        if (b.n == 0) {
            b.lo = b.hi = smp.y;
        } else {
            b.lo = std::min(b.lo, smp.y);
            b.hi = std::max(b.hi, smp.y);
        }
        b.n++;
        starts[k] = smp; // you were here and kept going: a safe place to start
    }
    a.path.clear();
    a.path.shrink_to_fit();
    totalAttempts++;
    if (a.clicks.size() > MAX_CLICKS) a.clicks.resize(MAX_CLICKS);
    bool fromZero = !a.practice && a.startX < 60.f;
    if (fromZero) {
        fromZeroRuns++;
        float reached = a.result == Attempt::Completed ? std::max(a.endX, levelLength) : a.endX;
        bestFromZero = std::max(bestFromZero, reached);
    }
    attempts.push_back(std::move(a));
    if (attempts.size() > MAX_ATTEMPTS) attempts.erase(attempts.begin(), attempts.begin() + (attempts.size() - MAX_ATTEMPTS));
}

std::string Profile::serialize() const {
    std::string s = "P2\n";
    s += std::to_string(totalAttempts) + " " + std::to_string(fromZeroRuns) + " " + fmtNum(bestFromZero) + " " + fmtNum(levelLength) + "\n";
    s += rec.serialize() + "\n";
    s += "E";
    for (auto const& [k, b] : envelope) s += " " + std::to_string(k) + ":" + fmtNum(b.lo) + ":" + fmtNum(b.hi) + ":" + std::to_string(b.n);
    s += "\nS";
    for (auto const& [k, p] : starts) {
        int flags = (p.state.mini ? 1 : 0) | (p.state.flipped ? 2 : 0) | (p.state.mirrored ? 4 : 0) | (p.state.dual ? 8 : 0);
        s += " " + std::to_string(k) + ":" + fmtNum(p.x) + ":" + fmtNum(p.y) + ":" + std::to_string((int)p.state.mode) + ":" +
             std::to_string((int)p.state.speed) + ":" + std::to_string(flags);
    }
    s += "\nK";
    for (auto const& [k, c] : killers) s += " " + std::to_string(k.first) + ":" + std::to_string(k.second) + ":" + std::to_string(c);
    s += "\n";
    for (auto const& a : attempts) {
        s += "A " + fmtNum(a.startX) + " " + fmtNum(a.endX) + " " + std::to_string((int)a.result) + " " + (a.practice ? "1" : "0") + " ";
        bool first = true;
        for (auto const& [x, down] : a.clicks) {
            if (!first) s += ',';
            first = false;
            s += std::to_string(static_cast<int>(std::lround(x)));
            s += down ? 'd' : 'u';
        }
        if (first) s += '-';
        s += '\n';
    }
    return s;
}

Profile Profile::deserialize(std::string_view s) {
    Profile p;
    auto lines = split(s, '\n');
    if (lines.size() < 3 || (lines[0] != "P1" && lines[0] != "P2")) return p;
    auto head = split(lines[1], ' ');
    if (head.size() == 4) {
        parseInt(head[0], p.totalAttempts);
        parseInt(head[1], p.fromZeroRuns);
        parseFloat(head[2], p.bestFromZero);
        parseFloat(head[3], p.levelLength);
    }
    p.rec = Recording::deserialize(lines[2]);
    for (size_t i = 3; i < lines.size(); ++i) {
        if (!lines[i].empty() && lines[i][0] == 'E') {
            for (auto item : split(lines[i], ' ')) {
                auto f = split(item, ':');
                int k = 0;
                Band b;
                if (f.size() == 4 && parseInt(f[0], k) && parseFloat(f[1], b.lo) && parseFloat(f[2], b.hi) && parseInt(f[3], b.n))
                    p.envelope[k] = b;
            }
            continue;
        }
        if (!lines[i].empty() && lines[i][0] == 'S') {
            for (auto item : split(lines[i], ' ')) {
                auto f = split(item, ':');
                int k = 0, mode = 0, speed = 0, flags = 0;
                Recording::Sample smp;
                if (f.size() != 6 || !parseInt(f[0], k) || !parseFloat(f[1], smp.x) || !parseFloat(f[2], smp.y) ||
                    !parseInt(f[3], mode) || !parseInt(f[4], speed) || !parseInt(f[5], flags))
                    continue;
                smp.state.mode = static_cast<Mode>(std::clamp(mode, 0, 7));
                smp.state.speed = static_cast<Speed>(std::clamp(speed, 0, 4));
                smp.state.mini = flags & 1;
                smp.state.flipped = flags & 2;
                smp.state.mirrored = flags & 4;
                smp.state.dual = flags & 8;
                p.starts[k] = smp;
            }
            continue;
        }
        if (!lines[i].empty() && lines[i][0] == 'K') {
            for (auto item : split(lines[i], ' ')) {
                auto f = split(item, ':');
                int kx = 0, ky = 0, c = 0;
                if (f.size() == 3 && parseInt(f[0], kx) && parseInt(f[1], ky) && parseInt(f[2], c)) p.killers[{kx, ky}] = c;
            }
            continue;
        }
        auto f = split(lines[i], ' ');
        if (f.size() != 6 || f[0] != "A") continue;
        Attempt a;
        int res = 0;
        if (!parseFloat(f[1], a.startX) || !parseFloat(f[2], a.endX) || !parseInt(f[3], res)) continue;
        a.result = static_cast<Attempt::Result>(std::clamp(res, 0, 2));
        a.practice = f[4] == "1";
        if (f[5] != "-") {
            for (auto c : split(f[5], ',')) {
                if (c.size() < 2) continue;
                int x = 0;
                if (!parseInt(c.substr(0, c.size() - 1), x)) continue;
                a.clicks.emplace_back(static_cast<float>(x), c.back() == 'd');
            }
        }
        p.attempts.push_back(std::move(a));
    }
    return p;
}

// ---------------------------------------------------------------- timing insights

static float median(std::vector<float> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

std::vector<Insight> timingInsights(ParsedLevel const& level, Profile const& profile, size_t maxCount) {
    std::vector<Insight> out;
    if (profile.rec.deaths.empty() || profile.attempts.empty()) return out;
    Timeline tl(level);

    std::vector<std::pair<int, int>> spots(profile.rec.deaths.begin(), profile.rec.deaths.end());
    std::sort(spots.begin(), spots.end(), [](auto& a, auto& b) { return a.second > b.second; });

    for (auto const& [bucket, count] : spots) {
        if (out.size() >= maxCount || count < 3) break;
        float D = bucket * 30.f + 15.f;
        bool tooClose = false;
        for (auto const& ins : out) tooClose |= std::abs(ins.x - D) < 120;
        if (tooClose) continue;

        // last press shortly before the spot
        auto lastPress = [&](Attempt const& a, float limit) -> std::optional<float> {
            std::optional<float> best;
            for (auto const& [x, down] : a.clicks) {
                if (!down || x < D - 180 || x > limit) continue;
                best = x;
            }
            return best;
        };
        std::vector<float> diePress, passPress;
        int dieNoPress = 0, passNoPress = 0, dieN = 0, passN = 0;
        for (auto const& a : profile.attempts) {
            if (a.startX > D - 150) continue; // didn't get a run-up to this spot
            if (a.result == Attempt::Died && std::abs(a.endX - D) <= 45) {
                dieN++;
                if (auto p = lastPress(a, a.endX)) diePress.push_back(*p);
                else dieNoPress++;
            } else if (a.result == Attempt::Completed || a.endX > D + 90) {
                passN++;
                if (auto p = lastPress(a, D + 15)) passPress.push_back(*p);
                else passNoPress++;
            }
        }
        if (dieN < 3 || passN < 2) continue;

        Insight ins;
        ins.x = D;
        ins.deaths = count;
        ins.dieN = dieN;
        ins.passN = passN;
        double v = unitsPerSecond(tl.speedAt(D));
        int pct = profile.levelLength > 0 ? static_cast<int>(D / profile.levelLength * 100) : 0;
        char buf[200];
        if (dieNoPress * 10 >= dieN * 6 && static_cast<int>(passPress.size()) * 10 >= passN * 6) {
            ins.missedClick = true;
            std::snprintf(buf, sizeof(buf), "%d%%: you often don't click here when you die (%d/%d deaths).", pct, dieNoPress, dieN);
        } else if (static_cast<int>(diePress.size()) * 10 >= dieN * 6 && passNoPress * 10 >= passN * 6) {
            ins.extraClick = true;
            std::snprintf(buf, sizeof(buf), "%d%%: you click here when you die, but not in runs that make it.", pct);
        } else if (diePress.size() >= 2 && passPress.size() >= 2) {
            ins.deltaMs = static_cast<float>((median(diePress) - median(passPress)) / v * 1000.0);
            if (std::abs(ins.deltaMs) < 12) continue;
            std::snprintf(buf, sizeof(buf), "%d%%: when you die you click ~%d ms %s than in runs that make it.", pct,
                          static_cast<int>(std::lround(std::abs(ins.deltaMs))), ins.deltaMs > 0 ? "later" : "earlier");
        } else {
            continue;
        }
        ins.text = buf;
        out.push_back(std::move(ins));
    }
    return out;
}

// ---------------------------------------------------------------- practice stats

int sectionKey(float startX) {
    return static_cast<int>(std::lround(startX / 150.f));
}

SectionStat const* PracticeStats::find(float startX) const {
    int k = sectionKey(startX);
    for (int d : {0, -1, 1, -2, 2}) {
        auto it = sections.find(k + d);
        if (it != sections.end()) return &it->second;
    }
    return nullptr;
}

int PracticeStats::masteredIn(float x0, float x1) const {
    int best = 0;
    float len = std::max(1.f, x1 - x0);
    for (auto const& [k, st] : sections) {
        if (st.mastered <= 0 || st.endX <= st.startX) continue;
        float overlap = std::min(x1, st.endX) - std::max(x0, st.startX);
        if (overlap >= 0.5f * len) best = std::max(best, st.mastered);
    }
    return best;
}

SectionStat& PracticeStats::at(float startX, float endX) {
    int k = sectionKey(startX);
    SectionStat* st = nullptr;
    for (int d : {0, -1, 1, -2, 2}) {
        auto it = sections.find(k + d);
        if (it != sections.end()) {
            st = &it->second;
            break;
        }
    }
    if (!st) st = &sections[k];
    if (st->endX <= st->startX) {
        st->startX = startX;
        st->endX = endX;
    } else {
        st->startX = std::min(st->startX, startX);
        st->endX = std::max(st->endX, endX);
    }
    return *st;
}

std::string PracticeStats::serialize() const {
    std::string s = "S1|";
    bool first = true;
    for (auto const& [k, st] : sections) {
        if (!first) s += ',';
        first = false;
        s += std::to_string(k) + ":" + std::to_string(st.reps) + ":" + std::to_string(st.deaths) + ":" +
             std::to_string(st.mastered) + ":" + fmtNum(st.seconds) + ":" + fmtNum(st.startX) + ":" + fmtNum(st.endX);
    }
    return s;
}

PracticeStats PracticeStats::deserialize(std::string_view s) {
    PracticeStats ps;
    auto parts = split(s, '|');
    if (parts.size() != 2 || parts[0] != "S1" || parts[1].empty()) return ps;
    for (auto item : split(parts[1], ',')) {
        auto f = split(item, ':');
        if (f.size() != 7) continue;
        int k = 0;
        SectionStat st;
        if (!parseInt(f[0], k) || !parseInt(f[1], st.reps) || !parseInt(f[2], st.deaths) || !parseInt(f[3], st.mastered) ||
            !parseFloat(f[4], st.seconds) || !parseFloat(f[5], st.startX) || !parseFloat(f[6], st.endX))
            continue;
        ps.sections[k] = st;
    }
    return ps;
}

} // namespace pcoach
