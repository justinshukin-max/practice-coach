#include "DifficultyPopup.hpp"

using namespace geode::prelude;
using namespace pcoach;

DifficultyPopup* DifficultyPopup::create(Difficulty current, Callback callback) {
    auto ret = new DifficultyPopup();
    if (ret->init(current, std::move(callback))) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool DifficultyPopup::init(Difficulty current, Callback callback) {
    if (!Popup::init(400.f, 250.f)) return false;
    m_callback = std::move(callback);
    this->setTitle("How do you want to practice?");
    float cx = m_size.width / 2;

    struct Choice {
        Difficulty d;
        char const* name;
        char const* bg;
        char const* text;
    };
    Choice choices[] = {
        {Difficulty::Nerfed, "Nerfed", "GJ_button_01.png",
         "removes the spikes that kill you most + ones by your path, 80% speed, smaller pieces"},
        {Difficulty::Original, "Original", "GJ_button_02.png", "the level exactly as it is, normal speed"},
        {Difficulty::Buffed, "Buffed", "GJ_button_06.png",
         "adds spikes tight around your path, 110% speed, full sections, more clean runs"},
    };
    float y = m_size.height - 75;
    for (auto const& c : choices) {
        auto spr = ButtonSprite::create(c.name, "goldFont.fnt", c.bg, .8f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(DifficultyPopup::onPick));
        btn->setTag(static_cast<int>(c.d));
        btn->setPosition({70, y});
        m_buttonMenu->addChild(btn);
        auto label = CCLabelBMFont::create(c.text, "chatFont.fnt");
        label->setScale(.5f);
        label->setAnchorPoint({0, .5f});
        label->setPosition({125, y});
        label->setWidth(260 / .5f);
        if (c.d == current) label->setColor({120, 255, 120});
        m_mainLayer->addChild(label);
        y -= 55;
    }
    auto note = CCLabelBMFont::create("Nerfed only removes hazards; Buffed only adds them where your runs prove it's possible.", "chatFont.fnt");
    note->setScale(.45f);
    note->setColor({200, 200, 200});
    note->setPosition({cx, 22});
    m_mainLayer->addChild(note);
    return true;
}

void DifficultyPopup::onPick(CCObject* sender) {
    auto d = static_cast<Difficulty>(std::clamp(static_cast<CCNode*>(sender)->getTag(), 0, 2));
    auto cb = std::move(m_callback);
    m_callback = nullptr;
    this->onClose(nullptr);
    if (cb) cb(d);
}
