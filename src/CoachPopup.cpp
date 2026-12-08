#include "CoachPopup.hpp"

#include "GameBridge.hpp"

#include <Geode/ui/Notification.hpp>

using namespace geode::prelude;

static constexpr float POPUP_W = 380.f;
static constexpr float POPUP_H = 260.f;

// keeps only the digits of whatever was pasted, e.g. "ID: 128 " -> "128"
static std::string digitsOnly(std::string const& s) {
    std::string out;
    for (char c : s) {
        if (c >= '0' && c <= '9') out += c;
        else if (!out.empty()) break; // stop at the first non-digit after the number
    }
    if (out.size() > 10) out.resize(10);
    return out;
}

CoachPopup* CoachPopup::create(int presetLevelID, GJGameLevel* loaded) {
    auto ret = new CoachPopup();
    if (ret->init(presetLevelID, loaded)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

CoachPopup::~CoachPopup() {
    this->releaseDownloadDelegate();
}

static CCMenuItemSpriteExtra* makeButton(char const* text, CCObject* target, SEL_MenuHandler cb, float scale = .7f,
                                         char const* bg = "GJ_button_01.png") {
    auto spr = ButtonSprite::create(text, "goldFont.fnt", bg, scale);
    return CCMenuItemSpriteExtra::create(spr, target, cb);
}

bool CoachPopup::init(int presetLevelID, GJGameLevel* loaded) {
    if (!Popup::init(POPUP_W, POPUP_H)) return false;
    m_loaded = loaded;
    this->setTitle("Practice Coach");

    m_sections = std::clamp(Mod::get()->getSavedValue<int>("popup-sections", 5), 1, 10);
    m_lengthSeconds = std::clamp(Mod::get()->getSavedValue<int>("popup-length", 4), 2, 10);

    auto const center = m_size.width / 2;

    auto info = CCLabelBMFont::create(
        "Paste the ID of the level you want to practice.\n"
        "The coach downloads it, finds the hardest parts and\n"
        "builds a practice copy in My Levels.",
        "chatFont.fnt");
    info->setScale(.6f);
    info->setAlignment(kCCTextAlignmentCenter);
    info->setPosition({center, m_size.height - 60});
    m_mainLayer->addChild(info);

    m_input = TextInput::create(170.f, "Level ID");
    m_input->setCommonFilter(CommonFilter::Uint);
    m_input->setMaxCharCount(10);
    m_input->setPosition({center - 40, m_size.height - 105});
    m_mainLayer->addChild(m_input);

    std::string preset;
    if (presetLevelID > 0) preset = std::to_string(presetLevelID);
    else preset = digitsOnly(utils::clipboard::read());
    if (!preset.empty()) m_input->setString(preset);

    auto pasteBtn = makeButton("Paste", this, menu_selector(CoachPopup::onPaste), .6f, "GJ_button_04.png");
    pasteBtn->setPosition({center + 95, m_size.height - 105});
    m_buttonMenu->addChild(pasteBtn);

    // options: number of sections and their length
    auto makeArrow = [&](bool right, SEL_MenuHandler cb, CCPoint pos) {
        auto spr = CCSprite::createWithSpriteFrameName("edit_leftBtn_001.png");
        if (right) spr->setFlipX(true);
        spr->setScale(.9f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
        btn->setPosition(pos);
        m_buttonMenu->addChild(btn);
    };
    float optY = m_size.height - 150;
    m_sectionsLabel = CCLabelBMFont::create("", "bigFont.fnt");
    m_sectionsLabel->setScale(.4f);
    m_sectionsLabel->setPosition({center - 95, optY});
    m_mainLayer->addChild(m_sectionsLabel);
    makeArrow(false, menu_selector(CoachPopup::onSectionsDown), {center - 160, optY});
    makeArrow(true, menu_selector(CoachPopup::onSectionsUp), {center - 30, optY});

    m_lengthLabel = CCLabelBMFont::create("", "bigFont.fnt");
    m_lengthLabel->setScale(.4f);
    m_lengthLabel->setPosition({center + 95, optY});
    m_mainLayer->addChild(m_lengthLabel);
    makeArrow(false, menu_selector(CoachPopup::onLengthDown), {center + 30, optY});
    makeArrow(true, menu_selector(CoachPopup::onLengthUp), {center + 160, optY});
    this->updateOptionLabels();

    m_status = CCLabelBMFont::create("", "chatFont.fnt");
    m_status->setScale(.55f);
    m_status->setAlignment(kCCTextAlignmentCenter);
    m_status->setPosition({center, 72});
    m_mainLayer->addChild(m_status);

    m_createBtn = makeButton("Create practice level", this, menu_selector(CoachPopup::onCreate), .7f);
    m_createBtn->setPosition({center, 30});
    m_buttonMenu->addChild(m_createBtn);

    m_openBtn = makeButton("Open it", this, menu_selector(CoachPopup::onOpen), .7f, "GJ_button_02.png");
    m_openBtn->setPosition({center, 30});
    m_openBtn->setVisible(false);
    m_buttonMenu->addChild(m_openBtn);

    if (preset.empty()) this->setStatus("Copy a level ID, then press Paste.");
    else this->setStatus("Ready. Press Create when the ID is right.");
    return true;
}

void CoachPopup::updateOptionLabels() {
    m_sectionsLabel->setString(fmt::format("{} sections", m_sections).c_str());
    m_lengthLabel->setString(fmt::format("{}s each", m_lengthSeconds).c_str());
    Mod::get()->setSavedValue<int>("popup-sections", m_sections);
    Mod::get()->setSavedValue<int>("popup-length", m_lengthSeconds);
}

void CoachPopup::onSectionsDown(CCObject*) {
    if (m_busy) return;
    m_sections = std::max(1, m_sections - 1);
    this->updateOptionLabels();
}
void CoachPopup::onSectionsUp(CCObject*) {
    if (m_busy) return;
    m_sections = std::min(10, m_sections + 1);
    this->updateOptionLabels();
}
void CoachPopup::onLengthDown(CCObject*) {
    if (m_busy) return;
    m_lengthSeconds = std::max(2, m_lengthSeconds - 1);
    this->updateOptionLabels();
}
void CoachPopup::onLengthUp(CCObject*) {
    if (m_busy) return;
    m_lengthSeconds = std::min(10, m_lengthSeconds + 1);
    this->updateOptionLabels();
}

void CoachPopup::setStatus(std::string const& text, ccColor3B color) {
    m_status->setString(text.c_str());
    m_status->setColor(color);
}

void CoachPopup::setBusy(bool busy) {
    m_busy = busy;
    m_createBtn->setEnabled(!busy);
    m_createBtn->setOpacity(busy ? 120 : 255);
}

void CoachPopup::onPaste(CCObject*) {
    if (m_busy) return;
    auto digits = digitsOnly(utils::clipboard::read());
    if (digits.empty()) {
        this->setStatus("Your clipboard has no level ID in it.", {255, 120, 120});
        return;
    }
    m_input->setString(digits);
    this->setStatus("Pasted. Press Create.");
}

void CoachPopup::onCreate(CCObject*) {
    if (m_busy) return;
    auto text = digitsOnly(m_input->getString());
    long long id = text.empty() ? 0 : std::atoll(text.c_str());
    if (id <= 0 || id > 2000000000) {
        this->setStatus("That isn't a valid level ID.", {255, 120, 120});
        return;
    }
    m_openBtn->setVisible(false);
    m_createBtn->setVisible(true);
    this->setBusy(true);

    // already have this level's data (opened from its level page)? skip the download
    if (m_loaded && m_loaded->m_levelID.value() == id && !m_loaded->m_levelString.empty()) {
        this->setStatus(fmt::format("Got \"{}\". The coach is studying the level...", m_loaded->m_levelName), {255, 230, 120});
        Ref<CoachPopup> self = this;
        Ref<GJGameLevel> lvl = m_loaded;
        Loader::get()->queueInMainThread([self, lvl] {
            self->process(lvl);
        });
        return;
    }

    m_pendingID = static_cast<int>(id);
    this->setStatus(fmt::format("Downloading level {}...", m_pendingID), {255, 230, 120});

    auto glm = GameLevelManager::sharedState();
    if (glm->m_levelDownloadDelegate != static_cast<LevelDownloadDelegate*>(this)) {
        m_prevDelegate = glm->m_levelDownloadDelegate;
    }
    glm->m_levelDownloadDelegate = this;
    glm->downloadLevel(m_pendingID, false, 0);
    this->unschedule(schedule_selector(CoachPopup::onTimeout));
    this->scheduleOnce(schedule_selector(CoachPopup::onTimeout), 20.f);
}

void CoachPopup::releaseDownloadDelegate() {
    // give the download callback back to whoever had it before (e.g. the level page underneath)
    auto glm = GameLevelManager::sharedState();
    if (glm && glm->m_levelDownloadDelegate == static_cast<LevelDownloadDelegate*>(this)) {
        glm->m_levelDownloadDelegate = m_prevDelegate;
    }
    m_prevDelegate = nullptr;
}

void CoachPopup::onTimeout(float) {
    if (!m_busy || m_pendingID == 0) return;
    this->releaseDownloadDelegate();
    m_pendingID = 0;
    this->setBusy(false);
    this->setStatus("The servers didn't answer. Check your internet\nand try again.", {255, 120, 120});
}

void CoachPopup::levelDownloadFailed(int response) {
    auto prev = m_prevDelegate;
    this->releaseDownloadDelegate();
    if (m_pendingID == 0) {
        // not our download: pass it on
        if (prev) prev->levelDownloadFailed(response);
        return;
    }
    this->unschedule(schedule_selector(CoachPopup::onTimeout));
    int id = m_pendingID;
    m_pendingID = 0;
    this->setBusy(false);
    this->setStatus(fmt::format("Couldn't download level {} (error {}).\nCheck the ID - deleted or unlisted levels can't be found.", id, response),
                    {255, 120, 120});
}

void CoachPopup::levelDownloadFinished(GJGameLevel* level) {
    auto prev = m_prevDelegate;
    if (!level || m_pendingID == 0 || level->m_levelID.value() != m_pendingID) {
        // someone else's download (e.g. the level page loading): pass it on, keep waiting for ours
        if (prev) prev->levelDownloadFinished(level);
        return;
    }
    this->releaseDownloadDelegate();
    // the page underneath may have been waiting for this same level too
    if (prev) prev->levelDownloadFinished(level);
    this->unschedule(schedule_selector(CoachPopup::onTimeout));
    m_pendingID = 0;
    this->setStatus(fmt::format("Got \"{}\". The coach is studying the level...", level->m_levelName), {255, 230, 120});
    // let the status text show for a frame before the (possibly heavy) analysis runs
    Ref<CoachPopup> self = this;
    Ref<GJGameLevel> lvl = level;
    Loader::get()->queueInMainThread([self, lvl] {
        self->process(lvl);
    });
}

void CoachPopup::process(GJGameLevel* level) {
    using namespace pcoach;
    auto fail = [this](std::string const& msg) {
        this->setBusy(false);
        this->setStatus(msg, {255, 120, 120});
    };
    int sourceID = level->m_levelID.value();

    std::string err;
    auto plain = bridge::decompressLevelString(level->m_levelString, &err);
    if (!plain) return fail(err);

    auto parsed = parseLevel(*plain, bridge::classify, &err);
    if (!parsed) return fail(err);
    if (parsed->platformer) {
        return fail("This is a platformer level. The coach only works on\nnormal levels that go left to right.");
    }

    AnalyzerConfig cfg;
    cfg.maxSections = m_sections;
    cfg.sectionSeconds = static_cast<float>(m_lengthSeconds);
    cfg.leadSeconds = static_cast<float>(Mod::get()->getSettingValue<double>("lead-seconds"));

    auto rec = bridge::loadRecording(sourceID);
    auto analysis = analyze(*parsed, cfg, rec.empty() ? nullptr : &rec);
    if (analysis.sections.empty()) {
        return fail("The coach didn't find any gameplay to practice\nin this level.");
    }

    GenOptions gen;
    gen.addLabels = Mod::get()->getSettingValue<bool>("labels");
    auto practiceString = buildPracticeLevelString(*parsed, analysis, gen);

    auto glm = GameLevelManager::sharedState();
    GJGameLevel* created = glm->createNewLevel();
    if (!created) return fail("GD couldn't create a new level.");
    // same steps GD uses when you copy a level: song, settings, length, capacity, ...
    created->copyLevelInfo(level);
    std::string name = "Practice " + std::string(level->m_levelName);
    if (name.size() > 20) name.resize(20);
    created->m_levelName = name;
    created->m_levelString = bridge::compressLevelString(practiceString);
    created->m_originalLevel = sourceID;
    LocalLevelManager::sharedState()->save(false);
    m_created = created;

    CoachSession session;
    session.sourceLevelID = sourceID;
    session.sourceName = level->m_levelName;
    for (auto const& s : analysis.sections) {
        session.sections.push_back({s.leadX, s.endX, s.spawnY, s.rank, s.reasons, s.state});
    }
    bridge::saveSession(session);

    int recorded = 0;
    for (auto const& s : analysis.sections) recorded += s.fromRecording ? 1 : 0;
    std::string hardest;
    for (size_t i = 0; i < analysis.sections.size(); ++i) {
        if (analysis.sections[i].rank == 1) {
            hardest = fmt::format("Hardest: section {} ({})", i + 1, analysis.sections[i].reasons);
            if (hardest.size() > 60) hardest = hardest.substr(0, 57) + "...";
        }
    }
    this->setBusy(false);
    m_createBtn->setVisible(false);
    m_openBtn->setVisible(true);
    this->setStatus(fmt::format("Made \"{}\" with {} sections.\n{}\n{}", name, analysis.sections.size(), hardest,
                                recorded > 0 ? "Start positions use your recorded runs." :
                                               "Tip: play the real level once so start positions are exact."),
                    {120, 255, 120});
    Notification::create("Practice level created", NotificationIcon::Success)->show();
}

void CoachPopup::onOpen(CCObject*) {
    if (!m_created) return;
    Ref<GJGameLevel> level = m_created;
    this->onClose(nullptr);
    // 2 = "came from My Levels", so the back button in the level page goes to the right place
    GameManager::sharedState()->m_sceneEnum = 2;
    CCDirector::sharedDirector()->replaceScene(CCTransitionFade::create(.5f, EditLevelLayer::scene(level)));
}

void CoachPopup::onClose(CCObject* sender) {
    this->releaseDownloadDelegate();
    this->unschedule(schedule_selector(CoachPopup::onTimeout));
    Popup::onClose(sender);
}
