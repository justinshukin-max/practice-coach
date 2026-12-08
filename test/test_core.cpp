// Offline tests for the coach logic. Build + run: sh test/run_tests.sh
#include "../src/core/Core.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>

using namespace pcoach;

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);        \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

static std::string obj(int id, float x, float y, std::string extra = "") {
    return "1," + std::to_string(id) + ",2," + fmtNum(x) + ",3," + fmtNum(y) + extra + ";";
}

// easy cube intro, dense mini wave (static), cube part, ship part with orbs, a MOVING spike part, outro
static std::string makeLevel() {
    std::string s = "kS38,1_40_2_125_3_255_11_255_12_255_13_255_4_-1_6_1000_7_1_15_1_18_0_8_1|,kA13,0,kA15,0,kA16,0,kA14,,kA6,0,kA7,0,kA2,0,kA3,0,kA8,0,kA4,0,kA9,0,kA10,0,kA22,0,kA11,0;";
    for (int x = 15; x < 1500; x += 30) s += obj(1, x, 15);
    for (int x = 400; x < 1500; x += 300) s += obj(8, x, 105);
    s += obj(31, 900, 105, ",kA2,1,kA21,0"); // creator start pos, must be stripped
    s += obj(660, 1600, 225);
    s += obj(101, 1620, 225);
    s += obj(202, 1640, 225);
    for (int x = 1700; x < 3200; x += 30) {
        s += obj(8, x, 135 + (x / 30 % 4) * 15);
        s += obj(8, x, 315 - (x / 30 % 4) * 15);
        if (x % 150 == 0) s += obj(1, x, 225 + ((x / 150) % 2 ? 60 : -60));
    }
    s += obj(18, 2000, 400); // deco
    s += obj(901, 2100, 400, ",51,77");  // a move trigger inside the wave part, moving group 77 (nothing static uses it)
    s += obj(12, 3300, 105);
    s += obj(99, 3310, 105);
    s += obj(201, 3320, 105);
    for (int x = 3400; x < 5000; x += 30) s += obj(1, x, 15);
    for (int x = 3600; x < 5000; x += 400) s += obj(8, x, 105);
    s += obj(13, 5200, 255);
    for (int x = 5300; x < 6500; x += 90) {
        s += obj(36, x, 255);
        s += obj(1, x + 30, 165);
        s += obj(1, x + 30, 345);
    }
    s += obj(11, 5800, 255);
    s += obj(10, 6200, 255);
    s += obj(12, 6600, 105);
    // moving part: lots of spikes + orbs in group 5, moved by a trigger
    for (int x = 7000; x < 8200; x += 30) {
        s += obj(8, x, 105, ",57,5");
        if (x % 90 == 0) s += obj(36, x, 165, ",57,5.6");
    }
    s += obj(901, 6900, 300, ",51,5");
    for (int x = 8200; x < 9500; x += 30) s += obj(1, x, 15);
    return s;
}

static Section const* hardest(Analysis const& a) {
    for (auto& s : a.sections)
        if (s.rank == 1) return &s;
    return nullptr;
}

// fake attempts: you die at x=4000 when you click late; passing runs click earlier
static Profile makeProfile(ParsedLevel const& lvl) {
    Profile p;
    p.levelLength = lvl.maxX;
    for (float x = 0; x < 9500; x += 15) {
        PlayerState st;
        st.mode = x > 1600 && x < 3300 ? Mode::Wave : (x > 5200 && x < 6600 ? Mode::Ship : Mode::Cube);
        st.speed = x > 1640 && x < 3320 ? Speed::Fast : Speed::Normal;
        st.mini = x > 1620 && x < 3310;
        p.rec.addSample(x, x > 1600 && x < 3300 ? 225.f : 111.f, st);
    }
    for (int i = 0; i < 30; ++i) {
        Attempt a;
        a.startX = 0;
        bool die = i % 3 != 0;
        a.clicks = {{1000, true}, {1010, false}, {die ? 3975.f : 3950.f, true}, {die ? 3985.f : 3960.f, false}};
        if (!die) a.clicks.push_back({5880, true}); // runs that get through click at the second spot too
        for (float x = 0; x <= (die ? 4000.f : 9400.f); x += 15) {
            Recording::Sample smp;
            smp.x = x;
            smp.y = x > 1600 && x < 3300 ? 225.f + (i % 3) * 10.f : 111.f;
            smp.state.mode = x > 1600 && x < 3300 ? Mode::Wave : (x > 5200 && x < 6600 ? Mode::Ship : Mode::Cube);
            smp.state.speed = x > 1640 && x < 3320 ? Speed::Fast : Speed::Normal;
            smp.state.mini = x > 1620 && x < 3310;
            a.path.push_back(smp);
        }
        if (die) {
            a.result = Attempt::Died;
            a.endX = 4000;
            p.rec.addDeath(4000);
        } else {
            a.result = Attempt::Completed;
            a.endX = 9400;
        }
        p.addAttempt(a);
    }
    // a second spot where you forget to click
    for (int i = 0; i < 12; ++i) {
        Attempt a;
        a.startX = 0;
        bool die = i % 2 == 0;
        a.clicks = {{4600, true}, {4610, false}};
        if (!die) a.clicks.push_back({5880, true});
        a.result = die ? Attempt::Died : Attempt::Completed;
        a.endX = die ? 5900 : 9400;
        if (die) p.rec.addDeath(5900);
        p.addAttempt(a);
    }
    return p;
}

int main() {
    std::string err;
    std::printf("[parse + timeline]\n");
    auto lvl = parseLevel(makeLevel(), classifyOffline, &err);
    CHECK(lvl.has_value());
    if (!lvl) return 1;
    CHECK(lvl->start.mode == Mode::Cube);
    CHECK(lvl->targetedGroups.count(5) == 1);
    CHECK(lvl->targetedGroups.count(77) == 1);
    Timeline tl(*lvl);
    CHECK(std::abs(tl.timeAt(311.58) - 1.0) < 1e-6);
    CHECK(std::abs(tl.timeAt(2000) - (1640 / 311.58 + (2000 - 1640) / 387.42)) < 1e-6);
    CHECK(std::abs(tl.xAt(tl.timeAt(4321)) - 4321) < 1e-3);

    std::printf("[analyze]\n");
    AnalyzerConfig acfg;
    acfg.maxSections = 4;
    auto an = analyze(*lvl, acfg, nullptr, nullptr);
    for (auto& s : an.sections)
        std::printf("  #%d x %.0f..%.0f start %.0f y %.0f %s%s\n", s.rank, s.startX, s.endX, s.leadX, s.spawnY, s.reasons.c_str(),
                    s.dynamic ? " [moving parts]" : "");
    auto h = hardest(an);
    CHECK(h && h->state.mode == Mode::Wave && h->state.mini && h->state.speed == Speed::Fast);
    CHECK(h && std::abs(h->spawnY - 225) < 1);
    CHECK(h && !h->dynamic); // trigger targets group 77, which no wave-part object has
    bool sawDynamic = false;
    for (auto& s : an.sections) sawDynamic |= (s.startX >= 6900 && s.dynamic);
    CHECK(sawDynamic);

    std::printf("[profile + insights]\n");
    auto prof = makeProfile(*lvl);
    auto prof2 = Profile::deserialize(prof.serialize());
    CHECK(prof2.attempts.size() == prof.attempts.size());
    CHECK(prof2.totalAttempts == prof.totalAttempts);
    CHECK(prof2.rec.deaths == prof.rec.deaths);
    CHECK(prof2.attempts[1].clicks.size() == prof.attempts[1].clicks.size());
    CHECK(prof.bestFromZero >= lvl->maxX);
    auto ins = timingInsights(*lvl, prof2, 5);
    for (auto& i : ins) std::printf("  %s\n", i.text.c_str());
    bool late = false, missed = false;
    for (auto& i : ins) {
        if (std::abs(i.x - 4005) < 30) late = i.deltaMs > 50 && i.deltaMs < 120; // 25 units at 1x = ~80 ms
        if (std::abs(i.x - 5895) < 30) missed = i.missedClick;
    }
    CHECK(late);
    CHECK(missed);

    // what killed you: the spike at (3600,105), three times
    for (int k = 0; k < 3; ++k) prof2.addKiller(3600, 105);
    CHECK(!prof2.envelope.empty());
    {
        auto p3 = Profile::deserialize(prof2.serialize());
        CHECK(p3.envelope.size() == prof2.envelope.size());
        CHECK(p3.killers == prof2.killers);
        auto it = p3.envelope.find(2000 / 15);
        CHECK(it != p3.envelope.end() && std::abs(it->second.lo - 225) < 0.1 && std::abs(it->second.hi - 245) < 0.1);
    }

    std::printf("[plan, no profile]\n");
    PlanConfig pcfg;
    auto plan0 = planPractice(*lvl, an, nullptr, nullptr, pcfg);
    std::printf("  %s\n", plan0.summary.c_str());
    // no runs of yours yet = no known places to start: no drill stations, checkpoint practice in Runs
    CHECK(plan0.drills.empty());
    CHECK(plan0.dynamicSections >= 1);
    CHECK(plan0.checkpointSections >= 1);
    for (auto& d : plan0.runs) CHECK(d.kind == DrillKind::FullRun || d.checkpoint);
    CHECK(plan0.runs.back().kind == DrillKind::FullRun);
    {
        // ... so the Runs level has no start positions at all
        auto r0 = parseLevel(buildRunsLevel(*lvl, plan0, GenOptions{}), classifyOffline, &err);
        int sp = 0;
        for (auto id : r0->rawIds) sp += id == 31;
        CHECK(sp == 0);
    }

    std::printf("[plan, with your attempts]\n");
    auto an2 = analyze(*lvl, acfg, &prof2, nullptr);
    auto plan = planPractice(*lvl, an2, &prof2, nullptr, pcfg);
    std::printf("  %s\n", plan.summary.c_str());
    int chunks = 0, chains = 0, deathSpots = 0, fulls = 0;
    for (auto& d : plan.drills) {
        std::printf("    %-26s goal %d  x %.0f..%.0f  y %.0f %s | %s\n", d.title.c_str(), d.goal, d.entry.x, d.srcEnd, d.entry.y,
                    d.entry.exact ? "exact" : "guess", d.detail.c_str());
        chunks += d.kind == DrillKind::Chunk;
        chains += d.kind == DrillKind::Chain;
        deathSpots += d.kind == DrillKind::DeathSpot;
        fulls += d.kind == DrillKind::Section;
        CHECK(d.goal >= 1);
        CHECK(d.srcEnd > d.entry.x);
    }
    CHECK(chunks >= 3);
    CHECK(chains >= 1);
    CHECK(deathSpots >= 1);
    CHECK(fulls >= 1);
    CHECK(plan.lockedMicro == 0);

    std::printf("[build drills level]\n");
    auto drillsStr = buildDrillsLevel(*lvl, plan, GenOptions{});
    auto dl = parseLevel(drillsStr, classifyOffline, &err);
    CHECK(dl.has_value());
    if (dl) {
        int sp = 0, trig = 0, grouped = 0;
        for (size_t i = 0; i < dl->rawObjects.size(); ++i) {
            if (dl->rawIds[i] == 31) sp++;
            if (dl->rawIds[i] == 901) trig++;
            if (dl->rawObjects[i].find(",57,") != std::string::npos) grouped++;
        }
        CHECK(sp == (int)plan.drills.size());
        CHECK(trig == 0);
        CHECK(grouped == 0);
        for (size_t i = 0; i < plan.drills.size(); ++i) {
            CHECK(plan.drills[i].newEnd > plan.drills[i].newLead);
            if (i) CHECK(plan.drills[i].newLead > plan.drills[i - 1].newEnd + 1000);
        }
        int wavePortals = 0;
        for (auto id : dl->rawIds) wavePortals += id == 660;
        CHECK(wavePortals >= 1);
        // every gameplay object of a station is the original one, shifted
        for (auto const& d : plan.drills) {
            float dx = d.newLead - d.entry.x;
            int matched = 0, total = 0;
            for (auto const& o : lvl->objects) {
                if (o.x < d.entry.x || o.x > d.srcEnd) continue;
                ++total;
                for (auto const& o2 : dl->objects)
                    if (o2.id == o.id && std::abs(o2.x - (o.x + dx)) < 0.02 && std::abs(o2.y - o.y) < 0.02) {
                        ++matched;
                        break;
                    }
            }
            CHECK(total > 0 && matched == total);
        }
    }
    std::ofstream("/tmp/drills_level.txt") << drillsStr;

    std::printf("[build runs level]\n");
    auto runsStr = buildRunsLevel(*lvl, plan, GenOptions{});
    auto rl = parseLevel(runsStr, classifyOffline, &err);
    CHECK(rl.has_value());
    if (rl) {
        int sp = 0;
        for (auto id : rl->rawIds) sp += id == 31;
        CHECK(sp == (int)plan.runs.size() - 1); // full run has none
        CHECK(rl->targetedGroups.count(5) == 1); // originals untouched
        CHECK(rl->rawObjects.size() >= lvl->rawObjects.size() - 1);
    }

    std::printf("[mastery -> redesign]\n");
    // you finish every drill of the section you die at most -> the coach should stop drilling it hard
    auto h2 = hardest(an2);
    PracticeStats stats;
    stats.at(h2->startX, h2->endX).mastered = 1;
    stats.at(h2->startX, h2->endX).reps = 9;
    auto stats2 = PracticeStats::deserialize(stats.serialize());
    CHECK(stats2.find(h2->startX) && stats2.find(h2->startX)->mastered == 1);
    auto an3 = analyze(*lvl, acfg, &prof2, &stats2);
    auto plan3 = planPractice(*lvl, an3, &prof2, &stats2, pcfg);
    int reviews = 0, deathSpotsAfter = 0;
    for (auto& d : plan3.drills) {
        reviews += d.kind == DrillKind::Review;
        if (d.kind != DrillKind::Review && d.srcStart >= h2->startX - 100 && d.srcStart <= h2->endX) deathSpotsAfter++;
    }
    std::printf("  mastered '%s' -> %d review drill(s), %d other drills left there, drills %zu -> %zu\n", h2->reasons.c_str(),
                reviews, deathSpotsAfter, plan.drills.size(), plan3.drills.size());
    CHECK(deathSpotsAfter == 0);
    CHECK(plan3.drills.size() < plan.drills.size());

    std::printf("[difficulty]\n");
    {
        AnalyzerConfig a = acfg;
        PlanConfig p;
        applyDifficulty(Difficulty::Buffed, a, p);
        auto anB = analyze(*lvl, a, &prof2, nullptr);
        auto planB = planPractice(*lvl, anB, &prof2, nullptr, p);
        int micro = 0, toEnd = 0;
        for (auto& d : planB.drills) micro += d.kind == DrillKind::Chunk || d.kind == DrillKind::Chain;
        for (auto& d : planB.runs) toEnd += d.kind == DrillKind::RunToEnd;
        CHECK(micro == 0);
        CHECK(toEnd == 2);
        for (auto& d : planB.drills)
            if (d.kind == DrillKind::Section) CHECK(d.goal >= 5);
        AnalyzerConfig a2 = acfg;
        PlanConfig p2;
        applyDifficulty(Difficulty::Nerfed, a2, p2);
        auto anN = analyze(*lvl, a2, &prof2, nullptr);
        auto planN = planPractice(*lvl, anN, &prof2, nullptr, p2);
        int microN = 0;
        for (auto& d : planN.drills) microN += d.kind == DrillKind::Chunk;
        CHECK(microN > chunks);
        CHECK(difficultyTimeScale(Difficulty::Nerfed) < 1 && difficultyTimeScale(Difficulty::Buffed) > 1);
        std::printf("  original: %zu drills, buffed: %zu drills, nerfed: %zu drills (%d pieces)\n", plan.drills.size(),
                    planB.drills.size(), planN.drills.size(), microN);
    }

    std::printf("[nerfed / buffed level]\n");
    {
        auto anR = analyze(*lvl, acfg, &prof2, nullptr);
        auto orig = remixLevel(*lvl, anR, &prof2, Difficulty::Original);
        CHECK(orig.removed == 0 && orig.added == 0);

        auto nerf = remixLevel(*lvl, anR, &prof2, Difficulty::Nerfed);
        std::printf("  %s\n", nerf.summary.c_str());
        CHECK(nerf.removed > 0);
        CHECK(nerf.added == 0);
        int dropped = 0;
        bool onlyHazards = true, killerGone = false;
        for (size_t i = 0; i < lvl->raw.size(); ++i) {
            if (!nerf.drop[i]) continue;
            dropped++;
            onlyHazards &= lvl->raw[i].kind == Kind::Hazard; // never a block, orb, pad or portal
            if (std::abs(lvl->raw[i].x - 3600) < 1 && std::abs(lvl->raw[i].y - 105) < 1) killerGone = true;
        }
        CHECK(dropped == nerf.removed + nerf.removedBlocks);
        CHECK(killerGone);
        // removed blocks are never floors under your path (only things hanging over it, or wave floors)
        for (size_t i = 0; i < lvl->raw.size(); ++i) {
            if (!nerf.drop[i] || lvl->raw[i].kind != Kind::Solid) continue;
            auto it = prof2.envelope.find((int)(lvl->raw[i].x / 15));
            bool wave = lvl->raw[i].x > 1600 && lvl->raw[i].x < 3300;
            CHECK(it != prof2.envelope.end() && (lvl->raw[i].y > it->second.hi || wave));
        }
        onlyHazards = true;
        for (size_t i = 0; i < lvl->raw.size(); ++i)
            if (nerf.drop[i]) onlyHazards &= lvl->raw[i].kind == Kind::Hazard || lvl->raw[i].kind == Kind::Solid;
        CHECK(onlyHazards); // never an orb, pad or portal

        auto buff = remixLevel(*lvl, anR, &prof2, Difficulty::Buffed);
        std::printf("  %s\n", buff.summary.c_str());
        CHECK(buff.added > 0);
        CHECK(buff.removed == 0);
        // every added spike stays out of the band your successful runs went through, and doesn't overlap gameplay
        for (auto const& a : buff.add) {
            for (int k = (int)(a.x / 15) - 2; k <= (int)(a.x / 15) + 2; ++k) {
                auto it = prof2.envelope.find(k);
                CHECK(it != prof2.envelope.end());
                if (it == prof2.envelope.end()) continue;
                CHECK(a.y >= it->second.hi + 44 || a.y <= it->second.lo - 44);
            }
            for (auto const& o : lvl->objects) CHECK(!(std::abs(o.x - a.x) < 40 && std::abs(o.y - a.y) < 40));
            CHECK(a.y >= 105);
        }
        // the generated levels carry the changes
        PlanConfig pc;
        auto planR = planPractice(*lvl, anR, &prof2, nullptr, pc);
        GenOptions gn;
        gn.remix = &nerf;
        auto runsN = parseLevel(buildRunsLevel(*lvl, planR, gn), classifyOffline, &err);
        GenOptions gb;
        gb.remix = &buff;
        auto runsB = parseLevel(buildRunsLevel(*lvl, planR, gb), classifyOffline, &err);
        auto runsO = parseLevel(buildRunsLevel(*lvl, planR, GenOptions{}), classifyOffline, &err);
        CHECK(runsN && runsB && runsO);
        if (runsN && runsB && runsO) {
            auto hazards = [](ParsedLevel const& l) {
                int n = 0;
                for (auto& o : l.objects) n += o.kind == Kind::Hazard;
                return n;
            };
            std::printf("  hazards in the level: nerfed %d, original %d, buffed %d\n", hazards(*runsN), hazards(*runsO), hazards(*runsB));
            CHECK(hazards(*runsN) <= hazards(*runsO) - nerf.removed);
            CHECK(hazards(*runsB) == hazards(*runsO) + buff.added);
        }
        auto drillsB = parseLevel(buildDrillsLevel(*lvl, planR, gb), classifyOffline, &err);
        auto drillsO = parseLevel(buildDrillsLevel(*lvl, planR, GenOptions{}), classifyOffline, &err);
        CHECK(drillsB && drillsO && drillsB->objects.size() > drillsO->objects.size());
        // no profile: nerf still thins crowded spots, buff explains it needs your runs
        auto nerf0 = remixLevel(*lvl, an, nullptr, Difficulty::Nerfed);
        auto buff0 = remixLevel(*lvl, an, nullptr, Difficulty::Buffed);
        CHECK(nerf0.removed > 0);
        CHECK(buff0.added == 0 && !buff0.summary.empty());
    }

    std::printf("[session]\n");
    auto cs = CoachSession::fromDrills(plan.drills, CoachSession::Role::Drills, Difficulty::Nerfed, 128, "Name | weird; chars,", lvl->maxX);
    auto cs2 = CoachSession::deserialize(cs.serialize());
    CHECK(cs2.has_value());
    if (cs2) {
        CHECK(cs2->items.size() == cs.items.size());
        CHECK(cs2->difficulty == Difficulty::Nerfed);
        CHECK(cs2->sourceName == cs.sourceName);
        for (size_t i = 0; i < cs.items.size(); ++i) {
            CHECK(cs2->items[i].title == cs.items[i].title);
            CHECK(cs2->items[i].kind == cs.items[i].kind);
            CHECK(cs2->items[i].state.mode == cs.items[i].state.mode);
            CHECK(std::abs(cs2->items[i].leadX - cs.items[i].leadX) < 0.01);
            CHECK(std::abs(cs2->items[i].srcEnd - cs.items[i].srcEnd) < 0.01);
        }
    }
    auto rs = CoachSession::fromDrills(plan.runs, CoachSession::Role::Runs, Difficulty::Original, 128, "x", lvl->maxX);
    CHECK(rs.items.back().fullRun);
    CHECK(!CoachSession::deserialize("junk").has_value());

    std::printf("[text + edge cases]\n");
    for (std::string t : {"1. S2 piece 1/3", "wave mini 2x, 12 orbs, you died here 40x", "a", "?>?>~~"}) {
        auto enc = encodeTextObjectString(t);
        CHECK(enc.find_first_of("+/=-_") == std::string::npos);
    }
    CHECK(!parseLevel("", classifyOffline, &err).has_value());
    auto junk = parseLevel("kA2,abc;1,xx,2,yy,3,zz;1;,,,;1,8,2,1e40,3,5;1,8,2,-500,3,105;", classifyOffline, &err);
    CHECK(junk.has_value());
    if (junk) {
        auto a = analyze(*junk, acfg, nullptr, nullptr);
        auto p = planPractice(*junk, a, nullptr, nullptr, pcfg);
        buildDrillsLevel(*junk, p, GenOptions{});
        buildRunsLevel(*junk, p, GenOptions{});
    }
    CHECK(Profile::deserialize("garbage").attempts.empty());
    {
        std::string big = "kA2,0;";
        for (int i = 0; i < 200000; ++i) big += obj(i % 7 == 0 ? 8 : 1, 15 + i * 3.f, 105 + (i % 10) * 30);
        auto bl = parseLevel(big, classifyOffline, &err);
        CHECK(bl.has_value());
        if (bl) {
            auto a = analyze(*bl, AnalyzerConfig{}, nullptr, nullptr);
            auto p = planPractice(*bl, a, nullptr, nullptr, pcfg);
            CHECK(!buildRunsLevel(*bl, p, GenOptions{}).empty());
        }
    }

    if (failures) {
        std::printf("\n%d CHECK(S) FAILED\n", failures);
        return 1;
    }
    std::printf("\nALL TESTS PASSED\n");
    return 0;
}
