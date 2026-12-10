#include <Geode/Geode.hpp>
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/ChanceTriggerGameObject.hpp>
#include <Geode/binding/EffectGameObject.hpp>
#include <Geode/binding/EnhancedTriggerObject.hpp>
#include <Geode/binding/GameObject.hpp>
#include <Geode/binding/ItemTriggerGameObject.hpp>
#include <Geode/binding/LabelGameObject.hpp>
#include <Geode/binding/LevelEditorLayer.hpp>
#include <Geode/binding/SpawnTriggerGameObject.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace {
constexpr int itemEdit = 3619;
constexpr int itemCompare = 3620;
constexpr int pulse = 1006;

struct Query {
    bool item;
    int id;
};

// The binding declares a ten-slot inline array. GD allocates extra slots
// when needed, with m_groupCount giving the live size of the group list.
void forEachGroup(GameObject* object, auto&& visit) {
    if (!object->m_groups) return;
    auto* groups = object->m_groups->data();
    for (int i = 0; i < object->m_groupCount; ++i) {
        if (groups[i] > 0) visit(groups[i]);
    }
}

void forEachGroupReference(GameObject* object, auto&& visit) {
    auto* effect = typeinfo_cast<EffectGameObject*>(object);
    if (!effect) return;

    auto add = [&](int id) {
        if (id > 0) visit(id);
    };
    // Item Edit stores its output Item ID in the shared target field.
    // Pulse uses that field for either a color channel or a group.
    if (object->m_objectID != itemEdit && !effect->m_targetControlID &&
        (object->m_objectID != pulse || effect->m_pulseTargetType == 1)) {
        add(effect->m_targetGroupID);
    }
    add(effect->m_centerGroupID);
    add(effect->m_targetModCenterID);
    add(effect->m_rotationTargetID);

    if (auto* chance = typeinfo_cast<ChanceTriggerGameObject*>(object)) {
        for (auto const& entry : chance->m_chanceObjects) add(entry.m_groupID);
    }
    if (auto* enhanced = typeinfo_cast<EnhancedTriggerObject*>(object)) {
        add(enhanced->m_minXID);
        add(enhanced->m_minYID);
        add(enhanced->m_maxXID);
        add(enhanced->m_maxYID);
    }
}

bool matchesItem(GameObject* object, int id) {
    auto* effect = typeinfo_cast<EffectGameObject*>(object);
    if (!effect) return false;

    if (auto* label = typeinfo_cast<LabelGameObject*>(object)) {
        return !label->m_isTimeCounter && label->m_itemID == id;
    }
    if (object->m_objectID == itemEdit || object->m_objectID == itemCompare) {
        auto* item = typeinfo_cast<ItemTriggerGameObject*>(effect);
        if (!item) return false;
        // Mode 1 is Item. Other modes include timers and level statistics.
        return (item->m_item1Mode == 1 && item->m_itemID == id) ||
               (item->m_item2Mode == 1 && item->m_itemID2 == id) ||
               (object->m_objectID == itemEdit && item->m_targetItemMode == 1 &&
                item->m_targetGroupID == id);
    }
    if (object->m_objectID == 3641) {
        auto* persistent = typeinfo_cast<ItemTriggerGameObject*>(effect);
        if (persistent && persistent->m_timer) return false;
    }
    // Collision uses the same storage for Block IDs. Timer and Time Control
    // also have a separate ID namespace.
    switch (object->m_objectID) {
        case 1815: // Collision
        case 1816: // Collision Block
        case 3609: // Instant Collision
        case 3614: // Timer
        case 3615: // Time Event
        case 3617: // Time Control
        case 3640: // Collision State Block
            return false;
        default:
            return effect->m_itemID == id || effect->m_itemID2 == id;
    }
}

bool matchesGroup(GameObject* object, int id) {
    bool match = false;
    auto check = [&](int value) { match |= value == id; };
    forEachGroup(object, check);
    if (match) return true;
    forEachGroupReference(object, check);
    if (auto* spawn = typeinfo_cast<SpawnTriggerGameObject*>(object)) {
        for (auto const& remap : spawn->m_remapObjects) {
            check(remap.m_groupID);
            check(remap.m_chance);
        }
    }
    return match;
}

void drawArrow(CCDrawNode* draw, CCPoint from, CCPoint to, CCRect view, float scale) {
    // The elbow shares X with the destination and Y with the trigger.
    CCPoint elbow{to.x, from.y};
    auto line = [&](CCPoint a, CCPoint b) {
        float left = std::min(a.x, b.x);
        float right = std::max(a.x, b.x);
        float bottom = std::min(a.y, b.y);
        float top = std::max(a.y, b.y);
        if (right < view.getMinX() || left > view.getMaxX() ||
            top < view.getMinY() || bottom > view.getMaxY() || a.equals(b)) return;
        draw->drawSegment(a, b, 0.7f / scale, {0.20f, 0.90f, 1.f, 0.70f});
    };
    line(from, elbow);
    line(elbow, to);
    if (!view.containsPoint(to) || from.equals(to)) return;

    CCPoint lastStart = elbow.equals(to) ? from : elbow;
    CCPoint delta = to - lastStart;
    float length = delta.getLength();
    if (length <= 0.f) return;
    auto direction = delta * (1.f / length);
    CCPoint normal{-direction.y, direction.x};
    float depth = std::min(length, 6.f / scale);
    auto base = to - direction * depth;
    line(base + normal * (depth * .55f), to);
    line(base - normal * (depth * .55f), to);
}
}

class $modify(IDConnectionLayer, LevelEditorLayer) {
    struct Fields {
        CCDrawNode* arrows = nullptr;
        bool enabled = false;
        float untilRefresh = 0.f;
    };

    void setConnections(bool enabled) {
        m_fields->enabled = enabled;
        m_fields->untilRefresh = 0.f;
        if (m_fields->arrows) m_fields->arrows->setVisible(false);
        Mod::get()->setSavedValue("show-connections", enabled);
    }

    void updateEditor(float dt) {
        LevelEditorLayer::updateEditor(dt);
        if (!m_fields->enabled) return;
        if (m_playbackMode != PlaybackMode::Not || !m_objectLayer) {
            if (m_fields->arrows) m_fields->arrows->setVisible(false);
            m_fields->untilRefresh = 0.f;
            return;
        }
        m_fields->untilRefresh -= dt;
        if (m_fields->untilRefresh > 0.f) return;
        m_fields->untilRefresh = .15f;
        redrawConnections();
    }

    void redrawConnections() {
        if (!m_fields->arrows) {
            m_fields->arrows = CCDrawNode::create();
            m_fields->arrows->setID("connection-arrows"_spr);
            m_objectLayer->addChild(m_fields->arrows, 10000);
        }
        auto* draw = m_fields->arrows;
        draw->clear();
        draw->setVisible(true);

        auto* objects = getAllObjects();
        if (!objects) return;
        auto size = CCDirector::sharedDirector()->getWinSize();
        auto a = m_objectLayer->convertToNodeSpace({0.f, 0.f});
        auto b = m_objectLayer->convertToNodeSpace({size.width, size.height});
        float scale = size.width / std::max(1.f, std::abs(b.x - a.x));
        CCRect view{
            std::min(a.x, b.x), std::min(a.y, b.y),
            std::abs(b.x - a.x), std::abs(b.y - a.y)
        };

        struct Connection {
            GameObject* source;
            int group;
        };
        std::vector<Connection> connections;
        struct GroupMembers {
            std::vector<GameObject*> all;
            std::vector<GameObject*> onScreen;
        };
        std::unordered_map<int, GroupMembers> members;
        auto visibleLayer = [&](GameObject* object) {
            return m_currentLayer < 0 || object->m_editorLayer == m_currentLayer ||
                   object->m_editorLayer2 == m_currentLayer;
        };
        for (auto* object : CCArrayExt<GameObject*>(objects)) {
            if (!visibleLayer(object)) continue;
            auto start = connections.size();
            forEachGroupReference(object, [&](int group) {
                auto existing = std::find_if(connections.begin() + start, connections.end(),
                    [&](Connection const& connection) { return connection.group == group; });
                if (existing != connections.end()) return;
                connections.push_back({object, group});
                members.try_emplace(group);
            });
        }
        if (connections.empty()) return;

        for (auto* object : CCArrayExt<GameObject*>(objects)) {
            if (!visibleLayer(object)) continue;
            bool onScreen = view.containsPoint(object->getPosition());
            forEachGroup(object, [&](int group) {
                if (auto found = members.find(group); found != members.end()) {
                    found->second.all.push_back(object);
                    if (onScreen) found->second.onScreen.push_back(object);
                }
            });
        }
        unsigned visibleLinks = 0;
        for (auto const& [source, group] : connections) {
            auto from = source->getPosition();
            auto const& groupMembers = members.at(group);
            auto const& targets = view.containsPoint(from) ? groupMembers.all : groupMembers.onScreen;
            for (auto* target : targets) {
                auto to = target->getPosition();
                if (source == target || from.equals(to)) continue;
                if (visibleLinks >= 2000) return;
                drawArrow(draw, from, to, view, scale);
                ++visibleLinks;
            }
        }
    }
};

class FinderPopup : public Popup {
public:
    static FinderPopup* create(std::optional<Query> query, Function<bool(Query)> search,
                               Function<void(bool)> toggleConnections) {
        auto* popup = new FinderPopup;
        if (popup->initFinder(query, std::move(search), std::move(toggleConnections))) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

private:
    TextInput* m_input = nullptr;
    CCLabelBMFont* m_status = nullptr;
    Function<bool(Query)> m_search;
    Function<void(bool)> m_toggleConnections;
    bool m_connections = false;

    bool initFinder(std::optional<Query> query, Function<bool(Query)> search,
                    Function<void(bool)> toggleConnections) {
        if (!Popup::init(290.f, 174.f)) return false;
        setTitle("Editor ID Finder");
        m_search = std::move(search);
        m_toggleConnections = std::move(toggleConnections);
        m_connections = Mod::get()->getSavedValue<bool>("show-connections", false);

        m_input = TextInput::create(128.f, "ID");
        m_input->setFilter("0123456789");
        if (query) m_input->setString(std::to_string(query->id));
        m_input->setPosition({145.f, 117.f});
        m_mainLayer->addChild(m_input);

        auto addSearch = [&](char const* label, float x, int tag) {
            auto* button = CCMenuItemSpriteExtra::create(ButtonSprite::create(label, .67f),
                this, menu_selector(FinderPopup::onSearch));
            button->setTag(tag);
            m_buttonMenu->addChildAtPosition(button, Anchor::BottomLeft, {x, 81.f});
        };
        addSearch("Find Group", 82.f, 0);
        addSearch("Find Item", 208.f, 1);

        auto* toggle = CCMenuItemToggler::createWithStandardSprites(
            this, menu_selector(FinderPopup::onToggle), .64f);
        toggle->toggle(m_connections);
        m_buttonMenu->addChildAtPosition(toggle, Anchor::BottomLeft, {48.f, 49.f});
        auto* caption = CCLabelBMFont::create("Show group connections", "bigFont.fnt");
        caption->setScale(.47f);
        caption->setAnchorPoint({0.f, .5f});
        caption->setPosition({63.f, 49.f});
        m_mainLayer->addChild(caption);

        m_status = CCLabelBMFont::create("", "bigFont.fnt");
        m_status->setScale(.42f);
        m_status->setPosition({145.f, 20.f});
        m_mainLayer->addChild(m_status);
        return true;
    }

    void onToggle(CCObject*) {
        m_connections = !m_connections;
        m_toggleConnections(m_connections);
    }

    void onSearch(CCObject* sender) {
        auto const& value = m_input->getString();
        int id = 0;
        auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), id);
        if (error != std::errc{} || end != value.data() + value.size() || id <= 0) {
            m_status->setString("Enter a positive ID.");
            return;
        }
        if (m_search({sender->getTag() == 1, id})) {
            onClose(nullptr);
        } else {
            m_status->setString("No matches in this level.");
        }
    }
};

class $modify(IDFinderEditor, EditorUI) {
    struct Fields {
        CCMenu* dock = nullptr;
        CCMenuItemSpriteExtra* previous = nullptr;
        CCMenuItemSpriteExtra* next = nullptr;
        CCLabelBMFont* result = nullptr;
        std::optional<Query> query;
        std::optional<int> lastObjectID;
        int resultIndex = 0;
    };

    bool init(LevelEditorLayer* editor) {
        if (!EditorUI::init(editor)) return false;
        auto* dock = CCMenu::create();
        m_fields->dock = dock;
        dock->setContentSize({0.f, 0.f});
        dock->setID("id-finder-menu"_spr);
        addChild(dock, 25);

        auto addButton = [&](char const* label, CCPoint position, SEL_MenuHandler handler) {
            auto* button = CCMenuItemSpriteExtra::create(
                ButtonSprite::create(label, .50f), this, handler);
            button->setPosition(position);
            dock->addChild(button);
            return button;
        };
        addButton("Find ID", {0.f, 0.f}, menu_selector(IDFinderEditor::onFinder));
        m_fields->previous = addButton("<", {-48.f, -22.f}, menu_selector(IDFinderEditor::onStep));
        m_fields->previous->setTag(-1);
        m_fields->next = addButton(">", {48.f, -22.f}, menu_selector(IDFinderEditor::onStep));
        m_fields->next->setTag(1);
        m_fields->result = CCLabelBMFont::create("", "bigFont.fnt");
        m_fields->result->setScale(.35f);
        m_fields->result->setPosition({0.f, -22.f});
        dock->addChild(m_fields->result);
        setResult("", false);

        auto* connections = static_cast<IDConnectionLayer*>(editor);
        if (Mod::get()->getSavedValue<bool>("show-connections", false)) {
            connections->setConnections(true);
        }
        refreshDock(0.f);
        schedule(schedule_selector(IDFinderEditor::refreshDock));
        return true;
    }

    void refreshDock(float) {
        auto size = CCDirector::sharedDirector()->getWinSize();
        m_fields->dock->setPosition({size.width * .5f, size.height - 34.f});
        m_fields->dock->setVisible(!m_uiHidden && !m_isPaused &&
                                    m_editorLayer->m_playbackMode == PlaybackMode::Not);
    }

    void setResult(std::string const& result, bool hasResults) {
        m_fields->result->setString(result.c_str());
        m_fields->previous->setVisible(hasResults);
        m_fields->next->setVisible(hasResults);
    }

    void onFinder(CCObject*) {
        auto* popup = FinderPopup::create(m_fields->query,
            [this](Query query) { return navigate(query, 0); },
            [this](bool enabled) {
                static_cast<IDConnectionLayer*>(m_editorLayer)->setConnections(enabled);
            });
        if (popup) popup->show();
    }

    void onStep(CCObject* sender) {
        if (m_fields->query && !navigate(*m_fields->query, sender->getTag())) {
            setResult("No matches", false);
        }
    }

    bool navigate(Query query, int step) {
        auto* objects = m_editorLayer->getAllObjects();
        if (!objects || m_editorLayer->m_playbackMode != PlaybackMode::Not) return false;

        // Re-scan on navigation so deleted results and edited IDs cannot leave
        // stale object pointers in the search state.
        std::vector<GameObject*> matches;
        for (auto* object : CCArrayExt<GameObject*>(objects)) {
            if (query.item ? matchesItem(object, query.id) : matchesGroup(object, query.id)) {
                matches.push_back(object);
            }
        }
        if (matches.empty()) return false;
        auto sortKey = [](GameObject* object) {
            auto pos = object->getPosition();
            return std::tuple{pos.x, pos.y, object->m_uniqueID};
        };
        std::sort(matches.begin(), matches.end(),
                  [&](auto* a, auto* b) { return sortKey(a) < sortKey(b); });

        int count = static_cast<int>(matches.size());
        int index = 0;
        if (step != 0) {
            auto old = std::find_if(matches.begin(), matches.end(), [&](auto* object) {
                return m_fields->lastObjectID == object->m_uniqueID;
            });
            if (old != matches.end()) {
                index = (static_cast<int>(old - matches.begin()) + step + count) % count;
            } else {
                index = std::clamp(m_fields->resultIndex + (step < 0 ? -1 : 0), 0, count - 1);
            }
        }
        auto* object = matches[index];
        if (m_editorLayer->m_currentLayer >= 0 &&
            object->m_editorLayer != m_editorLayer->m_currentLayer &&
            object->m_editorLayer2 != m_editorLayer->m_currentLayer) {
            onGoToBaseLayer(nullptr);
        }

        deselectAll();
        // Select exactly one result, even if it is part of a linked selection.
        bool linksDisabled = m_linkControlsDisabled;
        m_linkControlsDisabled = true;
        selectObject(object, true);
        m_linkControlsDisabled = linksDisabled;
        centerCameraOnPoint(object->getPosition());
        updateButtons();
        updateObjectInfoLabel();

        m_fields->query = query;
        m_fields->lastObjectID = object->m_uniqueID;
        m_fields->resultIndex = index;
        setResult(fmt::format("{}/{}", index + 1, count), true);
        return true;
    }
};
