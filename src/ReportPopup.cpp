#include "ReportPopup.hpp"

#include "GameBridge.hpp"

#include <Geode/utils/file.hpp>

using namespace geode::prelude;
using namespace pcoach;

CoachReportPopup* CoachReportPopup::create(int levelID) {
    auto ret = new CoachReportPopup();
    if (ret->init(levelID)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

static CCLabelBMFont* addText(CCNode* parent, std::string const& text, CCPoint pos, float scale, ccColor3B color = {255, 255, 255},
                              char const* font = "chatFont.fnt") {
    auto label = CCLabelBMFont::create(text.c_str(), font);
    label->setScale(scale);
    label->setColor(color);
    label->setPosition(pos);
    parent->addChild(label);
    return label;
}

bool CoachReportPopup::init(int levelID) {
    if (!Popup::init(420.f, 280.f)) return false;
    this->setTitle("Coach Report");
    float cx = m_size.width / 2;

    auto profile = bridge::loadProfile(levelID);
    auto stats = bridge::loadStats(levelID);
    auto session = bridge::loadSession(levelID, CoachSession::Role::Runs);
    std::string name = session ? session->sourceName : std::to_string(levelID);
    float length = profile.levelLength > 0 ? profile.levelLength : (session ? session->levelLength : 0);

    addText(m_mainLayer, fmt::format("{} (ID {})", name, levelID), {cx, m_size.height - 45}, .6f, {255, 230, 120}, "goldFont.fnt");

    if (profile.empty()) {
        addText(m_mainLayer,
                "No attempts recorded yet.\n\nPlay the real level (normal or practice mode) and the coach\n"
                "learns where you die, how far you get and how you click.\nThen create the practice set again to use it.",
                {cx, m_size.height / 2}, .55f);
        return true;
    }

    auto pct = [&](float x) { return length > 0 ? std::clamp(static_cast<int>(x / length * 100), 0, 100) : 0; };
    int reps = 0, mastered = 0, practiceDeaths = 0;
    for (auto const& [k, st] : stats.sections) {
        reps += st.reps;
        practiceDeaths += st.deaths;
        mastered += st.mastered > 0 ? 1 : 0;
    }
    addText(m_mainLayer,
            fmt::format("Attempts: {}    Runs from 0%: {}    Best from 0%: {}%", profile.totalAttempts, profile.fromZeroRuns,
                        pct(profile.bestFromZero)),
            {cx, m_size.height - 68}, .55f);
    addText(m_mainLayer, fmt::format("Practice: {} clean runs, {} deaths, {} sections mastered", reps, practiceDeaths, mastered),
            {cx, m_size.height - 84}, .55f);

    // where you die, 0% .. 100%
    constexpr int BARS = 50;
    float w = 360, h = 60, x0 = cx - w / 2, y0 = m_size.height - 170;
    int buckets[BARS] = {};
    int maxB = 0;
    for (auto const& [k, c] : profile.rec.deaths) {
        int b = std::clamp(pct(k * 30.f + 15.f) * BARS / 101, 0, BARS - 1);
        buckets[b] += c;
        maxB = std::max(maxB, buckets[b]);
    }
    auto bg = CCLayerColor::create({0, 0, 0, 90}, w, h);
    bg->setPosition({x0, y0});
    m_mainLayer->addChild(bg);
    for (int i = 0; i < BARS && maxB > 0; ++i) {
        if (!buckets[i]) continue;
        float bh = std::max(2.f, h * buckets[i] / maxB);
        auto bar = CCLayerColor::create({255, 80, 80, 230}, w / BARS - 1, bh);
        bar->setPosition({x0 + i * (w / BARS), y0});
        m_mainLayer->addChild(bar);
    }
    if (profile.bestFromZero > 0) { // your best run from 0%
        auto best = CCLayerColor::create({120, 255, 120, 255}, 2, h + 6);
        best->setPosition({x0 + w * pct(profile.bestFromZero) / 100.f - 1, y0 - 3});
        m_mainLayer->addChild(best);
    }
    addText(m_mainLayer, "0%", {x0, y0 - 9}, .45f);
    addText(m_mainLayer, "100%", {x0 + w, y0 - 9}, .45f);
    addText(m_mainLayer, "where you die (green = your best from 0%)", {cx, y0 + h + 8}, .45f, {200, 200, 200});

    // what the coach noticed
    std::vector<std::string> lines;
    std::string err;
    // timing insights need the level's layout (speed portals); it was saved when the practice set was made
    if (bridge::hasOriginal(levelID)) {
        auto raw = file::readString(Mod::get()->getSaveDir().join("originals").join(fmt::format("{}.txt", levelID)));
        if (raw) {
            if (auto plain = bridge::decompressLevelString(raw.unwrap(), &err)) {
                if (auto lvl = parseLevel(*plain, bridge::classify, &err)) {
                    for (auto const& ins : timingInsights(*lvl, profile, 3)) lines.push_back(ins.text);
                }
            }
        }
    }
    if (lines.empty()) {
        std::vector<std::pair<int, int>> spots(profile.rec.deaths.begin(), profile.rec.deaths.end());
        std::sort(spots.begin(), spots.end(), [](auto& a, auto& b) { return a.second > b.second; });
        for (size_t i = 0; i < spots.size() && i < 3; ++i)
            lines.push_back(fmt::format("{}%: you died here {} times.", pct(spots[i].first * 30.f + 15.f), spots[i].second));
        if (!lines.empty()) lines.push_back("(timing tips appear after a few more runs past these spots)");
    }
    float y = y0 - 30;
    for (auto const& l : lines) {
        addText(m_mainLayer, l, {cx, y}, .5f, {255, 255, 200});
        y -= 15;
    }
    return true;
}
