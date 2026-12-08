// Turns the analysis + what the coach knows about you into a practice plan, and builds the levels.
#include "Internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pcoach {

using namespace detail;

// ---------------------------------------------------------------- difficulty

char const* difficultyName(Difficulty d) {
    switch (d) {
        case Difficulty::Original: return "Original";
        case Difficulty::Nerfed: return "Nerfed";
        case Difficulty::Buffed: return "Buffed";
    }
    return "Original";
}

float difficultyTimeScale(Difficulty d) {
    switch (d) {
        case Difficulty::Nerfed: return 0.8f;
        case Difficulty::Buffed: return 1.1f;
        default: return 1.0f;
    }
}

void applyDifficulty(Difficulty d, AnalyzerConfig& analyzer, PlanConfig& plan) {
    plan.difficulty = d;
    switch (d) {
        case Difficulty::Original:
            break;
        case Difficulty::Nerfed:
            // smaller pieces, more run-up, fewer clean runs needed
            plan.chunkSeconds = 1.0f;
            plan.chunkStep = 0.75f;
            plan.chunkLead = 0.75f;
            plan.baseGoal = std::max(1, plan.baseGoal - 1);
            analyzer.leadSeconds += 0.5f;
            break;
        case Difficulty::Buffed:
            // no small pieces, longer sections, less run-up, more clean runs
            plan.microDrills = false;
            plan.baseGoal += 2;
            analyzer.sectionSeconds *= 1.5f;
            analyzer.leadSeconds = std::max(0.3f, analyzer.leadSeconds - 0.5f);
            break;
    }
}

char const* drillKindName(DrillKind k) {
    switch (k) {
        case DrillKind::DeathSpot: return "death spot";
        case DrillKind::Chunk: return "piece";
        case DrillKind::Chain: return "chain";
        case DrillKind::Section: return "full section";
        case DrillKind::Review: return "review";
        case DrillKind::FullRun: return "full run";
        case DrillKind::RunToEnd: return "run to the end";
    }
    return "drill";
}

// ---------------------------------------------------------------- planning

PracticePlan planPractice(ParsedLevel const& level, Analysis const& analysis, Profile const* profile,
                          PracticeStats const* /*stats - already applied in analyze()*/, PlanConfig const& cfg) {
    PracticePlan plan;
    Timeline tl(level);
    std::vector<Insight> insights;
    if (profile) insights = timingInsights(level, *profile, 8);

    std::vector<Drill> reviews;
    for (size_t si = 0; si < analysis.sections.size(); ++si) {
        auto const& sec = analysis.sections[si];
        int n = static_cast<int>(si) + 1;
        std::string sname = "S" + std::to_string(n);
        int extra = sec.deaths >= 20 ? 2 : (sec.deaths >= 8 ? 1 : 0);
        int goal = std::max(1, cfg.baseGoal + extra);

        Drill full;
        full.kind = DrillKind::Section;
        full.section = static_cast<int>(si);
        full.srcLead = sec.leadX;
        full.srcStart = sec.startX;
        full.srcEnd = sec.endX;
        full.entry.x = sec.leadX;
        full.entry.y = sec.spawnY;
        full.entry.state = sec.state;
        full.entry.exact = sec.fromRecording;
        full.entry.ambiguous = sec.ambiguous;
        full.goal = goal;
        full.title = sname + " full section";
        full.detail = sec.reasons;

        // Start positions only where one of your runs really was and kept going. Parts with moving
        // blocks (a start position skips the triggers that put them in place) or no known start use a
        // practice checkpoint instead, set by the coach the moment you get there.
        bool known = sec.fromRecording;
        Drill run = full;
        run.checkpoint = sec.dynamic || !known;
        if (run.checkpoint) run.detail = "the coach sets a checkpoint when you get here - " + sec.reasons;
        plan.runs.push_back(run);

        if (sec.dynamic) {
            plan.dynamicSections++;
            continue; // its objects are moved by triggers: can't be cut out into a drill station
        }
        if (!known) {
            plan.checkpointSections++;
            continue; // no known place to start a drill station from yet
        }
        plan.staticSections++;

        if (sec.mastered > 0) {
            Drill r = full;
            r.kind = DrillKind::Review;
            r.goal = std::max(1, cfg.baseGoal - 1);
            r.title = sname + " review (mastered)";
            reviews.push_back(r);
            continue;
        }

        double t0 = sec.startTime, t1 = sec.endTime;
        auto insightNear = [&](float x0, float x1) -> std::string {
            for (auto const& ins : insights)
                if (ins.x >= x0 && ins.x <= x1) return ins.text;
            return {};
        };

        // 1) where YOU die the most in this section
        if (profile && sec.deaths >= 3) {
            int bestK = -1, bestC = 0;
            for (auto const& [k, c] : profile->rec.deaths) {
                float x = k * 30.f + 15.f;
                if (x < sec.startX || x > sec.endX) continue;
                if (c > bestC) {
                    bestC = c;
                    bestK = k;
                }
            }
            if (bestK >= 0) {
                double td = tl.timeAt(bestK * 30.0 + 15.0);
                double ds = std::max(t0, td - 1.0);
                Drill d;
                d.kind = DrillKind::DeathSpot;
                d.section = static_cast<int>(si);
                d.srcStart = static_cast<float>(tl.xAt(ds));
                d.srcEnd = static_cast<float>(tl.xAt(std::min(t1, td + 0.6)));
                d.entry = entryAt(level, static_cast<float>(tl.xAt(std::max(0.0, ds - cfg.chunkLead))), d.srcStart, profile);
                d.srcLead = d.entry.x;
                if (d.entry.exact && d.srcEnd - d.entry.x > 30) {
                    d.goal = goal;
                    d.title = sname + " your death spot";
                    auto ins = insightNear(d.srcStart - 60, d.srcEnd);
                    d.detail = ins.empty() ? "you died here " + std::to_string(bestC) + "x" : ins;
                    plan.drills.push_back(d);
                }
            }
        }

        // 2) small pieces, then 3) chained pieces
        std::vector<Drill> chunks;
        if (cfg.microDrills && t1 - t0 > cfg.chunkSeconds * 1.2) {
            std::vector<std::pair<double, double>> spans;
            for (double c0 = t0; c0 < t1 - 0.3; c0 += cfg.chunkStep) {
                double c1 = std::min(t1, c0 + cfg.chunkSeconds);
                if (t1 - c1 < 0.4) c1 = t1; // don't leave a tiny leftover
                spans.emplace_back(c0, c1);
                if (c1 >= t1) break;
            }
            int parts = static_cast<int>(spans.size());
            for (int p = 0; p < parts; ++p) {
                Drill d;
                d.kind = DrillKind::Chunk;
                d.section = static_cast<int>(si);
                d.part = p + 1;
                d.parts = parts;
                d.srcStart = static_cast<float>(tl.xAt(spans[p].first));
                d.srcEnd = static_cast<float>(tl.xAt(spans[p].second));
                if (p == 0) {
                    d.entry = full.entry; // same start as the section
                } else {
                    d.entry = entryAt(level, static_cast<float>(tl.xAt(std::max(0.0, spans[p].first - cfg.chunkLead))),
                                      d.srcStart, profile);
                }
                d.srcLead = d.entry.x;
                // mid-section starts need your recorded position, a guess could put you mid-air somewhere wrong
                if (!d.entry.exact && p > 0) {
                    plan.lockedMicro++;
                    d.goal = -1; // locked
                } else {
                    d.goal = cfg.baseGoal;
                }
                char buf[64];
                std::snprintf(buf, sizeof(buf), "%s piece %d/%d", sname.c_str(), p + 1, parts);
                d.title = buf;
                d.detail = insightNear(d.srcStart, d.srcEnd);
                if (d.detail.empty()) d.detail = describeState(d.entry.state);
                chunks.push_back(d);
            }
            for (auto const& c : chunks)
                if (c.goal > 0) plan.drills.push_back(c);
            if (parts >= 3) {
                for (int p = 0; p + 1 < parts; ++p) {
                    if (chunks[p].goal <= 0 || chunks[p + 1].goal <= 0) continue;
                    Drill d = chunks[p];
                    d.kind = DrillKind::Chain;
                    d.srcEnd = chunks[p + 1].srcEnd;
                    d.goal = std::max(1, cfg.baseGoal - 1);
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "%s pieces %d+%d", sname.c_str(), p + 1, p + 2);
                    d.title = buf;
                    d.detail = "put the pieces together";
                    plan.drills.push_back(d);
                }
            }
        }
        // 4) the whole section
        plan.drills.push_back(full);
    }
    for (auto& r : reviews) plan.drills.push_back(r);
    if (static_cast<int>(plan.drills.size()) > cfg.maxDrills) plan.drills.resize(cfg.maxDrills);

    // runs: from the hardest part to the end, and the whole level
    std::vector<size_t> byRank;
    for (size_t i = 0; i < analysis.sections.size(); ++i) byRank.push_back(i);
    std::sort(byRank.begin(), byRank.end(),
              [&](size_t a, size_t b) { return analysis.sections[a].rank < analysis.sections[b].rank; });
    int toEnd = cfg.difficulty == Difficulty::Buffed ? 2 : 1;
    for (size_t k = 0; k < byRank.size() && k < static_cast<size_t>(toEnd); ++k) {
        Drill d = plan.runs[byRank[k]];
        d.kind = DrillKind::RunToEnd;
        // keep its checkpoint flag: same start as the section
        d.srcEnd = level.maxX + 30;
        d.goal = 1;
        d.title = "S" + std::to_string(byRank[k] + 1) + " to the end";
        d.detail = "finish the level from the hardest part";
        plan.runs.push_back(d);
    }
    Drill fullRun;
    fullRun.kind = DrillKind::FullRun;
    fullRun.srcLead = 0;
    fullRun.srcStart = 0;
    fullRun.srcEnd = level.maxX + 30;
    fullRun.entry.x = 0;
    fullRun.entry.y = 105;
    fullRun.entry.state = level.start;
    fullRun.entry.exact = true;
    fullRun.goal = 1;
    fullRun.title = "Full run";
    fullRun.detail = "the real thing, from 0%";
    plan.runs.push_back(fullRun);

    std::string sum = std::to_string(plan.drills.size()) + " drills from " + std::to_string(plan.staticSections) + " sections";
    if (plan.dynamicSections) sum += ", " + std::to_string(plan.dynamicSections) + " with moving blocks (checkpoint practice in Runs)";
    if (plan.checkpointSections)
        sum += ", " + std::to_string(plan.checkpointSections) + " you haven't got through yet (checkpoint practice in Runs)";
    if (plan.lockedMicro) sum += ", " + std::to_string(plan.lockedMicro) + " small pieces locked until you play further";
    plan.summary = sum + ".";
    return plan;
}

// ---------------------------------------------------------------- building levels

static std::string startPosString(float x, float y, PlayerState const& st) {
    std::string out = "1,31,2," + fmtNum(x) + ",3," + fmtNum(y);
    out += ",kA2," + std::to_string((int)st.mode);
    out += ",kA3," + std::to_string(st.mini ? 1 : 0);
    out += ",kA4," + std::to_string((int)st.speed);
    out += ",kA8," + std::to_string(st.dual ? 1 : 0);
    out += ",kA11," + std::to_string(st.flipped ? 1 : 0);
    out += ",kA63," + std::to_string(st.mirrored ? 1 : 0);
    // disabled: playing the level normally still starts at the beginning; the coach picks start positions
    out += ",kA21,1";
    return out;
}

static std::string textString(float x, float y, std::string const& text, float scale) {
    return "1,914,2," + fmtNum(x) + ",3," + fmtNum(y) + ",32," + fmtNum(scale) + ",31," + encodeTextObjectString(text);
}

// copy of an object, moved by dx, cut loose from groups/triggers
static std::string relocate(std::string const& raw, float x, float dx) {
    auto kv = split(raw, ',');
    std::string out;
    out.reserve(raw.size() + 8);
    for (size_t i = 0; i + 1 < kv.size(); i += 2) {
        auto key = kv[i];
        if (key == "57" || key == "51" || key == "71") continue;
        if (!out.empty()) out += ',';
        out += key;
        out += ',';
        if (key == "2") out += fmtNum(x + dx);
        else out += kv[i + 1];
    }
    return out;
}

// a visible note at the start of the level saying what Nerfed / Buffed changed
static void addRemixNote(std::string& out, GenOptions const& opt) {
    if (!opt.addLabels || !opt.remix || opt.remix->summary.empty()) return;
    std::string text = opt.remix->summary;
    // split into lines of <= 60 characters
    float y = 375;
    while (!text.empty()) {
        size_t cut = text.size() <= 60 ? text.size() : text.rfind(' ', 60);
        if (cut == std::string::npos || cut == 0) cut = std::min<size_t>(60, text.size());
        out += textString(300, y, text.substr(0, cut), 0.4f);
        out += ';';
        text.erase(0, cut);
        while (!text.empty() && text.front() == ' ') text.erase(0, 1);
        y -= 18;
    }
}

static void addLabels(std::string& out, Drill const& d, int number) {
    float y = d.entry.y + 150;
    out += textString(d.newLead, y, std::to_string(number) + ". " + d.title, 0.6f);
    out += ';';
    std::string detail = d.detail;
    if (detail.size() > 70) detail = detail.substr(0, 67) + "...";
    if (!detail.empty()) {
        out += textString(d.newLead, y - 30, detail, 0.35f);
        out += ';';
    }
    out += textString(d.newEnd, y, "END " + std::to_string(number), 0.5f);
    out += ';';
}

std::string buildDrillsLevel(ParsedLevel const& level, PracticePlan& plan, GenOptions const& opt) {
    if (plan.drills.empty()) return {};
    std::string out = level.header;
    out += ';';
    addRemixNote(out, opt);
    float cursor = 450;
    int number = 0;
    for (auto& d : plan.drills) {
        ++number;
        float x0 = d.entry.x - 90, x1 = d.srcEnd + 90;
        float dx = cursor - d.entry.x;
        auto it = std::lower_bound(level.rawByX.begin(), level.rawByX.end(), x0,
                                   [&](uint32_t i, float v) { return level.raw[i].x < v; });
        for (; it != level.rawByX.end(); ++it) {
            auto const& r = level.raw[*it];
            if (r.x > x1) break;
            if (r.id == 0 || !isCopyable(r.kind)) continue;
            if (opt.remix && opt.remix->drop[*it]) continue;
            out += relocate(level.rawObjects[*it], r.x, dx);
            out += ';';
        }
        if (opt.remix) {
            for (auto const& a : opt.remix->add) {
                if (a.x < x0 || a.x > x1) continue;
                out += addedObjectString(a, dx);
                out += ';';
            }
        }
        d.newLead = cursor;
        d.newEnd = d.srcEnd + dx;
        out += startPosString(d.newLead, d.entry.y, d.entry.state);
        out += ';';
        if (opt.addLabels) addLabels(out, d, number);
        // next station well clear of this one
        cursor = std::ceil((d.newEnd + 90 + 1200) / 30.f) * 30.f;
    }
    return out;
}

std::string buildRunsLevel(ParsedLevel const& level, PracticePlan& plan, GenOptions const& opt) {
    std::string out;
    size_t total = level.header.size() + 64;
    for (auto& r : level.rawObjects) total += r.size() + 1;
    out.reserve(total + plan.runs.size() * 400);
    out += level.header;
    out += ';';
    for (size_t i = 0; i < level.rawObjects.size(); ++i) {
        if (opt.stripExistingStartPos && level.rawIds[i] == 31) continue;
        if (opt.remix && opt.remix->drop[i]) continue;
        out += level.rawObjects[i];
        out += ';';
    }
    if (opt.remix) {
        for (auto const& a : opt.remix->add) {
            out += addedObjectString(a, 0);
            out += ';';
        }
    }
    addRemixNote(out, opt);
    int number = 0;
    for (auto& d : plan.runs) {
        ++number;
        d.newLead = d.entry.x;
        d.newEnd = d.srcEnd;
        if (d.kind == DrillKind::FullRun) continue; // starts at the real start, no start position
        if (d.checkpoint) {                         // no start position: a practice checkpoint when you get there
            if (opt.addLabels && d.kind != DrillKind::RunToEnd) addLabels(out, d, number);
            continue;
        }
        out += startPosString(d.newLead, d.entry.y, d.entry.state);
        out += ';';
        if (opt.addLabels && d.kind != DrillKind::RunToEnd) addLabels(out, d, number);
    }
    return out;
}

// ---------------------------------------------------------------- coach session

CoachSession CoachSession::fromDrills(std::vector<Drill> const& drills, Role role, Difficulty difficulty, int sourceID,
                                      std::string const& name, float levelLength) {
    CoachSession cs;
    cs.role = role;
    cs.difficulty = difficulty;
    cs.sourceLevelID = sourceID;
    cs.sourceName = name;
    cs.levelLength = levelLength;
    for (auto const& d : drills) {
        Item it;
        it.leadX = d.newLead;
        it.endX = d.newEnd;
        it.spawnY = d.entry.y;
        it.state = d.entry.state;
        it.goal = std::max(1, d.goal);
        it.kind = d.kind;
        it.srcStart = d.srcStart;
        it.srcEnd = d.srcEnd;
        it.fullRun = d.kind == DrillKind::FullRun;
        it.checkpoint = d.checkpoint;
        it.title = d.title;
        it.detail = d.detail;
        cs.items.push_back(std::move(it));
    }
    return cs;
}

std::string CoachSession::serialize() const {
    std::string s = "C2|" + std::to_string((int)role) + "|" + std::to_string((int)difficulty) + "|" +
                    std::to_string(sourceLevelID) + "|" + base64Encode(sourceName) + "|" + fmtNum(levelLength) + "|";
    bool first = true;
    for (auto const& e : items) {
        if (!first) s += ';';
        first = false;
        int flags = (e.state.mini ? 1 : 0) | (e.state.flipped ? 2 : 0) | (e.state.mirrored ? 4 : 0) | (e.state.dual ? 8 : 0);
        s += fmtNum(e.leadX) + "," + fmtNum(e.endX) + "," + fmtNum(e.spawnY) + "," + std::to_string((int)e.state.mode) + "," +
             std::to_string((int)e.state.speed) + "," + std::to_string(flags) + "," + std::to_string(e.goal) + "," +
             std::to_string((int)e.kind) + "," + fmtNum(e.srcStart) + "," + fmtNum(e.srcEnd) + "," + (e.fullRun ? "1" : "0") + "," + (e.checkpoint ? "1" : "0") + "," +
             base64Encode(e.title) + "," + base64Encode(e.detail);
    }
    return s;
}

std::optional<CoachSession> CoachSession::deserialize(std::string_view s) {
    auto parts = split(s, '|');
    if (parts.size() != 7 || parts[0] != "C2") return std::nullopt;
    CoachSession cs;
    int role = 0, diff = 0;
    if (!parseInt(parts[1], role) || !parseInt(parts[2], diff) || !parseInt(parts[3], cs.sourceLevelID) ||
        !parseFloat(parts[5], cs.levelLength))
        return std::nullopt;
    cs.role = role == 1 ? Role::Runs : Role::Drills;
    cs.difficulty = static_cast<Difficulty>(std::clamp(diff, 0, 2));
    cs.sourceName = base64Decode(parts[4]);
    if (!parts[6].empty()) {
        for (auto item : split(parts[6], ';')) {
            auto f = split(item, ',');
            if (f.size() != 14) continue;
            Item e;
            int mode = 0, speed = 0, flags = 0, kind = 0;
            if (!parseFloat(f[0], e.leadX) || !parseFloat(f[1], e.endX) || !parseFloat(f[2], e.spawnY) || !parseInt(f[3], mode) ||
                !parseInt(f[4], speed) || !parseInt(f[5], flags) || !parseInt(f[6], e.goal) || !parseInt(f[7], kind) ||
                !parseFloat(f[8], e.srcStart) || !parseFloat(f[9], e.srcEnd))
                continue;
            e.state.mode = static_cast<Mode>(std::clamp(mode, 0, 7));
            e.state.speed = static_cast<Speed>(std::clamp(speed, 0, 4));
            e.state.mini = flags & 1;
            e.state.flipped = flags & 2;
            e.state.mirrored = flags & 4;
            e.state.dual = flags & 8;
            e.kind = static_cast<DrillKind>(std::clamp(kind, 0, 6));
            e.fullRun = f[10] == "1";
            e.checkpoint = f[11] == "1";
            e.title = base64Decode(f[12]);
            e.detail = base64Decode(f[13]);
            cs.items.push_back(std::move(e));
        }
    }
    if (cs.items.empty()) return std::nullopt;
    return cs;
}

} // namespace pcoach
