// "Paste a level ID" popup: downloads the level from the GD servers, runs the coach and
// creates the practice level in My Levels.
#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

class CoachPopup : public geode::Popup, public LevelDownloadDelegate {
public:
    // presetLevelID > 0 fills the ID box. `loaded` (optional) is a level that is already downloaded
    // (the level page you came from), so it doesn't need to be downloaded again.
    static CoachPopup* create(int presetLevelID, GJGameLevel* loaded = nullptr);

    void onClose(cocos2d::CCObject* sender) override;

    // LevelDownloadDelegate
    void levelDownloadFinished(GJGameLevel* level) override;
    void levelDownloadFailed(int response) override;

protected:
    bool init(int presetLevelID, GJGameLevel* loaded);
    ~CoachPopup() override;

    void onPaste(cocos2d::CCObject*);
    void onCreate(cocos2d::CCObject*);
    void onOpen(cocos2d::CCObject*);
    void onOpenRuns(cocos2d::CCObject*);
    void onReport(cocos2d::CCObject*);
    void openLevel(GJGameLevel* level);
    void onSectionsDown(cocos2d::CCObject*);
    void onSectionsUp(cocos2d::CCObject*);
    void onLengthDown(cocos2d::CCObject*);
    void onLengthUp(cocos2d::CCObject*);
    void onTimeout(float);

    void setStatus(std::string const& text, cocos2d::ccColor3B color = {255, 255, 255});
    void setBusy(bool busy);
    void updateOptionLabels();
    void releaseDownloadDelegate();
    void process(GJGameLevel* level);
    void buildFromCache(int id, std::string const& name, GJGameLevel* info);

    geode::TextInput* m_input = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    cocos2d::CCLabelBMFont* m_sectionsLabel = nullptr;
    cocos2d::CCLabelBMFont* m_lengthLabel = nullptr;
    CCMenuItemSpriteExtra* m_createBtn = nullptr;
    CCMenuItemSpriteExtra* m_openBtn = nullptr;
    CCMenuItemSpriteExtra* m_openRunsBtn = nullptr;

    int m_pendingID = 0;
    LevelDownloadDelegate* m_prevDelegate = nullptr;
    geode::Ref<GJGameLevel> m_loaded = nullptr;
    int m_sections = 5;
    int m_lengthSeconds = 4;
    bool m_busy = false;
    geode::Ref<GJGameLevel> m_created = nullptr;
    geode::Ref<GJGameLevel> m_createdRuns = nullptr;
    int m_lastID = 0;
};
