#include "AYTest.h"
#include "AYTestFixtures.h"
#include "AYUI/WidgetFactory.h"
#include "AYUI/ComboBox.h"
#include "AYUI/ColorPicker.h"
#include "AYMath/MathUtils.h"
#include "AYUI/LayoutLoader.h"
#include "AYUI/I18n.h"
#include "AYUI/Button.h"
#include "AYUI/TextLabel.h"
#include "AYUI/TextInput.h"
#include "AYUI/TextArea.h"
#include "AYUI/Tooltip.h"
#include "AYUI/Menu.h"
#include "AYUI/MenuBar.h"
#include "AYUI/Image.h"
#include "AYUI/ImageTexture.h"
#include "AYUI/GridPanel.h"
#include "AYUI/ScrollView.h"
#include "AYUI/ProgressBar.h"
#include "AYUI/Slider.h"
#include "AYUI/StatusBar.h"
#include "AYUI/ToolBar.h"
#include "AYUI/ToolBarSeparator.h"
#include "AYUI/RadioButton.h"
#include "AYUI/RichText.h"
#include "AYUI/Separator.h"
#include "AYUI/TabControl.h"
#include "AYUI/TabStrip.h"
#include "AYUI/Modal.h"
#include "AYUI/ModalDialog.h"
#include "AYUI/Dimmer.h"
#include "AYUI/TreeView.h"
#include "AYUI/Window.h"
#include "AYUI/Box.h"
#include "AYUI/DockCard.h"
#include "AYUI/Widget.h"
#include "AYUI/WidgetSerializer.h"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <cstdlib>
#include <type_traits>

#if defined(_WIN32)
#include <windows.h>
#endif

using namespace ayt::ui;
using namespace ayt::math;

TEST_SUITE(AYUI_LayoutLoader)

TEST_CASE(test_layout_loader_basic) {
    UILayoutLoader loader;
    WidgetFactory::get();

    const char* json = R"({
        "type": "Widget",
        "id": "root",
        "position": { "x": 10, "y": 20 },
        "size": { "w": 100, "h": 200 }
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    CHECK(root->getId() == "root");

    FRectangle bounds = root->getWorldBounds();
    CHECK_FLOAT_EQ(bounds.minX, 10.0f, 1e-5f);
    CHECK_FLOAT_EQ(bounds.minY, 20.0f, 1e-5f);
    CHECK_FLOAT_EQ(bounds.maxX - bounds.minX, 100.0f, 1e-5f);
    CHECK_FLOAT_EQ(bounds.maxY - bounds.minY, 200.0f, 1e-5f);

    destroyWidgetTree(root);
}

TEST_CASE(layout_round_trip_keeps_common_opacity_and_supported_widget_fields) {
    const char* document = R"({
        "type":"Panel","opacity":0.8,"children":[
            {"type":"TextInput","id":"input","opacity":0.4,
             "placeholder":"Filter names","placeholderKey":"input.name"},
            {"type":"ScrollBar","id":"bar","orientation":"horizontal"},
            {"type":"ColorPicker","id":"picker","activePalette":1,"color":[0.8,0.2,0.3,0.4],
             "paletteBanks":[{"name":"Project","colors":[]},
                             {"name":"Studio","colors":[[0.8,0.2,0.3,0.4]]}]}
        ]})";
    UILayoutLoader loader;
    Widget* first = loader.loadFromString(document);
    CHECK_NOT_NULL(first);
    if (!first) return;
    const auto encoded = WidgetSerializer::serializeWidget(first);
    destroyWidgetTree(first);

    Widget* restored = loader.loadFromString(encoded);
    CHECK_NOT_NULL(restored);
    if (!restored) return;
    CHECK_FLOAT_EQ(restored->getOpacity(), 0.8f, 1e-5f);
    auto* input = dynamic_cast<TextInput*>(loader.findWidgetById("input"));
    auto* bar = dynamic_cast<ScrollBar*>(loader.findWidgetById("bar"));
    auto* picker = dynamic_cast<ColorPicker*>(loader.findWidgetById("picker"));
    CHECK_NOT_NULL(input);
    CHECK_NOT_NULL(bar);
    CHECK_NOT_NULL(picker);
    if (input) {
        CHECK_FLOAT_EQ(input->getOpacity(), 0.4f, 1e-5f);
        CHECK(input->getPlaceholder() == L"Filter names");
        CHECK(input->getLocalizationKey("placeholder") == "input.name");
    }
    if (bar) CHECK(bar->getOrientation() == ScrollBar::Orientation::Horizontal);
    if (picker) {
        CHECK(picker->activePalette() == 1u);
        CHECK(picker->paletteBanks().size() == 2u);
        if (picker->paletteBanks().size() == 2u) {
            CHECK(picker->paletteBanks()[1].name == L"Studio");
            CHECK(picker->paletteBanks()[1].colors.size() == 1u);
        }
        CHECK_FLOAT_EQ(picker->color().x, 0.8f, 1e-5f);
        CHECK_FLOAT_EQ(picker->color().w, 0.4f, 1e-5f);
    }
    destroyWidgetTree(restored);
}

TEST_CASE(layout_serializer_clone_applies_value_ranges_and_placeholder) {
    Slider slider;
    ProgressBar progress;
    TextInput input;
    slider.setValueRange(25.0f, 100.0f);
    progress.setValueRange(25.0f, 100.0f);
    slider.setValue(50.0f);
    progress.setValue(50.0f);
    input.setPlaceholder(L"Filter names");
    input.setLocalizationKey("placeholder", "input.name");

    auto checkRange = [](auto& source) {
        using WidgetType = std::remove_reference_t<decltype(source)>;
        Widget* cloned = WidgetSerializer::deserialize(WidgetSerializer::serializeWidget(&source));
        auto* range = dynamic_cast<WidgetType*>(cloned);
        CHECK_NOT_NULL(range);
        if (range) {
            CHECK_FLOAT_EQ(range->getMin(), 25.0f, 1e-5f);
            CHECK_FLOAT_EQ(range->getMax(), 100.0f, 1e-5f);
            CHECK_FLOAT_EQ(range->getValue(), 50.0f, 1e-5f);
        }
        destroyWidgetTree(cloned);
    };
    checkRange(slider);
    checkRange(progress);

    Widget* cloned = WidgetSerializer::deserialize(WidgetSerializer::serializeWidget(&input));
    auto* restored = dynamic_cast<TextInput*>(cloned);
    CHECK_NOT_NULL(restored);
    if (restored) {
        CHECK(restored->getPlaceholder() == L"Filter names");
        CHECK(restored->getLocalizationKey("placeholder") == "input.name");
    }
    destroyWidgetTree(cloned);
}

TEST_CASE(layout_round_trip_reconstructs_generated_children_once) {
    const char* interactive[] = {
        R"({"type":"TextArea","text":"Body","children":[
            {"type":"ScrollView"},{"type":"ScrollView"}]})",
        R"({"type":"Tooltip","text":"Tip","children":[
            {"type":"TextLabel","text":"Tip"},{"type":"TextLabel","text":"Tip"}]})"
    };
    for (const char* legacy : interactive) {
        UILayoutLoader loader;
        std::string document = legacy;
        for (int round = 0; round < 3; ++round) {
            Widget* widget = loader.loadFromString(document);
            CHECK_NOT_NULL(widget);
            if (!widget) break;
            CHECK(widget->getChildren().size() == 1u);
            CHECK(loader.saveLayoutToString(widget, document, false));
            CHECK(!nlohmann::json::parse(document).contains("children"));
            destroyWidgetTree(widget);
        }

        Widget* cloned = WidgetSerializer::deserialize(legacy);
        CHECK_NOT_NULL(cloned);
        if (cloned) {
            CHECK(cloned->getChildren().size() == 1u);
            CHECK(!nlohmann::json::parse(WidgetSerializer::serializeWidget(cloned)).contains("children"));
            destroyWidgetTree(cloned);
        }
    }
}

TEST_CASE(layout_round_trip_keeps_toolbar_items_and_status_panels) {
    auto* bar = new ToolBar();
    auto* button = bar->addButton(L"Run");
    button->setId("run_button");
    button->setStyleId("toolbar.run");
    button->setEventBinding("onClick", "project.run");
    bar->addSeparator();
    const auto toolbarDoc = WidgetSerializer::serializeWidget(bar);
    destroyWidgetTree(bar);

    auto* status = new StatusBar();
    auto* panel = status->addPanel(L"Ready");
    panel->setId("status_ready");
    const auto statusDoc = WidgetSerializer::serializeWidget(status);
    destroyWidgetTree(status);

    UILayoutLoader loader;
    auto checkToolbar = [](Widget* root) {
        auto* toolbar = dynamic_cast<ToolBar*>(root);
        CHECK_NOT_NULL(toolbar);
        if (!toolbar) return;
        CHECK(toolbar->getItemCount() == 2u);
        auto* item = dynamic_cast<Button*>(toolbar->getItem(0));
        CHECK_NOT_NULL(item);
        if (item) {
            CHECK(item->getId() == "run_button");
            CHECK(item->getText() == L"Run");
            CHECK(item->getStyleId() == "toolbar.run");
            const auto binding = item->getEventBindings().find("onClick");
            CHECK(binding != item->getEventBindings().end()
                  && binding->second == "project.run");
        }
        CHECK(dynamic_cast<ToolBarSeparator*>(toolbar->getItem(1)) != nullptr);
    };
    Widget* runtime = loader.loadFromString(toolbarDoc);
    checkToolbar(runtime);
    CHECK_NOT_NULL(loader.findWidgetById("run_button"));
    destroyWidgetTree(runtime);
    Widget* clone = WidgetSerializer::deserialize(toolbarDoc);
    checkToolbar(clone);
    destroyWidgetTree(clone);

    runtime = loader.loadFromString(statusDoc);
    auto* loadedStatus = dynamic_cast<StatusBar*>(runtime);
    CHECK_NOT_NULL(loadedStatus);
    if (loadedStatus) {
        CHECK(loadedStatus->getPanelCount() == 1u);
        auto* ready = loadedStatus->getPanel(0);
        CHECK_NOT_NULL(ready);
        if (ready) {
            CHECK(ready->getText() == L"Ready");
            CHECK(loader.findWidgetById("status_ready") == ready);
        }
    }
    destroyWidgetTree(runtime);
}

TEST_CASE(layout_round_trip_keeps_style_role_and_managed_tab_page) {
    auto* tabs = new TabControl();
    tabs->setSize({240.0f, 150.0f});
    auto* page = new Panel();
    page->setId("responsive_page");
    page->setLayoutPositionManaged(true);
    page->setLayoutSizeManaged(true);
    page->setAccessibilityRole(AccessibilityRole::Dialog);
    page->setStyleTokenOverride("color.bg.surface", {1.0f, 0.0f, 0.0f, 1.0f});
    tabs->addTabOwned(L"Page", page);
    tabs->performLayout();
    const auto originalWidth = page->getWidth();
    const auto document = WidgetSerializer::serializeWidget(tabs);
    destroyWidgetTree(tabs);

    UILayoutLoader loader;
    auto* root = loader.loadFromString(document);
    auto* restoredTabs = dynamic_cast<TabControl*>(root);
    auto* restoredPage = loader.findWidgetById("responsive_page");
    CHECK_NOT_NULL(restoredTabs);
    CHECK_NOT_NULL(restoredPage);
    if (restoredTabs && restoredPage) {
        CHECK(restoredPage->isLayoutPositionManaged());
        CHECK(restoredPage->isLayoutSizeManaged());
        CHECK(restoredPage->hasExplicitAccessibilityRole());
        CHECK(restoredPage->getAccessibilityRole() == AccessibilityRole::Dialog);
        const auto& overrides = restoredPage->getStyleTokenOverrides();
        const auto found = overrides.find("color.bg.surface");
        CHECK(found != overrides.end());
        if (found != overrides.end()) CHECK_FLOAT_EQ(found->second.x, 1.0f, 1e-5f);
        restoredTabs->setSize({420.0f, 230.0f});
        restoredTabs->performLayout();
        CHECK(restoredPage->getWidth() > originalWidth);
    }
    destroyWidgetTree(root);
}

TEST_CASE(test_layout_loader_button) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "Button",
        "id": "my_button",
        "text": "Click Me",
        "size": { "w": 100, "h": 32 }
    })";

    Widget* widget = loader.loadFromString(json);
    CHECK(widget != nullptr);

    Button* button = dynamic_cast<Button*>(widget);
    CHECK(button != nullptr);
    CHECK(button->getText() == L"Click Me");

    destroyWidgetTree(widget);
}

TEST_CASE(test_layout_loader_text_label_colors_are_strict_rgba) {
    UILayoutLoader loader;
    Widget* raw = loader.loadFromString(R"({
        "type": "TextLabel",
        "textColor": [0.1, 0.2, 0.3, 0.4],
        "backgroundColor": [0.5, 0.6, 0.7, 0.8]
    })");
    auto* label = dynamic_cast<TextLabel*>(raw);
    CHECK(label != nullptr);
    if (label != nullptr) {
        CHECK_FLOAT_EQ(label->getTextColor().x, 0.1f, 1e-5f);
        CHECK_FLOAT_EQ(label->getTextColor().w, 0.4f, 1e-5f);
        CHECK_FLOAT_EQ(label->getBackgroundColor().x, 0.5f, 1e-5f);
        CHECK_FLOAT_EQ(label->getBackgroundColor().w, 0.8f, 1e-5f);
    }
    destroyWidgetTree(raw);

    raw = loader.loadFromString(R"({
        "type": "TextLabel",
        "textColor": [1, 0, 0, 1, 99],
        "backgroundColor": [0, "invalid", 0, 1]
    })");
    label = dynamic_cast<TextLabel*>(raw);
    CHECK(label != nullptr);
    if (label != nullptr) {
        CHECK(label->getTextColor()
              == FVector4(1.0f, 1.0f, 1.0f, 1.0f));
        CHECK(label->getBackgroundColor()
              == FVector4(0.0f, 0.0f, 0.0f, 0.0f));
    }
    destroyWidgetTree(raw);
}

TEST_CASE(test_layout_loader_controller_event_metadata_and_resolution) {
    UILayoutLoader loader;
    int controllerHits = 0;
    loader.bindControllerEvent("MainMenuController", "startGame",
        [&controllerHits]() { ++controllerHits; });

    Widget* raw = loader.loadFromString(R"({
        "type": "Button",
        "id": "btn_start",
        "controller": "MainMenuController",
        "events": { "onClick": "startGame" },
        "size": { "w": 120, "h": 32 }
    })");
    Button* button = dynamic_cast<Button*>(raw);
    CHECK(button != nullptr);
    if (button != nullptr) {
        CHECK(button->getControllerId() == "MainMenuController");
        CHECK(button->getEventBinding("onClick") == "startGame");
        CHECK(button->onMouseButtonDown(UIMouseEvent(FVector2(10, 10), 0)));
        CHECK(button->onMouseButtonUp(UIMouseEvent(FVector2(10, 10), 0)));
        CHECK(controllerHits == 1);

        std::string saved;
        CHECK(loader.saveLayoutToString(button, saved, false));
        CHECK(saved.find("MainMenuController") != std::string::npos);
        CHECK(saved.find("startGame") != std::string::npos);
        CHECK(saved.find("events") != std::string::npos);
    }
    destroyWidgetTree(raw);
}

TEST_CASE(test_layout_loader_named_handler_and_legacy_id_binding_precedence) {
    UILayoutLoader loader;
    int namedHits = 0;
    loader.bindHandler("openInventory", [&namedHits]() { ++namedHits; });
    Widget* namedRaw = loader.loadFromString(R"({
        "type": "Button", "id": "inventory",
        "onClick": "openInventory", "size": { "w": 100, "h": 30 }
    })");
    Button* named = dynamic_cast<Button*>(namedRaw);
    CHECK(named != nullptr);
    if (named != nullptr) {
        CHECK(named->getEventBinding("onClick") == "openInventory");
        named->onMouseButtonDown(UIMouseEvent(FVector2(5, 5), 0));
        named->onMouseButtonUp(UIMouseEvent(FVector2(5, 5), 0));
    }
    CHECK(namedHits == 1);
    destroyWidgetTree(namedRaw);

    int idHits = 0;
    int fallbackHits = 0;
    loader.clearWidgetRegistry();
    loader.bindEvent("priority", "onClick", [&idHits]() { ++idHits; });
    loader.bindHandler("fallback", [&fallbackHits]() { ++fallbackHits; });
    Widget* priorityRaw = loader.loadFromString(R"({
        "type": "Button", "id": "priority",
        "events": { "onClick": "fallback" },
        "size": { "w": 100, "h": 30 }
    })");
    Button* priority = dynamic_cast<Button*>(priorityRaw);
    if (priority != nullptr) {
        priority->onMouseButtonDown(UIMouseEvent(FVector2(5, 5), 0));
        priority->onMouseButtonUp(UIMouseEvent(FVector2(5, 5), 0));
    }
    CHECK(idHits == 1);
    CHECK(fallbackHits == 0);
    destroyWidgetTree(priorityRaw);
}

TEST_CASE(test_layout_loader_dynamic_declarative_event_resolver_is_fallback) {
    UILayoutLoader loader;
    int dynamicHits = 0;
    std::string resolvedWidget;
    std::string resolvedEvent;
    std::string resolvedHandler;
    loader.setDeclarativeEventResolver(
        [&](const Widget& widget, std::string_view event,
            std::string_view handler) -> std::function<void()> {
            resolvedWidget = widget.getId();
            resolvedEvent = event;
            resolvedHandler = handler;
            return [&dynamicHits]() { ++dynamicHits; };
        });

    Widget* raw = loader.loadFromString(R"({
        "type": "Button", "id": "flow_start",
        "events": { "onClick": "startGame" },
        "size": { "w": 100, "h": 30 }
    })");
    Button* button = dynamic_cast<Button*>(raw);
    CHECK(button != nullptr);
    if (button != nullptr) {
        button->onMouseButtonDown(UIMouseEvent(FVector2(5, 5), 0));
        button->onMouseButtonUp(UIMouseEvent(FVector2(5, 5), 0));
    }
    CHECK(dynamicHits == 1);
    CHECK(resolvedWidget == "flow_start");
    CHECK(resolvedEvent == "onClick");
    CHECK(resolvedHandler == "startGame");
    destroyWidgetTree(raw);
}

TEST_CASE(test_layout_loader_declarative_event_index_is_transactional) {
    UILayoutLoader loader;
    Widget* first = loader.loadFromString(R"({
        "type": "Button", "id": "flow_start",
        "events": { "onClick": "startGame" }
    })");
    CHECK(first != nullptr);
    CHECK(loader.hasDeclarativeEventHandler("startGame"));

    Widget* rejected = loader.loadFromString("{ invalid json");
    CHECK(rejected == nullptr);
    CHECK(loader.hasDeclarativeEventHandler("startGame"));

    Widget* replacement = loader.loadFromString(R"({
        "type": "Button", "id": "flow_exit"
    })");
    CHECK(replacement != nullptr);
    CHECK(!loader.hasDeclarativeEventHandler("startGame"));

    destroyWidgetTree(first);
    destroyWidgetTree(replacement);
}

TEST_CASE(test_layout_loader_decodes_utf8_text_and_i18n) {
    UILayoutLoader loader;

    Widget* directRaw = loader.loadFromString(
        "{\"type\":\"Button\",\"text\":\"\xE7\xBB\xA7\xE7\xBB\xAD\"}");
    Button* direct = dynamic_cast<Button*>(directRaw);
    CHECK(direct != nullptr);
    if (direct != nullptr) {
        CHECK(direct->getText() == L"\u7EE7\u7EED");
    }
    destroyWidgetTree(directRaw);

    I18n& i18n = I18n::get();
    i18n.clear();
    const char* table =
        "{\"ui.resume\":{\"zh\":\"\xE7\xBB\xA7\xE7\xBB\xAD\"}}";
    CHECK(i18n.loadFromString(table, std::char_traits<char>::length(table)));
    i18n.setCurrentLanguage("zh");
    loader.setI18n(&i18n);

    Widget* translatedRaw = loader.loadFromString(
        R"({"type":"Button","textKey":"ui.resume","text":"ui.resume"})");
    Button* translated = dynamic_cast<Button*>(translatedRaw);
    CHECK(translated != nullptr);
    if (translated != nullptr) {
        CHECK(translated->getText() == L"\u7EE7\u7EED");
    }
    destroyWidgetTree(translatedRaw);

    // Audit H-S-4 (i18n auto-detect phishing): pre-fix a literal
    // `text` starting with "ui." was auto-translated. Post-fix the
    // loader treats bare `text` as a literal fallback \u2014 translation
    // must be opted into via `textKey`. A hostile layout that drops
    // a "ui.*" string into `text` no longer poisons the translation
    // pipeline.
    Widget* literalRaw = loader.loadFromString(
        R"({"type":"Button","text":"ui.resume"})");
    Button* literal = dynamic_cast<Button*>(literalRaw);
    CHECK(literal != nullptr);
    if (literal != nullptr) {
        // No textKey \u2192 no translation \u2192 text is exactly the literal
        // we provided. Even though "ui.resume" looks like a key, the
        // loader no longer infers that intent from the prefix.
        CHECK(literal->getText() == L"ui.resume");
    }
    destroyWidgetTree(literalRaw);
    i18n.clear();
}

TEST_CASE(test_layout_loader_resolves_explicit_keys_with_fallbacks) {
    UILayoutLoader loader;
    bool alternateLanguage = false;
    loader.setTextResolver([&alternateLanguage](
        std::string_view key, std::wstring_view fallback) {
        if (key == "ui.test.button") return alternateLanguage
            ? std::wstring(L"Translated alternate")
            : std::wstring(L"Translated");
        if (key == "ui.test.window") return alternateLanguage
            ? std::wstring(L"Alternate Window")
            : std::wstring(L"Localized Window");
        if (key == "ui.test.item.first") return alternateLanguage
            ? std::wstring(L"First alternate")
            : std::wstring(L"First Localized");
        if (key == "ui.test.a11y") return alternateLanguage
            ? std::wstring(L"Accessible alternate")
            : std::wstring(L"Accessible Localized");
        if (key == "ui.test.placeholder") return alternateLanguage
            ? std::wstring(L"Placeholder alternate")
            : std::wstring(L"Placeholder Localized");
        return std::wstring(fallback);
    });

    Widget* root = loader.loadFromString(R"({
        "type":"Window", "id":"window",
        "titleKey":"ui.test.window", "title":"Window fallback",
        "children":[
            {"type":"Button", "id":"button",
             "textKey":"ui.test.button", "text":"Button fallback",
             "accessibilityLabelKey":"ui.test.a11y",
             "accessibilityLabel":"Accessible fallback"},
            {"type":"TextInput", "id":"input",
             "placeholderKey":"ui.test.placeholder",
             "placeholder":"Placeholder fallback"},
            {"type":"ComboBox", "id":"combo",
             "itemsKey":["ui.test.item.first", "ui.test.missing"],
             "items":["First fallback", "Second fallback"]}
        ]
    })");
    auto* window = dynamic_cast<Window*>(root);
    auto* button = dynamic_cast<Button*>(loader.findWidgetById("button"));
    auto* input = dynamic_cast<TextInput*>(loader.findWidgetById("input"));
    auto* combo = dynamic_cast<ComboBox*>(loader.findWidgetById("combo"));
    CHECK(window != nullptr && window->getTitle() == L"Localized Window");
    CHECK(button != nullptr && button->getText() == L"Translated");
    CHECK(button != nullptr
          && button->getAccessibilityLabel() == L"Accessible Localized");
    CHECK(button != nullptr
          && button->getLocalizationKey("text") == "ui.test.button");
    CHECK(input != nullptr
          && input->getPlaceholder() == L"Placeholder Localized");
    CHECK(input != nullptr
          && input->getLocalizationKey("placeholder")
              == "ui.test.placeholder");
    CHECK(combo != nullptr && combo->getItemCount() == 2u);
    if (combo != nullptr && combo->getItemCount() == 2u) {
        CHECK(combo->getItem(0) == L"First Localized");
        CHECK(combo->getItem(1) == L"Second fallback");
        combo->setSelectedIndex(1);
    }

    alternateLanguage = true;
    loader.retranslate(root);
    CHECK(window != nullptr && window->getTitle() == L"Alternate Window");
    CHECK(button != nullptr && button->getText() == L"Translated alternate");
    CHECK(button != nullptr
          && button->getAccessibilityLabel() == L"Accessible alternate");
    CHECK(input != nullptr
          && input->getPlaceholder() == L"Placeholder alternate");
    CHECK(combo != nullptr && combo->getItem(0) == L"First alternate");
    CHECK(combo != nullptr && combo->getItem(1) == L"Second fallback");
    CHECK(combo != nullptr && combo->getSelectedIndex() == 1);
    destroyWidgetTree(root);
}

TEST_CASE(test_layout_loader_window) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "Window",
        "id": "my_window",
        "title": "My Title",
        "position": { "x": 50, "y": 50 },
        "size": { "w": 400, "h": 300 }
    })";

    Widget* widget = loader.loadFromString(json);
    CHECK(widget != nullptr);

    Window* window = dynamic_cast<Window*>(widget);
    CHECK(window != nullptr);
    CHECK(window->getTitle() == L"My Title");

    destroyWidgetTree(widget);
}

TEST_CASE(test_layout_loader_nested) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "VBox",
        "id": "container",
        "size": { "w": 200, "h": 100 },
        "children": [
            { "type": "Button", "id": "btn1", "text": "Button 1" },
            { "type": "Button", "id": "btn2", "text": "Button 2" }
        ]
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    CHECK(root->getChildren().size() == 2);

    Widget* btn1 = loader.findWidgetById("btn1");
    CHECK(btn1 != nullptr);
    CHECK(btn1->getParent() == root);

    Widget* btn2 = loader.findWidgetById("btn2");
    CHECK(btn2 != nullptr);

    const UILayoutLoadStats& stats = loader.getLastLoadStats();
    CHECK(stats.succeeded);
    CHECK(stats.inputBytes == std::char_traits<char>::length(json));
    CHECK(stats.widgetCount == 3u);
    CHECK(stats.maxDepth == 2u);
    CHECK(stats.registeredIdCount == 3u);
    const char* heapChecks = std::getenv("AY_UI_LOADER_HEAP_CHECK");
    if (heapChecks == nullptr || heapChecks[0] == '\0'
        || heapChecks[0] == '0') {
        // Regression guard for the 12-second Designer startup stall: normal
        // layout loads must never run a full debug-heap validation per node.
        CHECK(stats.heapValidationCount == 0u);
    }

    destroyWidgetTree(root);
}

TEST_CASE(test_layout_loader_find_by_id) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "Widget",
        "id": "root",
        "children": [
            { "type": "Button", "id": "child1" },
            { "type": "TextLabel", "id": "child2" }
        ]
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);

    Widget* found = loader.findWidgetById("child1");
    CHECK(found != nullptr);
    CHECK(found->getId() == "child1");

    Widget* notFound = loader.findWidgetById("non_existent");
    CHECK(notFound == nullptr);

    destroyWidgetTree(root);
}

TEST_CASE(test_layout_loader_reload_api) {
    UILayoutLoader loader;

    // Test reload API without file - should return nullptr
    CHECK(loader.isReloadNeeded() == false);
    CHECK(loader.tryReload() == nullptr);

    // Test reload returns nullptr when no file path
    Widget* reloaded = loader.reload("test");
    CHECK(reloaded == nullptr);
}

// R-4: real hot-reload via ayio::FileWatcher. We write a JSON file to a
// temp path, loadFromFile() (which registers the OS watch), edit the file,
// sleep long enough for the watcher thread to deliver the event, then call
// tryReload() — which must return a fresh tree reflecting the edit.
TEST_CASE(test_layout_loader_hot_reload_via_file_watcher) {
    namespace fs = std::filesystem;

    ayt::test::ScratchDirectory scratch("layout-hot-reload");
    const fs::path tmpDir = scratch.path();
    fs::path jsonPath = tmpDir / "hot.json";
    std::string pathStr = jsonPath.string();

    auto writeJson = [&](const std::string& body) {
        std::ofstream out(jsonPath, std::ios::binary | std::ios::trunc);
        out << body;
        out.close();
    };

    writeJson(R"({
        "type": "Widget",
        "id": "root",
        "size": { "w": 100, "h": 100 },
        "children": [
            { "type": "Button", "id": "btn_v1", "text": "v1" }
        ]
    })");

    {
        UILayoutLoader loader;
        Widget* root = loader.loadFromFile(pathStr);
        CHECK(root != nullptr);
        Widget* v1 = loader.findWidgetById("btn_v1");
        CHECK(v1 != nullptr);

        // No events yet → no reload needed.
        CHECK(loader.isReloadNeeded() == false);

        // Overwrite with a new structure: rename the button so reload is
        // detectable from the id registry. Sleep gives the watcher thread
        // time to enqueue the change event before we drain.
        writeJson(R"({
            "type": "Widget",
            "id": "root",
            "size": { "w": 100, "h": 100 },
            "children": [
                { "type": "Button", "id": "btn_v2", "text": "v2" }
            ]
        })");

        // Wait for the observable event, with a deadline for slow CI workers.
        CHECK(ayt::test::waitUntil([&] { return loader.isReloadNeeded(); }));
        Widget* reloaded = loader.tryReload();
        CHECK(reloaded != nullptr);

        // v1 should be gone (root was destroyed and rebuilt), v2 present.
        CHECK(loader.findWidgetById("btn_v1") == nullptr);
        Widget* v2 = loader.findWidgetById("btn_v2");
        CHECK(v2 != nullptr);

        // After successful reload, dirty flag must be clear until next event.
        CHECK(loader.isReloadNeeded() == false);

        destroyWidgetTree(reloaded);
    }

}

TEST_CASE(test_layout_loader_partial_height_fills_parent_width) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "VBox",
        "id": "root",
        "size": { "w": 640, "h": 480 },
        "children": [
            {
                "type": "HBox",
                "id": "toolbar",
                "size": { "h": 44 },
                "spacing": 8,
                "padding": { "left": 8, "top": 6, "right": 8, "bottom": 6 },
                "children": [
                    { "type": "Button", "id": "btn_play",  "size": { "w": 72, "h": 32 } },
                    { "type": "Button", "id": "btn_pause", "size": { "w": 72, "h": 32 } }
                ]
            }
        ]
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    root->performLayout();

    auto* toolbar = dynamic_cast<HBox*>(loader.findWidgetById("toolbar"));
    CHECK(toolbar != nullptr);
    CHECK(toolbar->isLayoutSizeManaged());
    CHECK_FLOAT_EQ(toolbar->getHeight(), 44.0f, 1e-5f);
    // VBox padding 4 + toolbar stretches to client width (640 - 8).
    CHECK_FLOAT_EQ(toolbar->getWidth(), 632.0f, 1e-5f);

    Widget* btnPause = loader.findWidgetById("btn_pause");
    CHECK(btnPause != nullptr);
    CHECK(toolbar->hitTest(FVector2(130.0f, 22.0f)) == btnPause);

    destroyWidgetTree(root);
}

TEST_CASE(test_layout_loader_scrollview_builds_and_registers_content) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "ScrollView",
        "id": "scroll",
        "size": { "w": 200, "h": 100 },
        "verticalScrollBar": true,
        "horizontalScrollBar": false,
        "verticalScrollBarVisibility": "always",
        "horizontalScrollBarVisibility": "auto",
        "contentSize": { "w": 180, "h": 240 },
        "content": {
            "type": "VBox",
            "id": "scroll_body",
            "children": [
                { "type": "Slider", "id": "deep_slider",
                  "size": { "w": 160, "h": 24 } }
            ]
        }
    })";

    Widget* root = loader.loadFromString(json);
    auto* scroll = dynamic_cast<ScrollView*>(root);
    CHECK(scroll != nullptr);
    CHECK(scroll->getContent() != nullptr);
    CHECK(scroll->getContent()->getId() == "scroll_body");
    CHECK(loader.findWidgetById("scroll_body") == scroll->getContent());
    CHECK(loader.findWidgetById("deep_slider") != nullptr);
    CHECK(scroll->isVerticalScrollBarEnabled());
    CHECK(scroll->isHorizontalScrollBarEnabled());
    CHECK(scroll->getVerticalScrollBarVisibility()
          == ScrollView::ScrollBarVisibility::Always);
    CHECK(scroll->getHorizontalScrollBarVisibility()
          == ScrollView::ScrollBarVisibility::Auto);
    CHECK_FLOAT_EQ(scroll->getContentSize().y, 240.0f, 1e-5f);

    destroyWidgetTree(root);
}

// L1 — Loader parity: TextInput.text round-trip. Before L1, the loader
// dropped this field; the inspector's `inp_pos_x` showed empty briefly
// before the first refresh tick rewrote it.
TEST_CASE(test_layout_loader_textinput_text) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "TextInput",
        "id": "inp_pos_x",
        "text": "0.00",
        "size": { "w": 50, "h": 22 }
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* ti = dynamic_cast<TextInput*>(root);
    CHECK(ti != nullptr);
    CHECK(ti->getText() == L"0.00");
    destroyWidgetTree(root);
}

// L1 — Loader parity: TextArea.text.
TEST_CASE(test_layout_loader_textarea_text) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "TextArea",
        "id": "ta",
        "text": "hello\nworld",
        "size": { "w": 200, "h": 100 }
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* ta = dynamic_cast<TextArea*>(root);
    CHECK(ta != nullptr);
    CHECK(ta->getText() == L"hello\nworld");
    destroyWidgetTree(root);
}

// L1 — Loader parity: Tooltip.text.
TEST_CASE(test_layout_loader_tooltip_text) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "Tooltip",
        "id": "tip",
        "text": "Hover hint",
        "size": { "w": 120, "h": 24 }
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* tip = dynamic_cast<Tooltip*>(root);
    CHECK(tip != nullptr);
    CHECK(tip->getText() == L"Hover hint");
    destroyWidgetTree(root);
}

// L2 — Loader parity: Image.textureName. The loader now resolves the
// textured name via Image::setTexture, which is supposed to call into
// the TextureRegistry; if the named texture is not registered, the
// name is stored on the handle for later re-bind.
TEST_CASE(test_layout_loader_image_texture_name) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "Image",
        "id": "icon",
        "textureName": "ui.icon.play",
        "color": [1.0, 1.0, 1.0, 1.0],
        "size": { "w": 16, "h": 16 }
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* img = dynamic_cast<Image*>(root);
    CHECK(img != nullptr);
    // The named texture is not registered in the unit-test process; the
    // handle still records the name so a host can re-bind later. Width
    // / height are 0 because no actual pixels live behind the name.
    const ImageTextureHandle& h = img->getTexture();
    CHECK(h.name == "ui.icon.play");
    destroyWidgetTree(root);
}

// L3 — Loader parity: GridPanel cells[] shape. (row, col, rowSpan,
// colSpan, hAlign, vAlign) all parsed and forwarded to setCell.
TEST_CASE(test_layout_loader_gridpanel_cells) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "GridPanel",
        "id": "form",
        "rowCount": 3,
        "columnCount": 3,
        "cells": [
            {
                "row": 0, "col": 0, "rowSpan": 1, "colSpan": 1,
                "hAlign": "Left", "vAlign": "Middle",
                "content": { "type": "TextLabel", "id": "lbl_name", "text": "Name" }
            },
            {
                "row": 0, "col": 1, "rowSpan": 1, "colSpan": 2,
                "hAlign": "Fill", "vAlign": "Fill",
                "content": { "type": "TextInput", "id": "inp_name", "text": "" }
            },
            {
                "row": 1, "col": 0, "rowSpan": 2, "colSpan": 1,
                "content": { "type": "Button", "id": "btn_apply", "text": "Apply" }
            }
        ]
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* grid = dynamic_cast<GridPanel*>(root);
    CHECK(grid != nullptr);
    CHECK(grid->getRowCount() == 3);
    CHECK(grid->getColumnCount() == 3);
    // (0,0) = lbl_name
    Widget* c00 = grid->getCell(0, 0);
    CHECK(c00 != nullptr);
    CHECK(c00->getId() == "lbl_name");
    // (0,1) = inp_name (colSpan 2)
    Widget* c01 = grid->getCell(0, 1);
    CHECK(c01 != nullptr);
    CHECK(c01->getId() == "inp_name");
    // (1,0) = btn_apply (rowSpan 2)
    Widget* c10 = grid->getCell(1, 0);
    CHECK(c10 != nullptr);
    CHECK(c10->getId() == "btn_apply");
    destroyWidgetTree(root);
}

// L3 — Loader parity: GridPanel children[] auto-linear fallback for
// layouts that don't spell out cells[]. The next free (row, col) is
// chosen after every placed cell.
TEST_CASE(test_layout_loader_gridpanel_children_autolinear) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "GridPanel",
        "id": "form",
        "rowCount": 2,
        "columnCount": 3,
        "children": [
            { "type": "TextLabel", "id": "c0" },
            { "type": "TextLabel", "id": "c1" },
            { "type": "TextLabel", "id": "c2" },
            { "type": "TextLabel", "id": "c3" }
        ]
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* grid = dynamic_cast<GridPanel*>(root);
    CHECK(grid != nullptr);
    CHECK(grid->getCell(0, 0) != nullptr);
    CHECK(grid->getCell(0, 0)->getId() == "c0");
    CHECK(grid->getCell(0, 1) != nullptr);
    CHECK(grid->getCell(0, 1)->getId() == "c1");
    CHECK(grid->getCell(0, 2) != nullptr);
    CHECK(grid->getCell(0, 2)->getId() == "c2");
    CHECK(grid->getCell(1, 0) != nullptr);
    CHECK(grid->getCell(1, 0)->getId() == "c3");
    // (1,1) and (1,2) stay empty.
    CHECK(grid->getCell(1, 1) == nullptr);
    CHECK(grid->getCell(1, 2) == nullptr);
    destroyWidgetTree(root);
}

TEST_CASE(test_layout_loader_grid_ignores_subtrees_beyond_capacity) {
    UILayoutLoader loader;
    Widget* root = loader.loadFromString(R"({
      "type":"GridPanel","rowCount":1,"columnCount":1,
      "children":[{"type":"Button","id":"inside"},
                  {"type":"Panel","id":"extra","children":[{"type":"Button","id":"extraChild"}]}]
    })");
    CHECK_NOT_NULL(root);
    CHECK(root->getChildren().size() == 1u);
    CHECK(loader.findWidgetById("inside") == root->getChildren().front());
    CHECK(loader.findWidgetById("extra") == nullptr);
    CHECK(loader.findWidgetById("extraChild") == nullptr);
    destroyWidgetTree(root);
}

TEST_CASE(test_layout_loader_retranslation_uses_literal_and_preserves_edits) {
    UILayoutLoader loader;
    loader.setTextResolver([](std::string_view, std::wstring_view) { return std::wstring(L"First locale"); });
    Widget* root = loader.loadFromString(R"({"type":"Panel","children":[
        {"type":"Button","id":"button","text":"Author caption","textKey":"ui.caption"},
        {"type":"TextInput","id":"input","text":"Initial name","textKey":"ui.name"},
        {"type":"TextArea","id":"area","text":"Initial notes","textKey":"ui.notes"},
        {"type":"TextInput","id":"pristine","text":"Initial pristine","textKey":"ui.name"}]})");
    CHECK_NOT_NULL(root);
    if (root == nullptr) return;
    auto* button = dynamic_cast<Button*>(loader.findWidgetById("button"));
    auto* input = dynamic_cast<TextInput*>(loader.findWidgetById("input"));
    auto* area = dynamic_cast<TextArea*>(loader.findWidgetById("area"));
    auto* pristine = dynamic_cast<TextInput*>(loader.findWidgetById("pristine"));
    CHECK(button && input && area && pristine);
    if (button && input && area && pristine) {
        CHECK(button->getText() == L"First locale");
        input->setFocus(true);
        input->selectAll();
        input->onTextInputText(L"Player typed");
        area->selectAll();
        CHECK(area->insertText(L"Edited notes"));
        loader.setTextResolver([](std::string_view key, std::wstring_view fallback) {
            return key == "ui.caption" ? std::wstring(fallback) : std::wstring(L"Second locale");
        });
        loader.retranslate(root);
        CHECK(button->getText() == L"Author caption");
        CHECK(input->getText() == L"Player typed");
        CHECK(area->getText() == L"Edited notes");
        CHECK(pristine->getText() == L"Second locale");
        CHECK(nlohmann::json::parse(WidgetSerializer::serialize(button))["text"] == "Author caption");
    }
    destroyWidgetTree(root);
}

TEST_CASE(test_layout_loader_saves_animations_only_for_the_loaded_document) {
    UIAnimationLibrary library;
    const int clip = library.addClip("Motion");
    const int track = library.addTrack(clip, "target", UIAnimationProperty::Opacity);
    library.upsertKeyframe(clip, track, {});
    nlohmann::json document = {{"format", "AYUILayout"}, {"version", 2},
        {"root", {{"type", "Button"}, {"id", "target"}}},
        {"animations", nlohmann::json::parse(library.serialize(false))}};
    UILayoutLoader loader;
    Widget* root = loader.loadFromString(document.dump());
    CHECK_NOT_NULL(root);
    if (root == nullptr) return;
    CHECK(loader.getAnimationLibrary().size() == 1u);
    CHECK(loader.loadFromString("{") == nullptr);
    Button unrelated;
    unrelated.setId("target");
    std::string other;
    CHECK(loader.saveLayoutToString(&unrelated, other, false));
    CHECK(!nlohmann::json::parse(other).contains("animations"));
    std::string saved;
    CHECK(loader.saveLayoutToString(root, saved, false));
    Widget* roundtrip = loader.loadFromString(saved);
    CHECK_NOT_NULL(roundtrip);
    CHECK(loader.getAnimationLibrary().findClip("Motion") != nullptr);
    destroyWidgetTree(root);
    destroyWidgetTree(roundtrip);
}

TEST_CASE(layout_loader_retranslates_active_i18n_and_preserves_edited_input) {
    auto& i18n = I18n::get();
    const std::string oldLanguage = i18n.getCurrentLanguage();
    struct RestoreLanguage {
        I18n& i18n;
        const std::string& language;
        ~RestoreLanguage() { i18n.clear(); i18n.setCurrentLanguage(language); }
    } restore{i18n, oldLanguage};
    i18n.clear();
    const std::string table = R"({
        "ui.review.save":{"fr":"Enregistrer","de":"Speichern"},
        "ui.review.name":{"fr":"Nom","de":"Name"},
        "ui.review.placeholder":{"fr":"Entrer","de":"Eingeben"},
        "ui.review.choice":{"fr":"Choix","de":"Auswahl"},
        "ui.review.missing":{"fr":"Premier"}
    })";
    CHECK(i18n.loadFromString(table.data(), table.size()));
    i18n.setCurrentLanguage("fr");
    UILayoutLoader loader;
    loader.setI18n(&i18n);
    Widget* root = loader.loadFromString(R"({"type":"Panel","children":[
        {"type":"Button","id":"save","text":"Save","textKey":"ui.review.save"},
        {"type":"Button","id":"missing","text":"Original","textKey":"ui.review.missing"},
        {"type":"TextInput","id":"name","text":"Source","textKey":"ui.review.name",
         "placeholder":"Enter","placeholderKey":"ui.review.placeholder"},
        {"type":"ComboBox","id":"choices","items":["Choice","Value"],
         "itemsKey":["ui.review.choice",""],"selectedIndex":1}
    ]})");
    auto* save = dynamic_cast<Button*>(loader.findWidgetById("save"));
    auto* missing = dynamic_cast<Button*>(loader.findWidgetById("missing"));
    auto* name = dynamic_cast<TextInput*>(loader.findWidgetById("name"));
    auto* choices = dynamic_cast<ComboBox*>(loader.findWidgetById("choices"));
    CHECK(root && save && missing && name && choices);
    if (root && save && missing && name && choices) {
        CHECK(save->getText() == L"Enregistrer");
        CHECK(missing->getText() == L"Premier");
        CHECK(name->getText() == L"Nom");
        name->setText(L"Edited");
        i18n.setCurrentLanguage("de");
        loader.retranslate(root);
        CHECK(save->getText() == L"Speichern");
        CHECK(missing->getText() == L"Original");
        CHECK(name->getText() == L"Edited");
        CHECK(name->getPlaceholder() == L"Eingeben");
        CHECK(choices->getItem(0) == L"Auswahl");
        CHECK(choices->getSelectedIndex() == 1);
    }
    destroyWidgetTree(root);
}

TEST_CASE(test_standalone_dockcard_resolves_body_as_runtime_content) {
    UILayoutLoader loader;
    int clicks = 0;
    loader.bindEvent("body", "onClick", [&] { ++clicks; });
    loader.setTextResolver([](std::string_view, std::wstring_view) { return std::wstring(L"Localized body"); });
    Widget* root = loader.loadFromString(R"({"type":"DockCard","id":"card","title":"Palette",
        "content":{"type":"Button","id":"body","text":"Fallback","textKey":"ui.body","onClick":"handler"}})");
    auto* card = dynamic_cast<DockCard*>(root);
    CHECK(card != nullptr && card->getId() == "card");
    if (card) {
        auto* body = dynamic_cast<Button*>(card->getContent());
        CHECK(body != nullptr && loader.findWidgetById("body") == body);
        if (body) {
            CHECK(body->getText() == L"Localized body");
            body->setSize(FVector2(80, 40));
            const auto b = body->getWorldBounds();
            const UIMouseEvent event((b.getMin() + b.getMax()) * 0.5f, 0);
            body->onMouseButtonDown(event);
            body->onMouseButtonUp(event);
            CHECK(clicks == 1);
        }
        CHECK(nlohmann::json::parse(WidgetSerializer::serialize(card))["id"] == "card");
    }
    destroyWidgetTree(root);
}

TEST_CASE(test_hbox_wire_preserves_fill_and_constraints_for_runtime_and_clone) {
    UILayoutLoader loader;
    Widget* initial = loader.loadFromString(R"({"type":"HBox","size":{"w":300,"h":100},"spacing":0,
      "children":[{"type":"Button","id":"fixed","slot":{"width":80,"minWidth":70}},
        {"type":"SplitterHandle"},{"type":"Button","id":"fill","slot":{"width":0}}]})");
    CHECK_NOT_NULL(initial);
    if (!initial) return;
    initial->performLayout();
    const auto wire = WidgetSerializer::serialize(initial);
    auto* runtime = loader.loadFromString(wire);
    auto* clone = WidgetSerializer::deserialize(wire);
    for (auto* copy : {runtime, clone}) {
        auto* box = dynamic_cast<HBox*>(copy);
        CHECK_NOT_NULL(box);
        if (!box) continue;
        auto* fixed = box->getChildren().front();
        auto* fill = box->getChildren().back();
        CHECK(box->slotIndexOf(fixed) == 0);
        CHECK(box->slotLimits(0).minWidth == 70.0f);
        CHECK(box->isSplitterSlot(1));
        CHECK(box->slotSize(box->slotIndexOf(fill)) == 0.0f);
        box->performLayout();
        const float oldWidth = fill->getWidth();
        box->setSize(FVector2(420, 100));
        box->performLayout();
        CHECK_FLOAT_EQ(fill->getWidth(), oldWidth + 120.0f, 0.001f);
    }
    destroyWidgetTree(initial);
    destroyWidgetTree(runtime);
    destroyWidgetTree(clone);
}

// L4 — Loader parity: VBox.setGravity. BoxBase::setGravity has existed
// since v1.0; the loader only read spacing/padding before.
TEST_CASE(test_layout_loader_vbox_gravity) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "VBox",
        "id": "v",
        "size": { "w": 200, "h": 200 },
        "spacing": 4,
        "padding": { "left": 2, "top": 2, "right": 2, "bottom": 2 },
        "gravity": "Center",
        "children": [
            { "type": "Button", "id": "b", "size": { "w": 80, "h": 24 } }
        ]
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* vbox = dynamic_cast<VBox*>(root);
    CHECK(vbox != nullptr);
    CHECK(vbox->getGravity() == BoxBase::Gravity::Center);
    destroyWidgetTree(root);
}

// L4 — Loader parity: HBox.setGravity.
TEST_CASE(test_layout_loader_hbox_gravity) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "HBox",
        "id": "h",
        "size": { "w": 200, "h": 200 },
        "gravity": "BottomRight",
        "children": [
            { "type": "Button", "id": "b", "size": { "w": 80, "h": 24 } }
        ]
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* hbox = dynamic_cast<HBox*>(root);
    CHECK(hbox != nullptr);
    CHECK(hbox->getGravity() == BoxBase::Gravity::BottomRight);
    destroyWidgetTree(root);
}

// L4 — Loader parity: unknown gravity string falls back to default.
// Unknown / missing = TopLeft (pre-v1.0 default).
TEST_CASE(test_layout_loader_gravity_default_fallback) {
    UILayoutLoader loader;

    const char* json = R"({
        "type": "VBox",
        "id": "v",
        "gravity": "Bogus",
        "size": { "w": 100, "h": 100 }
    })";

    Widget* root = loader.loadFromString(json);
    CHECK(root != nullptr);
    auto* vbox = dynamic_cast<VBox*>(root);
    CHECK(vbox != nullptr);
    CHECK(vbox->getGravity() == BoxBase::Gravity::TopLeft);
    destroyWidgetTree(root);
}

TEST_CASE(layout_loader_builds_structured_menubar_items_and_shortcuts) {
    UILayoutLoader loader;
    Widget* root = loader.loadFromString(R"json({
        "type": "MenuBar",
        "id": "menu",
        "anchorWidth": 52,
        "menus": [
            { "title": "File", "items": [
                { "text": "Save", "shortcut": "Ctrl+S" }
            ] },
            { "title": "Edit", "items": [
                { "text": "Undo", "shortcut": "Ctrl+Z" },
                { "text": "Delete", "shortcut": "Delete" }
            ] }
        ]
    })json");

    auto* bar = dynamic_cast<MenuBar*>(root);
    CHECK(bar != nullptr);
    CHECK(bar != nullptr && bar->getMenuCount() == 2u);
    CHECK(bar != nullptr && bar->getMenuTitle(0) == L"File");
    CHECK(bar != nullptr && bar->getMenuTitle(1) == L"Edit");
    Menu* edit = bar != nullptr ? bar->getMenu(1) : nullptr;
    CHECK(edit != nullptr);
    CHECK(edit != nullptr && edit->getItemCount() == 2u);
    CHECK(edit == nullptr || edit->getItem(0) == nullptr
          || edit->getItem(0)->getShortcut() == L"Ctrl+Z");
    destroyWidgetTree(root);
}

TEST_CASE(layout_loader_round_trips_nested_menus_and_retranslates_visible_titles) {
    UILayoutLoader loader;
    bool translated = false;
    loader.setTextResolver([&](std::string_view key, std::wstring_view fallback) {
        if (translated && key == "ui.review.file") return std::wstring(L"Fichier");
        if (translated && key == "ui.review.open") return std::wstring(L"Ouvrir");
        return std::wstring(fallback);
    });
    Widget* root = loader.loadFromString(R"({"type":"MenuBar","menus":[
        {"title":"File","titleKey":"ui.review.file","items":[
            {"text":"Recent","submenu":{"type":"Menu","items":[
                {"text":"Projects","submenu":{"type":"Menu","items":[
                    {"text":"Open","textKey":"ui.review.open","shortcut":"Ctrl+O"}
                ]}}
            ]}}
        ]}
    ]})");
    const auto getLeaf = [](MenuBar* bar) -> MenuItem* {
        auto* top = bar == nullptr ? nullptr : bar->getMenu(0);
        auto* first = top == nullptr ? nullptr : top->getItem(0);
        auto* middle = first == nullptr ? nullptr : first->getSubmenu();
        auto* second = middle == nullptr ? nullptr : middle->getItem(0);
        auto* bottom = second == nullptr ? nullptr : second->getSubmenu();
        return bottom == nullptr ? nullptr : bottom->getItem(0);
    };
    auto* bar = dynamic_cast<MenuBar*>(root);
    auto* leaf = getLeaf(bar);
    CHECK(bar && bar->getMenuTitle(0) == L"File");
    CHECK(leaf && leaf->getText() == L"Open" && leaf->getShortcut() == L"Ctrl+O");
    translated = true;
    loader.retranslate(root);
    CHECK(bar && bar->getMenuTitle(0) == L"Fichier");
    CHECK(leaf && leaf->getText() == L"Ouvrir");
    std::string wire;
    CHECK(loader.saveLayoutToString(root, wire));
    destroyWidgetTree(root);
    translated = false;
    Widget* reopened = loader.loadFromString(wire);
    bar = dynamic_cast<MenuBar*>(reopened);
    leaf = getLeaf(bar);
    CHECK(bar && bar->getMenuTitle(0) == L"File");
    CHECK(leaf && leaf->getText() == L"Open" && leaf->getShortcut() == L"Ctrl+O");
    destroyWidgetTree(reopened);
}

TEST_CASE(layout_loader_builds_structured_tabs_and_modals) {
    UILayoutLoader loader;
    Widget* root = loader.loadFromString(R"json({
        "type": "Panel",
        "id": "root",
        "children": [
            {
                "type": "TabControl",
                "id": "tabs",
                "headerHeight": 36,
                "selectedIndex": 1,
                "tabs": [
                    {
                        "label": "General",
                        "content": {
                            "type": "Panel",
                            "id": "page_general",
                            "children": [
                                { "type": "Button", "id": "tab_button",
                                  "text": "Apply" }
                            ]
                        }
                    },
                    {
                        "label": "高级",
                        "content": {
                            "type": "Panel",
                            "id": "page_advanced"
                        }
                    }
                ]
            },
            {
                "type": "TabStrip",
                "id": "strip",
                "tabs": ["One", "Two", "Three"],
                "selectedIndex": 2,
                "tabHeight": 32,
                "spacing": 5,
                "indicatorTweenMs": 175,
                "overflowMode": 1,
                "minTabWidth": 72
            },
            {
                "type": "Modal",
                "id": "modal",
                "dismissOnDimmerClick": false,
                "dimmer": {
                    "scrimColor": { "r": 0.1, "g": 0.2, "b": 0.3, "a": 0.7 }
                },
                "content": {
                    "type": "Panel",
                    "id": "modal_content",
                    "children": [
                        { "type": "TextLabel", "id": "modal_label",
                          "text": "Modal body" }
                    ]
                }
            },
            {
                "type": "ModalDialog",
                "id": "dialog",
                "acceptText": "Confirm",
                "rejectText": "Back",
                "bodyContent": {
                    "type": "Panel",
                    "id": "dialog_body",
                    "children": [
                        { "type": "TextInput", "id": "dialog_input",
                          "text": "value" }
                    ]
                }
            }
        ]
    })json");

    CHECK(root != nullptr);

    auto* tabs = dynamic_cast<TabControl*>(loader.findWidgetById("tabs"));
    CHECK(tabs != nullptr);
    CHECK(tabs != nullptr && tabs->getTabCount() == 2u);
    CHECK(tabs != nullptr && tabs->getTabLabel(1) == L"高级");
    CHECK(tabs != nullptr && tabs->getSelectedIndex() == 1);
    CHECK(tabs != nullptr && tabs->getHeaderHeight() == 36.0f);
    CHECK(tabs != nullptr && tabs->getTabContent(0) ==
        loader.findWidgetById("page_general"));
    CHECK(tabs != nullptr && tabs->getTabContent(1) ==
        loader.findWidgetById("page_advanced"));
    CHECK(loader.findWidgetById("tab_button") != nullptr);
    CHECK(tabs == nullptr || tabs->getTabContent(1) == nullptr ||
        tabs->getTabContent(1)->getParent() == tabs->getBodyPanel());

    auto* strip = dynamic_cast<TabStrip*>(loader.findWidgetById("strip"));
    CHECK(strip != nullptr);
    CHECK(strip != nullptr && strip->getTabCount() == 3);
    CHECK(strip != nullptr && strip->getSelectedIndex() == 2);
    CHECK(strip != nullptr && strip->getTabLabel(2) == L"Three");
    CHECK(strip != nullptr && strip->getOverflowMode() ==
        TabStrip::OverflowMode::Compress);
    CHECK(strip != nullptr && strip->getMinTabWidth() == 72.0f);

    auto* modal = dynamic_cast<Modal*>(loader.findWidgetById("modal"));
    CHECK(modal != nullptr);
    CHECK(modal != nullptr && !modal->isDismissOnDimmerClick());
    CHECK(modal != nullptr && modal->getContent() ==
        loader.findWidgetById("modal_content"));
    CHECK(loader.findWidgetById("modal_label") != nullptr);
    CHECK(modal != nullptr && modal->getDimmer() != nullptr);
    CHECK(modal == nullptr || modal->getDimmer() == nullptr ||
        modal->getDimmer()->getScrimColor().w == 0.7f);

    auto* dialog = dynamic_cast<ModalDialog*>(loader.findWidgetById("dialog"));
    CHECK(dialog != nullptr);
    CHECK(dialog != nullptr && dialog->getAcceptText() == L"Confirm");
    CHECK(dialog != nullptr && dialog->getRejectText() == L"Back");
    CHECK(dialog != nullptr && dialog->getBodyContent() ==
        loader.findWidgetById("dialog_body"));
    CHECK(loader.findWidgetById("dialog_input") != nullptr);

    destroyWidgetTree(root);
}

TEST_CASE(layout_loader_preserves_designer_leaf_and_collection_payloads) {
    UILayoutLoader loader;
    int toggleEvents = 0;
    int textEvents = 0;
    loader.bindControllerEvent("FormController", "toggleOption",
        [&toggleEvents]() { ++toggleEvents; });
    loader.bindControllerEvent("FormController", "editNotes",
        [&textEvents]() { ++textEvents; });
    Widget* root = loader.loadFromString(R"json({
        "type": "Widget",
        "id": "root",
        "children": [
            {
                "type": "RadioButton", "id": "radio", "text": "Option",
                "checked": true, "groupId": 7,
                "controller": "FormController",
                "events": { "onToggled": "toggleOption" }
            },
            {
                "type": "TreeView", "id": "tree", "selectedIndex": 1,
                "itemHeight": 30,
                "tree": [
                    { "label": "Root", "hasChildren": true,
                      "expanded": true, "parentIndex": -1 },
                    { "label": "子项", "hasChildren": false,
                      "expanded": false, "parentIndex": 0 }
                ]
            },
            {
                "type": "RichText", "id": "rich", "defaultFontSize": 16,
                "wrapMode": 1, "alignment": 3, "lineSpacing": 2,
                "runs": [
                    { "text": "Hello ", "fontSize": 16, "bold": true },
                    { "text": "世界", "fontSize": 18, "italic": true }
                ]
            },
            {
                "type": "TextInput", "id": "input", "text": "secret",
                "password": true, "readOnly": true, "maxLength": 12,
                "hAlign": 2
            },
            {
                "type": "TextArea", "id": "area", "text": "line",
                "readOnly": true, "maxLength": 64, "lineHeight": 20,
                "controller": "FormController",
                "events": { "onTextChanged": "editNotes" }
            },
            {
                "type": "Separator", "id": "separator",
                "orientation": "vertical", "thickness": 3, "inset": 4,
                "color": { "r": 0.2, "g": 0.4, "b": 0.6, "a": 1.0 }
            }
        ]
    })json");

    CHECK(root != nullptr);

    auto* radio = dynamic_cast<RadioButton*>(loader.findWidgetById("radio"));
    CHECK(radio != nullptr);
    CHECK(radio != nullptr && radio->getText() == L"Option");
    CHECK(radio != nullptr && radio->isChecked());
    CHECK(radio != nullptr && radio->getGroupId() == 7);
    if (radio != nullptr) radio->setChecked(false);
    CHECK(toggleEvents == 1);

    auto* tree = dynamic_cast<TreeView*>(loader.findWidgetById("tree"));
    CHECK(tree != nullptr);
    CHECK(tree != nullptr && tree->getNodeCount() == 2u);
    CHECK(tree != nullptr && tree->getNodeData(1).label == L"子项");
    CHECK(tree != nullptr && tree->getSelectedIndex() == 1);
    CHECK(tree != nullptr && tree->getItemHeight() == 30.0f);

    auto* rich = dynamic_cast<RichText*>(loader.findWidgetById("rich"));
    CHECK(rich != nullptr);
    CHECK(rich != nullptr && rich->getRunCount() == 2u);
    CHECK(rich != nullptr && rich->getPlainText() == L"Hello 世界");
    CHECK(rich != nullptr && rich->getRun(0).bold);
    CHECK(rich != nullptr && rich->getRun(1).italic);
    CHECK(rich != nullptr && rich->getAlignment() ==
        RichTextAlignment::Justify);

    auto* input = dynamic_cast<TextInput*>(loader.findWidgetById("input"));
    CHECK(input != nullptr);
    CHECK(input != nullptr && input->isPasswordMode());
    CHECK(input != nullptr && input->isReadOnly());
    CHECK(input != nullptr && input->getMaxLength() == 12u);
    CHECK(input != nullptr && input->getHAlign() == TextInput::HAlign::Right);

    auto* area = dynamic_cast<TextArea*>(loader.findWidgetById("area"));
    CHECK(area != nullptr);
    CHECK(area != nullptr && area->isReadOnly());
    CHECK(area != nullptr && area->getMaxLength() == 64u);
    CHECK(area != nullptr && area->getLineHeight() == 20.0f);
    if (area != nullptr) area->setText(L"updated");
    CHECK(textEvents == 1);

    auto* separator = dynamic_cast<Separator*>(
        loader.findWidgetById("separator"));
    CHECK(separator != nullptr);
    CHECK(separator != nullptr && separator->getOrientation() ==
        Separator::Orientation::Vertical);
    CHECK(separator != nullptr && separator->getThickness() == 3.0f);
    CHECK(separator != nullptr && separator->getInset() == 4.0f);

    destroyWidgetTree(root);
}

// AYUI-Audit-2026-08-26 DoS: 64 MiB JSON cap. Pre-fix nlohmann::json::parse
// would happily attempt to materialize a multi-GiB document, exhausting
// memory and stalling the UI thread. The fix in
// Loader/AYLayoutLoader.cpp returns nullptr + logs an error when the
// payload exceeds 64 MiB.
TEST_CASE(layout_loader_rejects_huge_json) {
    UILayoutLoader loader;

    // 65 MiB of "{}" padding — strictly above the 64 MiB cap.
    // Avoid allocating two copies: build the JSON exactly once and
    // hand the same buffer to loadFromString. The cap check uses
    // jsonStr.size() so the literal character count matters, not the
    // parsed shape.
    constexpr size_t kPayloadBytes = 65ULL * 1024 * 1024;
    std::string huge(kPayloadBytes, '{');
    huge.append(1, '}');

    CHECK(huge.size() > kPayloadBytes);

    Widget* root = loader.loadFromString(huge);
    CHECK_NULL(root);

    // Loader's _widgetsById index must not have been mutated by a
    // failed huge-load attempt.
    CHECK(loader.findWidgetById("anything") == nullptr);
}

TEST_SUITE_END
