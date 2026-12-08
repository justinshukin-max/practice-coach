// Finds the hardest stretches of a level.
#include "Internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace pcoach {

using namespace detail;

// ---------------------------------------------------------------- analysis

Analysis analyze(ParsedLevel const& level, AnalyzerConfig const& cfg, Profile const* profile, PracticeStats const* stats) {
    Recording const* rec = (profile && !profile->rec.empty()) ? &profile->rec : nullptr;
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
    // sections you've already mastered drop down the list (they come back if they're still the hardest)
    if (stats && !stats->sections.empty()) {
        for (size_t i = 0; i < win.size(); ++i) {
            float wx0 = static_cast<float>(tl.xAt(i * b)), wx1 = static_cast<float>(tl.xAt((i + W) * b));
            int m = stats->masteredIn(wx0, wx1);
            if (m > 0) win[i] *= std::pow(0.45, std::min(m, 3));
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
        Entry e = entryAt(level, sec.leadX, sec.startX + 60, profile);
        sec.leadX = e.x;
        sec.state = e.state;
        sec.spawnY = e.y;
        sec.fromRecording = e.exact;
        sec.ambiguous = e.ambiguous;
        sec.dynamic = gameplayIsDynamic(level, sec.leadX, sec.endX);
        if (stats) {
            sec.mastered = stats->masteredIn(sec.startX, sec.endX);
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
        std::string r = describeState(sec.state);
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

} // namespace pcoach
