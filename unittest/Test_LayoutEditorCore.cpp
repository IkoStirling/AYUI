#include "AYTest.h"
#include "AYTestFixtures.h"

#include "AYUI/Button.h"
#include "AYUI/GridPanel.h"
#include "AYUI/LayoutEditor/LayoutCanvasViewport.h"
#include "AYUI/LayoutEditor/LayoutAnimationTimelineView.h"
#include "AYUI/LayoutEditor/LayoutComponentLibrary.h"
#include "AYUI/LayoutEditor/LayoutPropertyEditors.h"
#include "AYUI/LayoutEditor/LayoutDocumentModel.h"
#include "AYUI/LayoutEditor/LayoutEditorSession.h"
#include "AYUI/LayoutEditor/LayoutInteractionModel.h"
#include "AYUI/LayoutEditor/LayoutPreviewModel.h"
#include "AYUI/LayoutEditor/LayoutResponsiveModel.h"
#include "AYUI/LayoutEditor/LayoutResourceCatalog.h"
#include "AYUI/LayoutEditor/LayoutReuseLibrary.h"
#include "AYUI/LayoutEditor/LayoutSelectionModel.h"
#include "AYUI/LayoutEditor/LayoutStyleInspectorModel.h"
#include "AYUI/LayoutEditor/LayoutThemeEditorModel.h"
#include "AYUI/LayoutEditor/LayoutStructuredContentModel.h"
#include "AYUI/LayoutEditor/LayoutValidationModel.h"
#include "AYUI/LayoutEditor/WidgetAuthoringRegistry.h"
#include "AYUI/LayoutLoader.h"
#include "AYUI/ListView.h"
#include "AYUI/Menu.h"
#include "AYUI/MenuBar.h"
#include "AYUI/MenuItem.h"
#include "AYUI/ModalDialog.h"
#include "AYUI/MockRenderer.h"
#include "AYUI/Image.h"
#include "AYUI/Panel.h"
#include "AYUI/RichText.h"
#include "AYUI/Style.h"
#include "AYUI/TabControl.h"
#include "AYUI/TextInput.h"
#include "AYUI/TreeView.h"
#include "AYUI/UIAnimation.h"
#include "AYUI/UIManager.h"
#include "AYUI/Widget.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

using namespace ayt::math;
using namespace ayt::ui;

TEST_SUITE(AYUI_LayoutEditorCore)

TEST_CASE(canvas_viewport_round_trips_document_coordinates) {
    LayoutCanvasViewport viewport;
    viewport.setPosition({10.0f, 20.0f});
    viewport.setSize({400.0f, 300.0f});
    viewport.setView(2.0f, {5.0f, -3.0f});

    const FVector2 screen = viewport.documentToScreen(FVector2(20.0f, 40.0f));
    CHECK_FLOAT_EQ(screen.x, 35.0f, 1e-5f);
    CHECK_FLOAT_EQ(screen.y, 57.0f, 1e-5f);
    const FVector2 document = viewport.screenToDocument(screen);
    CHECK_FLOAT_EQ(document.x, 20.0f, 1e-5f);
    CHECK_FLOAT_EQ(document.y, 40.0f, 1e-5f);
}

TEST_CASE(document_model_indexes_ids_and_rejects_duplicates) {
    Button first;
    Button second;
    first.setId("first");
    second.setId("second");

    LayoutDocumentModel document;
    document.setRoot(&first);
    document.rebuildIndex({&first, &second});
    CHECK(document.findById("first") == &first);
    CHECK(document.findById("second") == &second);
    CHECK(document.validateId("renamed", &first));
    CHECK_FALSE(document.validateId("second", &first));
    CHECK_FALSE(document.validateId("__le_overlay", &first));

    second.setId("first");
    document.rebuildIndex({&first, &second});
    CHECK(document.hasDuplicateIds());
    CHECK_FALSE(document.validateId("first", &first));
}

TEST_CASE(selection_model_owns_primary_and_multi_selection_invariants) {
    Button first;
    Button second;
    LayoutSelectionModel selection;
    selection.setSingle(&first);
    CHECK(selection.primary() == &first);
    CHECK(selection.items().size() == 1u);
    CHECK(selection.add(&second));
    CHECK(selection.primary() == &second);
    CHECK(selection.contains(&first));
    CHECK(selection.remove(&second));
    CHECK(selection.primary() == &first);
    selection.prune([&](Widget* widget) { return widget == &second; });
    CHECK(selection.items().empty());
    CHECK(selection.primary() == nullptr);
}

TEST_CASE(layout_session_uses_shared_history_for_structural_edits) {
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(800.0f, 600.0f);

    Panel chrome;
    chrome.setSize({800.0f, 600.0f});
    auto* canvasHost = new Panel();
    canvasHost->setId("canvas_host");
    canvasHost->setSize({600.0f, 500.0f});
    chrome.addChild(canvasHost);

    LayoutEditorSession session;
    CHECK(session.attach(ui, &chrome));
    CHECK_FALSE(session.canUndo());
    CHECK_FALSE(session.isDirty());
    session.addWidget("Button");
    CHECK(session.canUndo());
    CHECK(session.isDirty());
    session.undo();
    CHECK_FALSE(session.canUndo());
    CHECK(session.canRedo());
    CHECK_FALSE(session.isDirty());
    session.redo();
    CHECK(session.canUndo());
    CHECK_FALSE(session.canRedo());
    CHECK(session.isDirty());
    session.detach();
    ui.shutdown();
}

TEST_CASE(opening_a_layout_from_the_menu_confirms_unsaved_edits) {
    ayt::test::ScratchDirectory scratch("layout-open-dirty");
    const auto first = scratch.path() / "first.ui.json";
    const auto second = scratch.path() / "second.ui.json";
    std::ofstream(first) << R"({"type":"Panel","id":"First","size":{"w":400,"h":300}})";
    std::ofstream(second) << R"({"type":"Panel","id":"Second","size":{"w":400,"h":300}})";
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360.0f, 820.0f);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR)
        / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    const bool loaded = ui.loadLayout(chrome.lexically_normal().string());
    CHECK(loaded);
    if (!loaded) return;

    LayoutEditorSession session;
    const bool opened = session.attach(ui, ui.root()) && session.open(first.string());
    CHECK(opened);
    if (!opened) return;
    auto* bar = dynamic_cast<MenuBar*>(ui.findById("designer_menubar"));
    CHECK(bar != nullptr && bar->getMenu(0) != nullptr);
    if (!bar || !bar->getMenu(0)) return;
    auto* openItem = bar->getMenu(0)->getItem(0);
    CHECK(openItem != nullptr);
    if (!openItem) return;

    session.addWidget("Button");
    int pickerCalls = 0;
    session.setOpenPathPicker([&] {
        return ++pickerCalls == 1 ? std::string{} : second.string();
    });
    const auto requestOpen = [&]() -> ModalDialog* {
        openItem->handleClick();
        session.pumpDeferred();
        for (Widget* widget : ui.getOverlayRoot()->getChildren()) {
            if (widget->getId() == "designer_unsaved_open")
                return dynamic_cast<ModalDialog*>(widget);
        }
        return nullptr;
    };
    const auto checkEdits = [&] {
        CHECK(session.documentRoot()->getId() == "First");
        CHECK(session.isDirty());
        CHECK(session.canUndo());
    };

    auto* dialog = requestOpen();
    CHECK(dialog != nullptr && dialog->isOpen());
    CHECK_INT_EQ(pickerCalls, 0);
    if (!dialog) return;
    dialog->rejectDialog();
    session.pumpDeferred();
    CHECK_INT_EQ(pickerCalls, 0);
    checkEdits();

    dialog = requestOpen();
    CHECK(dialog != nullptr && dialog->isOpen());
    if (!dialog) return;
    dialog->acceptDialog();
    session.pumpDeferred();
    CHECK_INT_EQ(pickerCalls, 1);
    checkEdits();

    dialog = requestOpen();
    CHECK(dialog != nullptr && dialog->isOpen());
    if (!dialog) return;
    dialog->acceptDialog();
    session.pumpDeferred();
    CHECK_INT_EQ(pickerCalls, 2);
    CHECK(session.documentRoot()->getId() == "Second");
    CHECK_FALSE(session.isDirty());
    CHECK_FALSE(session.canUndo());
    CHECK(requestOpen() == nullptr);
    CHECK_INT_EQ(pickerCalls, 3);
    session.detach();
    ui.shutdown();
}

TEST_CASE(theme_switch_requires_discard_confirmation) {
    ayt::test::ScratchDirectory scratch("layout-theme-open-dirty");
    const auto first = scratch.path() / "first.theme.json";
    const auto second = scratch.path() / "second.theme.json";
    std::ofstream(first) << R"({"tokens":{"space":{"md":8}}})";
    std::ofstream(second) << R"({"tokens":{"space":{"md":12}}})";
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360, 820);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR) / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    if (!ui.loadLayout(chrome.lexically_normal().string())) { CHECK(false); return; }
    LayoutEditorSession session;
    if (!session.attach(ui, ui.root())) { CHECK(false); return; }
    CHECK(session.openThemeDocument(first.string()));
    auto* key = dynamic_cast<TextInput*>(ui.findById("theme_token_key"));
    auto* value = dynamic_cast<TextInput*>(ui.findById("theme_token_value"));
    auto* apply = dynamic_cast<Button*>(ui.findById("btn_theme_token_apply"));
    CHECK(key != nullptr && value != nullptr && apply != nullptr);
    if (!key || !value || !apply) return;
    key->setText(L"space.md");
    value->setText(L"24");
    const auto bounds = apply->getWorldBounds();
    const UIMouseEvent click((bounds.getMin() + bounds.getMax()) * 0.5f, 0);
    apply->onMouseButtonDown(click);
    apply->onMouseButtonUp(click);
    CHECK_FLOAT_EQ(session.themeEditorModel().buildPreviewTheme().getFloatToken("space.md"), 24, 0.001f);
    CHECK(!session.openThemeDocument(second.string()));
    CHECK(session.themeDocumentPath() == first.string());
    ModalDialog* confirmation = nullptr;
    for (Widget* widget : ui.getOverlayRoot()->getChildren()) {
        if (widget->getId() == "designer_unsaved_open") confirmation = dynamic_cast<ModalDialog*>(widget);
    }
    CHECK_NOT_NULL(confirmation);
    if (!confirmation) return;
    confirmation->rejectDialog();
    CHECK_FLOAT_EQ(session.themeEditorModel().buildPreviewTheme().getFloatToken("space.md"), 24, 0.001f);
    CHECK(!session.openThemeDocument(second.string()));
    confirmation->acceptDialog();
    CHECK(session.themeDocumentPath() == second.string());
    CHECK_FLOAT_EQ(session.themeEditorModel().buildPreviewTheme().getFloatToken("space.md"), 12, 0.001f);
}

TEST_CASE(component_and_reusable_libraries_reject_entries_beyond_read_limits) {
    const std::string button = R"({"type":"Button","id":"button"})";
    LayoutReuseLibrary reusable;
    LayoutComponentLibrary components;
    bool reusableAccepted = true;
    bool componentsAccepted = true;
    for (int i = 0; i < 256; ++i) reusableAccepted &= reusable.defineJson("block" + std::to_string(i), button);
    for (int i = 0; i < 1024; ++i) {
        componentsAccepted &= components.defineJson({"part" + std::to_string(i), {}, {}, {}, {}, button});
    }
    CHECK(reusableAccepted && componentsAccepted);
    CHECK(!reusable.defineJson("overflow", button));
    CHECK(!components.defineJson({"overflow", {}, {}, {}, {}, button}));
    CHECK(reusable.defineJson("block100", button));
    CHECK(components.defineJson({"part100", {}, {}, {}, {}, button}));
    Panel root;
    LayoutReuseLibrary reopenedReusable;
    std::string documentRoot;
    CHECK(reopenedReusable.decodeDocument(reusable.encodeDocument(&root, false), documentRoot));
    CHECK(reopenedReusable.blocks().size() == 256u);
    LayoutComponentLibrary reopenedComponents;
    CHECK(reopenedComponents.deserialize(components.serialize(false)));
    CHECK(reopenedComponents.size() == 1024u);
}

TEST_CASE(component_override_keeps_its_widget_through_reorder_and_rebase) {
    LayoutComponentLibrary library;
    const std::string original = R"({"type":"Panel","children":[{"type":"Button","id":"primary","text":"Confirm"},
       {"type":"Button","id":"secondary","text":"Cancel"}]})";
    const std::string reordered = R"({"type":"Panel","children":[{"type":"Button","id":"secondary","text":"Cancel"},
       {"type":"Button","id":"primary","text":"Confirm"}]})";
    CHECK(library.defineJson({"dialog", {}, {}, {}, {}, original}));
    LayoutComponentInstance instance;
    CHECK(library.createInstance("dialog", instance));
    instance.overrides.push_back({"/children/0/text", "\"Proceed\""});
    LayoutComponentInstance reopened;
    CHECK(LayoutComponentLibrary::deserializeInstance(LayoutComponentLibrary::serializeInstance(instance), reopened));
    auto legacy = reopened;
    legacy.overrides.front().targetWidgetId.clear();
    legacy.overrides.front().pathWithinWidget.clear();
    const auto oldRevision = legacy.sourceRevision;
    CHECK(library.defineJson({"dialog", {}, {}, {}, {}, reordered}));
    const auto conflict = library.rebase(legacy);
    CHECK(conflict.widget == nullptr && !conflict.conflicts.empty());
    CHECK(legacy.sourceRevision == oldRevision);
    for (auto result : {library.rebase(reopened), library.materialize(reopened)}) {
        CHECK(result.widget != nullptr && result.conflicts.empty());
        if (!result.widget) continue;
        const auto& kids = result.widget->getChildren();
        auto* secondary = dynamic_cast<Button*>(kids.at(0));
        auto* primary = dynamic_cast<Button*>(kids.at(1));
        CHECK(secondary && secondary->getId() == "secondary" && secondary->getText() == L"Cancel");
        CHECK(primary && primary->getId() == "primary" && primary->getText() == L"Proceed");
        destroyWidgetTree(result.widget);
    }
}

TEST_CASE(designer_grid_insertion_skips_spanned_slots) {
    ayt::test::ScratchDirectory scratch("layout-grid-span-insert");
    const auto file = scratch.path() / "grid.ui.json";
    std::ofstream(file) << R"({"type":"GridPanel","id":"grid","rowCount":2,"columnCount":2,
        "size":{"w":240,"h":160},"cells":[{"row":0,"col":0,"colSpan":2,
        "content":{"id":"span","type":"Button"}}]})";
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360, 820);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR) / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    if (!ui.loadLayout(chrome.lexically_normal().string())) { CHECK(false); return; }
    LayoutEditorSession session;
    if (!session.attach(ui, ui.root()) || !session.open(file.string())) { CHECK(false); return; }
    auto* grid = dynamic_cast<GridPanel*>(session.documentRoot());
    CHECK_NOT_NULL(grid);
    if (!grid) return;
    session.select(grid);
    session.addWidget("Button");
    const auto* first = grid->findCell(0, 0);
    auto* newButton = grid->getCell(1, 0);
    CHECK(first != nullptr && first->widget->getId() == "span" && first->colSpan == 2);
    CHECK(grid->getCell(0, 1) == nullptr);
    CHECK(newButton != nullptr && newButton == session.selected());
    if (first && newButton) CHECK(first->widget->getWorldBounds().maxY <= newButton->getWorldBounds().minY);
}

TEST_CASE(designer_texture_refresh_replaces_existing_preview_for_the_same_key) {
    ayt::test::ScratchDirectory scratch("layout-texture-refresh");
    const auto file = scratch.path() / "image.ui.json";
    std::ofstream(file) << R"({"type":"Image","id":"preview","textureName":"sealed.preview.unique"})";
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360, 820);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR) / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    if (!ui.loadLayout(chrome.lexically_normal().string())) { CHECK(false); return; }
    int oldTexture = 1;
    int newTexture = 2;
    int calls = 0;
    std::string previewPath = "old.png";
    LayoutEditorSession session;
    if (!session.attach(ui, ui.root())) { CHECK(false); return; }
    session.setTextureResourceProvider([&] {
        return std::vector<LayoutTextureResource>{{"sealed.preview.unique", L"Preview", previewPath}};
    });
    session.setTexturePreviewLoader([&](const std::string& path) {
        ++calls;
        ImageTextureHandle texture;
        texture.handle = path == "old.png" ? &oldTexture : &newTexture;
        texture.width = texture.height = 16;
        return texture;
    });
    CHECK(session.open(file.string()));
    auto* image = dynamic_cast<Image*>(session.documentRoot());
    CHECK_NOT_NULL(image);
    if (!image) return;
    CHECK(image->getTexture().handle == &oldTexture);
    const int before = calls;
    previewPath = "new.png";
    session.refreshTextureResources();
    CHECK(calls > before);
    CHECK(image->getTexture().handle == &newTexture);
    CHECK(image->getTextureName() == "sealed.preview.unique");
}

TEST_CASE(designer_animation_drag_crosses_distinct_keys_and_stops_before_target_delete) {
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360, 820);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR) / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    if (!ui.loadLayout(chrome.lexically_normal().string())) { CHECK(false); return; }
    LayoutEditorSession session;
    if (!session.attach(ui, ui.root())) { CHECK(false); return; }
    session.addWidget("Button");
    CHECK_NOT_NULL(session.selected());
    if (!session.selected()) return;
    const auto target = session.selected()->getId();
    CHECK(session.createAnimationClip("Motion"));
    CHECK(session.addAnimationTrack(0, UIAnimationProperty::Opacity));
    CHECK(session.captureAnimationKeyframe(0, 0, 0.0f, AnimationCurve::Linear));
    session.selected()->setOpacity(0.4f);
    CHECK(session.captureAnimationKeyframe(0, 0, 100.0f, AnimationCurve::Linear));
    CHECK(session.beginAnimationKeyframeDrag(0, 0, 0));
    CHECK(session.updateAnimationKeyframeDrag(100.0f) == 0);
    CHECK(session.updateAnimationKeyframeDrag(160.0f) == 1);
    session.endAnimationKeyframeDrag();
    const auto& keys = session.animationLibrary().clips().at(0).tracks.at(0).keyframes;
    CHECK(keys.size() == 2u);
    if (keys.size() == 2u) {
        CHECK_FLOAT_EQ(keys[0].timeMs, 100.0f, 0.001f);
        CHECK_FLOAT_EQ(keys[0].value.x, 0.4f, 0.001f);
        CHECK_FLOAT_EQ(keys[1].timeMs, 160.0f, 0.001f);
    }
    CHECK(session.playAnimationPreview(0));
    session.selectById(target);
    session.deleteSelected();
    CHECK(!session.isAnimationPreviewing());
    CHECK(!session.isAnimationPreviewPlaying());
    if (!session.isAnimationPreviewPlaying()) session.pumpDeferred(0.2f);
    session.undo();
    session.selectById(target);
    CHECK(session.selected() != nullptr && session.selected()->getId() == target);
}

TEST_CASE(saving_with_a_focused_submitted_property_keeps_undo_and_redo) {
    ayt::test::ScratchDirectory scratch("layout-property-save-history");
    const auto path = (scratch.path() / "layout.ui.json").string();
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360.0f, 820.0f);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR)
        / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    const bool loaded = ui.loadLayout(chrome.lexically_normal().string());
    CHECK(loaded);
    if (!loaded) return;

    LayoutEditorSession session;
    const bool attached = session.attach(ui, ui.root());
    CHECK(attached);
    if (!attached) return;
    session.addWidget("Button");
    auto* width = dynamic_cast<TextInput*>(ui.findById("prop_w"));
    CHECK(session.selected() != nullptr && width != nullptr);
    if (session.selected() == nullptr || width == nullptr) return;
    const float originalWidth = session.selected()->getSize().x;
    CHECK(session.saveAs(path));

    ui.setFocus(width);
    width->setText(L"237");
    width->onKeyDown(UIKey_Enter);
    CHECK_FLOAT_EQ(session.selected()->getSize().x, 237.0f, 1e-5f);
    CHECK(ui.getFocusedWidget() == width);
    ui.onKeyDown(UIKey_Control);
    CHECK(session.onKeyDown(UIKey_S));
    ui.onKeyUp(UIKey_Control);
    session.pumpDeferred();
    CHECK_FALSE(session.isDirty());

    session.undo();
    CHECK_FLOAT_EQ(session.selected()->getSize().x, originalWidth, 1e-5f);
    CHECK(session.isDirty());
    session.redo();
    CHECK_FLOAT_EQ(session.selected()->getSize().x, 237.0f, 1e-5f);
    CHECK_FALSE(session.isDirty());
    ui.setFocus(nullptr);
    session.detach();
    ui.shutdown();
}

TEST_CASE(saving_and_recovery_use_authored_state_during_editor_preview) {
    ayt::test::ScratchDirectory scratch("designer-authored-save");
    const auto saved = (scratch.path() / "saved.ui.json").string();
    const auto recovery = (scratch.path() / "recovery.ui.json").string();
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360.0f, 820.0f);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR)
        / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    const bool loaded = ui.loadLayout(chrome.lexically_normal().string());
    CHECK(loaded);
    if (!loaded) return;

    LayoutEditorSession session;
    const bool attached = session.attach(ui, ui.root());
    CHECK(attached);
    if (!attached) return;
    session.addWidget("TextInput");
    CHECK_NOT_NULL(session.selected());
    if (!session.selected()) return;
    const auto inputId = session.selected()->getId();
    session.addWidget("Button");
    auto* button = session.selected();
    CHECK_NOT_NULL(button);
    if (!button) return;
    const auto buttonId = button->getId();
    const auto authoredSize = session.documentRoot()->getSize();

    CHECK(session.createAnimationClip("fade"));
    CHECK(session.addAnimationTrack(0, UIAnimationProperty::Opacity));
    button->setOpacity(0.2f);
    CHECK(session.captureAnimationKeyframe(0, 0, 0.0f, AnimationCurve::Linear));
    button->setOpacity(0.8f);
    CHECK(session.captureAnimationKeyframe(0, 0, 1000.0f, AnimationCurve::Linear));

    LayoutPreviewSettings preview;
    preview.followDocumentSize = false;
    preview.pixelWidth = 1234;
    preview.pixelHeight = 734;
    session.setPreviewSettings(preview);
    CHECK(session.previewAnimationFrame(0, 0.0f));
    const auto previewSize = session.documentRoot()->getSize();
    CHECK_FLOAT_EQ(button->getOpacity(), 0.2f, 1e-5f);
    CHECK(session.saveAs(saved));
    CHECK(session.writeRecoveryCopy(recovery));
    CHECK_FLOAT_EQ(button->getOpacity(), 0.2f, 1e-5f);
    CHECK_FLOAT_EQ(session.documentRoot()->getSize().x, previewSize.x, 1e-5f);
    CHECK(session.isAnimationPreviewing());

    for (const auto& path : {saved, recovery}) {
        UILayoutLoader loader;
        Widget* restored = loader.loadFromFile(path);
        CHECK_NOT_NULL(restored);
        if (!restored) continue;
        CHECK_FLOAT_EQ(restored->getSize().x, authoredSize.x, 1e-5f);
        CHECK_FLOAT_EQ(restored->getSize().y, authoredSize.y, 1e-5f);
        auto* savedButton = loader.findWidgetById(buttonId);
        auto* savedInput = dynamic_cast<TextInput*>(loader.findWidgetById(inputId));
        CHECK_NOT_NULL(savedButton);
        CHECK_NOT_NULL(savedInput);
        if (savedButton) CHECK_FLOAT_EQ(savedButton->getOpacity(), 0.8f, 1e-5f);
        if (savedInput) CHECK_FALSE(savedInput->isReadOnly());
        destroyWidgetTree(restored);
    }

    session.selectById(inputId);
    session.setMode(LayoutEditorSession::Mode::Interact);
    auto* input = dynamic_cast<TextInput*>(session.selected());
    CHECK_NOT_NULL(input);
    if (input) CHECK_FALSE(input->isReadOnly());
    session.setMode(LayoutEditorSession::Mode::Edit);
    session.selectById(inputId);
    session.setMode(LayoutEditorSession::Mode::Interact);
    input = dynamic_cast<TextInput*>(session.selected());
    CHECK_NOT_NULL(input);
    if (input) CHECK_FALSE(input->isReadOnly());
    session.setMode(LayoutEditorSession::Mode::Edit);
    session.selectById(inputId);
    session.applyProperty("readOnly", L"true");
    session.setMode(LayoutEditorSession::Mode::Interact);
    input = dynamic_cast<TextInput*>(session.selected());
    CHECK_NOT_NULL(input);
    if (input) CHECK(input->isReadOnly());
    session.setMode(LayoutEditorSession::Mode::Edit);
    session.detach();
    ui.shutdown();
}

TEST_CASE(designer_keeps_text_undo_distinct_and_reopens_a_unicode_duplicate) {
    ayt::test::ScratchDirectory scratch("designer-command-roundtrip");
    const auto utf8Path = (scratch.path() / u8"layout-\u0141.ui.json").u8string();
    const std::string path(utf8Path.begin(), utf8Path.end());
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360.0f, 820.0f);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR)
        / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    const bool loaded = ui.loadLayout(chrome.lexically_normal().string());
    CHECK(loaded);
    if (!loaded) return;

    LayoutEditorSession session;
    const bool attached = session.attach(ui, ui.root());
    CHECK(attached);
    if (!attached) return;
    session.addWidget("Panel");
    auto* original = session.selected();
    CHECK_NOT_NULL(original);
    if (!original) return;
    const auto originalId = original->getId();
    session.addWidget("Button");
    session.selectById(originalId);
    session.addWidget("Button");
    session.selectById(originalId);
    session.duplicateSelection();
    auto* duplicate = session.selected();
    CHECK(duplicate != nullptr && duplicate != original);
    if (!duplicate) return;
    CHECK(duplicate->getChildren().size() == 2u);
    if (duplicate->getChildren().size() == 2u) {
        CHECK(duplicate->getChildren()[0]->getId()
              != duplicate->getChildren()[1]->getId());
    }
    const auto duplicateId = duplicate->getId();
    CHECK(session.saveAs(path));

    auto* search = dynamic_cast<TextInput*>(ui.findById("hierarchy_search"));
    CHECK_NOT_NULL(search);
    if (search) {
        ui.setFocus(search);
        search->setText(L"A");
        search->onKeyDown(UIKey_End);
        CHECK(ui.onTextInput(L'B'));
        CHECK(search->getText() == L"AB");
        ui.onKeyDown(UIKey_Control);
        const bool handledByDesigner = session.onKeyDown(UIKey_Z);
        CHECK_FALSE(handledByDesigner);
        if (!handledByDesigner) CHECK(ui.onKeyDown(UIKey_Z));
        ui.onKeyUp(UIKey_Control);
        CHECK(search->getText() == L"A");
        CHECK_FALSE(session.isDirty());
        ui.setFocus(nullptr);
    }
    CHECK(session.open(path));
    session.selectById(duplicateId);
    CHECK(session.selected() != nullptr && session.selected()->getId() == duplicateId);
    session.detach();
    ui.shutdown();
}

TEST_CASE(designer_rejects_partial_and_nonfinite_authored_values) {
    ayt::test::ScratchDirectory scratch("designer-invalid-values");
    const auto path = (scratch.path() / "valid.ui.json").string();
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360.0f, 820.0f);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR)
        / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    const bool loaded = ui.loadLayout(chrome.lexically_normal().string());
    CHECK(loaded);
    if (!loaded) return;

    LayoutEditorSession session;
    const bool attached = session.attach(ui, ui.root());
    CHECK(attached);
    if (!attached) return;
    session.addWidget("Image");
    auto* image = dynamic_cast<Image*>(session.selected());
    CHECK_NOT_NULL(image);
    if (!image) return;
    const auto imageId = image->getId();
    session.applyProperty("x", L" 75 ");
    CHECK_FLOAT_EQ(image->getPosition().x, 75.0f, 1e-5f);
    session.applyProperty("x", L"12oops");
    CHECK_FLOAT_EQ(image->getPosition().x, 75.0f, 1e-5f);
    session.applyProperty("x", L"nan");
    CHECK_FLOAT_EQ(image->getPosition().x, 75.0f, 1e-5f);

    session.applyProperty("imageTint", L"#112233FF");
    const auto tint = image->getColor();
    CHECK_FLOAT_EQ(tint.x, 17.0f / 255.0f, 1e-5f);
    session.applyProperty("imageTint", L"#1122GG");
    CHECK(image->getColor() == tint);
    CHECK(session.saveAs(path));
    CHECK(session.open(path));
    session.selectById(imageId);
    auto* restored = dynamic_cast<Image*>(session.selected());
    CHECK_NOT_NULL(restored);
    if (restored) CHECK_FLOAT_EQ(restored->getPosition().x, 75.0f, 1e-5f);
    session.detach();
    ui.shutdown();
}

TEST_CASE(authoring_registry_is_the_single_palette_and_schema_source) {
    WidgetAuthoringRegistry& registry = WidgetAuthoringRegistry::get();
    std::unordered_set<std::string> types;
    std::unordered_set<std::string> buttons;
    int missingMetadata = 0;
    for (const WidgetAuthoringDescriptor& descriptor : registry.descriptors()) {
        if (!types.insert(descriptor.typeName).second ||
            descriptor.idPrefix.empty() || descriptor.icon == nullptr ||
            !descriptor.properties.contains(AuthoringProperty::Id) ||
            !descriptor.properties.contains(AuthoringProperty::Style)) {
            ++missingMetadata;
        }
        if (!descriptor.paletteButtonId.empty() &&
            !buttons.insert(descriptor.paletteButtonId).second) {
            ++missingMetadata;
        }
    }
    CHECK(missingMetadata == 0);
    CHECK(registry.descriptors().size() == 27u);

    int id = 0;
    Widget* created = registry.create("GridPanel",
        [&id](const std::string& prefix, Widget*) {
            return prefix + "_" + std::to_string(++id);
        });
    auto* grid = dynamic_cast<GridPanel*>(created);
    CHECK_NOT_NULL(grid);
    if (grid != nullptr) {
        CHECK(grid->getRowCount() == 2);
        CHECK(grid->getColumnCount() == 2);
        CHECK(registry.findForWidget(grid)->typeName == "GridPanel");
    }
    destroyWidgetTree(created);
}

TEST_CASE(authoring_registry_reloads_plugin_toolbox_and_inspector_schema_atomically) {
    WidgetAuthoringRegistry& registry = WidgetAuthoringRegistry::get();
    WidgetAuthoringDescriptor plugin;
    plugin.typeName = "ExamplePluginPanel";
    plugin.displayName = "Example Panel";
    plugin.paletteButtonId = "plugin_example_panel";
    plugin.idPrefix = "example";
    plugin.defaultSize = {180.0f, 96.0f};
    plugin.iconPath = "M4 4h16v16H4z";
    plugin.properties = PropertySchema{
        AuthoringProperty::Id, AuthoringProperty::Width,
        AuthoringProperty::Height, AuthoringProperty::Style};
    plugin.matches = [](const Widget& widget) {
        return dynamic_cast<const Panel*>(&widget) != nullptr;
    };

    std::string error;
    CHECK(registry.replaceOwnerDescriptors(
        "test.example.plugin", {plugin}, &error));
    const WidgetAuthoringDescriptor* registered =
        registry.find("ExamplePluginPanel");
    CHECK_NOT_NULL(registered);
    CHECK(registered != nullptr
          && registered->ownerId == "test.example.plugin");
    CHECK(registered != nullptr
          && registered->properties.contains(AuthoringProperty::Style));
    CHECK(registry.findByPaletteButton("plugin_example_panel") == registered);

    WidgetAuthoringDescriptor replacement = plugin;
    replacement.displayName = "Example Panel v2";
    replacement.defaultSize = {240.0f, 120.0f};
    CHECK(registry.replaceOwnerDescriptors(
        "test.example.plugin", {replacement}, &error));
    registered = registry.find("ExamplePluginPanel");
    CHECK(registered != nullptr && registered->displayName == "Example Panel v2");
    CHECK(registered != nullptr
          && registered->defaultSize.x == 240.0f);

    WidgetAuthoringDescriptor conflict = plugin;
    conflict.typeName = "Button";
    conflict.paletteButtonId = "plugin_illegal_button";
    CHECK_FALSE(registry.replaceOwnerDescriptors(
        "test.example.plugin", {conflict}, &error));
    // Failed reload restores the previous plugin contribution.
    CHECK(registry.find("ExamplePluginPanel") != nullptr);
    CHECK(registry.find("Button") != nullptr
          && registry.find("Button")->ownerId == "AYUI.Core");
    CHECK(registry.unregisterOwner("test.example.plugin"));
    CHECK(registry.find("ExamplePluginPanel") == nullptr);
    CHECK_FALSE(registry.unregisterOwner("AYUI.Core"));
}

TEST_CASE(property_schema_carries_editor_types_constraints_and_enum_options) {
    const PropertyFieldSchema& width =
        propertyFieldSchema(AuthoringProperty::Width);
    CHECK(width.editorKind == PropertyEditorKind::Number);
    CHECK(width.hasRange);
    CHECK_FLOAT_EQ(width.minimum, 8.0f, 1e-5f);
    CHECK_FLOAT_EQ(width.step, 1.0f, 1e-5f);

    const PropertyFieldSchema& selection =
        propertyFieldSchema(AuthoringProperty::SelectionMode);
    CHECK(selection.editorKind == PropertyEditorKind::Enum);
    CHECK(selection.enumOptions.size() == 2u);
    CHECK(selection.displayName != nullptr);
    if (selection.displayName != nullptr) {
        CHECK(std::string(selection.displayName) == "Selection");
    }
    if (selection.enumOptions.size() == 2u) {
        CHECK(selection.enumOptions[0] == "Single");
        CHECK(selection.enumOptions[1] == "Extended");
    }
    CHECK(findPropertyFieldSchema("imageTint") != nullptr);
    CHECK(findPropertyFieldSchema("richWrapMode") != nullptr);
    CHECK(findPropertyFieldSchema("notAProperty") == nullptr);

    int generatedRows = 0;
    for (const PropertyFieldSchema& schema : allPropertyFieldSchemas()) {
        if (schema.displayName != nullptr) ++generatedRows;
    }
    CHECK(generatedRows == 51);
    CHECK(width.displayName != nullptr);
    if (width.displayName != nullptr) {
        CHECK(std::string(width.displayName) == "Width");
    }
    const PropertyFieldSchema& padding =
        propertyFieldSchema(AuthoringProperty::Padding);
    CHECK(padding.rowKind == PropertyRowKind::Vector4);
    CHECK(padding.componentControlIds.size() == 4u);

    WidgetAuthoringRegistry& registry = WidgetAuthoringRegistry::get();
    const WidgetAuthoringDescriptor* slider = registry.find("Slider");
    const WidgetAuthoringDescriptor* image = registry.find("Image");
    const WidgetAuthoringDescriptor* scroll = registry.find("ScrollView");
    const WidgetAuthoringDescriptor* rich = registry.find("RichText");
    CHECK_NOT_NULL(slider);
    CHECK_NOT_NULL(image);
    CHECK_NOT_NULL(scroll);
    CHECK_NOT_NULL(rich);
    if (slider != nullptr) {
        CHECK(slider->properties.contains(AuthoringProperty::ValueMin));
        CHECK(slider->properties.contains(AuthoringProperty::ValueMax));
        CHECK(slider->properties.contains(AuthoringProperty::Value));
    }
    if (image != nullptr) {
        CHECK(image->properties.contains(AuthoringProperty::ImageTint));
        CHECK(image->properties.contains(AuthoringProperty::ImageUvMaxY));
    }
    if (scroll != nullptr) {
        CHECK(scroll->properties.contains(
            AuthoringProperty::VerticalScrollBarVisibility));
    }
    if (rich != nullptr) {
        CHECK(rich->properties.contains(AuthoringProperty::RichTextWrapMode));
        CHECK(rich->properties.contains(AuthoringProperty::MaxLines));
    }
}

TEST_CASE(layout_property_editors_expose_stable_value_controls) {
    LayoutColorPropertyEditor color("color_value");
    CHECK_NOT_NULL(color.valueInput());
    CHECK_NOT_NULL(color.swatchButton());
    color.setColor(FVector4(0.25f, 0.5f, 0.75f, 1.0f));
    CHECK(color.valueInput()->getId() == "color_value");
    CHECK(color.valueInput()->getText() == L"#4080BFFF");

    LayoutResourcePropertyEditor resource("resource_value");
    CHECK_NOT_NULL(resource.valueInput());
    CHECK_NOT_NULL(resource.browseButton());
    CHECK_NOT_NULL(resource.clearButton());
    CHECK(resource.valueInput()->getId() == "resource_value");
    CHECK(resource.browseButton()->getId() == "btn_pick_texture");
    CHECK(resource.clearButton()->getId() == "btn_clear_texture");

    LayoutVectorPropertyEditor vector(
        {"vec_x", "vec_y"}, {"X", "Y"});
    CHECK(vector.inputs().size() == 2u);
    if (vector.inputs().size() == 2u) {
        CHECK(vector.inputs()[0]->getId() == "vec_x");
        CHECK(vector.inputs()[0]->getPlaceholder() == L"X");
        CHECK(vector.inputs()[1]->getId() == "vec_y");
        CHECK(vector.inputs()[1]->getPlaceholder() == L"Y");
    }
}

TEST_CASE(structured_content_model_edits_lists_trees_tabs_and_rich_runs) {
    LayoutStructuredContentModel model;

    ListView list;
    list.setItems({L"One", L"Two"});
    model.bind(&list);
    model.setSelectedIndex(0);
    CHECK(model.add(L"Inserted"));
    CHECK(model.entries().size() == 3u);
    CHECK(model.setSelectedLabel(L"Renamed"));
    CHECK(list.getItemsRef()[1] == L"Renamed");
    CHECK(model.moveSelected(1));
    CHECK(list.getItemsRef()[2] == L"Renamed");
    CHECK(model.removeSelected());
    CHECK(list.getItemsRef().size() == 2u);

    TreeView tree;
    tree.setTree({{L"Root", {}, false, true, -1}});
    model.bind(&tree);
    model.setSelectedIndex(0);
    CHECK(model.add(L"Child", true));
    CHECK(tree.getTreeDataRef().size() == 2u);
    CHECK(tree.getTreeDataRef()[1].parentIndex == 0);
    model.setSelectedIndex(0);
    CHECK(model.removeSelected());
    CHECK(tree.getTreeDataRef().empty());

    TabControl tabs;
    auto makePage = []() -> Widget* { return new Panel(); };
    model.bind(&tabs);
    CHECK(model.add(L"First", false, makePage));
    CHECK(model.add(L"Second", false, makePage));
    CHECK(model.moveSelected(-1));
    CHECK(tabs.getTabLabel(0) == L"Second");
    CHECK(model.removeSelected());
    CHECK(tabs.getTabCount() == 1u);

    RichText rich;
    rich.addRun(L"Alpha", FVector4(1, 1, 1, 1), 14);
    model.bind(&rich);
    model.setSelectedIndex(0);
    RichRun run = model.entries()[0].richRun;
    run.text = L"Styled";
    run.bold = true;
    run.fontSize = 20;
    CHECK(model.setSelectedRichRun(run));
    CHECK(rich.getRun(0).text == L"Styled");
    CHECK(rich.getRun(0).bold);
    CHECK(rich.getRun(0).fontSize == 20);
}

TEST_CASE(resource_catalog_filters_case_insensitively_and_keeps_stable_keys) {
    LayoutResourceCatalog catalog;
    catalog.setEntries({
        {"Assets/button.png", L"Button", "D:/Project/Assets/button.png"},
        {"Assets/Hero.PNG", L"Hero portrait", "D:/Project/Assets/Hero.PNG",
         L"PNG"},
        {"Assets/button.png", L"Duplicate"}
    });
    CHECK(catalog.entries().size() == 2u);
    CHECK(catalog.contains("Assets/Hero.PNG"));
    CHECK(catalog.resolvePreviewPath("Assets/Hero.PNG") ==
          "D:/Project/Assets/Hero.PNG");
    CHECK(catalog.resolvePreviewPath("legacy/path.png") == "legacy/path.png");
    CHECK(catalog.findByPreviewPath("D:/Project/Assets/button.png") != nullptr);
    catalog.setFilter(L"hero");
    CHECK(catalog.visibleIndices().size() == 1u);
    const LayoutTextureResource* result = catalog.visibleEntry(0);
    CHECK_NOT_NULL(result);
    if (result != nullptr) CHECK(result->key == "Assets/Hero.PNG");
}

TEST_CASE(style_inspector_reports_source_overrides_and_state_colors) {
    StyleSheet sheet;
    WidgetStyle style = StyleBuilder::makeButton();
    style.backgroundColor = FVector4(0.1f, 0.2f, 0.3f, 1.0f);
    style.bgToken = "color.accent";
    style.backgroundStates.enabled = true;
    style.backgroundStates.normal = style.backgroundColor;
    style.backgroundStates.hovered = FVector4(0.3f, 0.4f, 0.5f, 1.0f);
    style.backgroundStates.pressed = FVector4(0.05f, 0.1f, 0.2f, 1.0f);
    style.backgroundStates.disabled = FVector4(0.2f, 0.2f, 0.2f, 0.5f);
    sheet.setStyle("quality_button", style);

    Panel parent;
    Button button;
    parent.setStyleTokenOverride("color.accent", FVector4(1, 0, 0, 1));
    parent.addChildExternal(&button);
    button.setStyleId("quality_button");

    LayoutStyleInspectorModel inspector;
    LayoutStyleInspection inherited = inspector.inspect(&button, &sheet);
    CHECK(inherited.styleExists);
    CHECK(inherited.source == LayoutStyleSource::InheritedTokenOverride);
    CHECK(inherited.inheritedOverrideCount == 1u);
    const FVector4 hovered = inspector.backgroundForState(
        inherited, StyleState::Hovered);
    CHECK_FLOAT_EQ(hovered.x, 0.3f, 1e-5f);

    button.setStyleTokenOverride("color.accent", FVector4(0, 1, 0, 1));
    const LayoutStyleInspection local = inspector.inspect(&button, &sheet);
    CHECK(local.source == LayoutStyleSource::LocalTokenOverride);
    CHECK(local.localOverrideCount == 1u);
}

TEST_CASE(validation_model_reports_actionable_authoring_issues) {
    Panel root;
    root.setId("document_root");
    root.setSize({320.0f, 200.0f});

    Button first;
    first.setId("duplicate");
    first.setSize({80.0f, 30.0f});
    first.setEventBinding("onClick", "handleClick");
    ResponsiveLayoutRule overlapping;
    overlapping.name = "Medium";
    overlapping.minParentWidth = 500.0f;
    overlapping.maxParentWidth = 800.0f;
    ResponsiveLayoutRule invalid;
    invalid.name = "Broken";
    invalid.minParentWidth = 700.0f;
    invalid.maxParentWidth = 600.0f;
    invalid.overrideAnchors = true;
    first.setResponsiveLayoutRules({overlapping, invalid});
    root.addChildExternal(&first);

    Button second;
    second.setId("duplicate");
    second.setSize({0.0f, 30.0f});
    second.setStyleId("missing_style");
    root.addChildExternal(&second);

    Image image;
    image.setId("preview");
    image.setSize({64.0f, 64.0f});
    image.setTexture("Assets/missing.png");
    root.addChildExternal(&image);

    LayoutResourceCatalog resources;
    resources.setEntries({
        {"Assets/ready.png", L"Ready", "D:/Assets/ready.png"}
    });
    StyleSheet styles;
    LayoutValidationContext context;
    context.textureCatalog = &resources;
    context.styleSheet = &styles;

    LayoutValidationModel validation;
    validation.run({&root, &first, &second, &image}, context);

    size_t duplicateCount = 0;
    size_t missingStyleCount = 0;
    size_t missingTextureCount = 0;
    size_t missingControllerCount = 0;
    size_t nonPositiveCount = 0;
    size_t invalidResponsiveCount = 0;
    size_t overlappingResponsiveCount = 0;
    size_t responsiveAnchorWithoutBaseCount = 0;
    for (const LayoutDiagnostic& diagnostic : validation.diagnostics()) {
        if (diagnostic.code == LayoutDiagnosticCode::DuplicateId) {
            ++duplicateCount;
        } else if (diagnostic.code == LayoutDiagnosticCode::MissingStyle) {
            ++missingStyleCount;
        } else if (diagnostic.code == LayoutDiagnosticCode::MissingTexture) {
            ++missingTextureCount;
        } else if (diagnostic.code == LayoutDiagnosticCode::EventWithoutController) {
            ++missingControllerCount;
        } else if (diagnostic.code == LayoutDiagnosticCode::NonPositiveSize) {
            ++nonPositiveCount;
        } else if (diagnostic.code ==
                   LayoutDiagnosticCode::InvalidResponsiveRange) {
            ++invalidResponsiveCount;
        } else if (diagnostic.code ==
                   LayoutDiagnosticCode::OverlappingResponsiveRules) {
            ++overlappingResponsiveCount;
        } else if (diagnostic.code ==
                   LayoutDiagnosticCode::ResponsiveAnchorWithoutBase) {
            ++responsiveAnchorWithoutBaseCount;
        }
    }
    CHECK(duplicateCount == 2u);
    CHECK(missingStyleCount == 1u);
    CHECK(missingTextureCount == 1u);
    CHECK(missingControllerCount == 1u);
    CHECK(nonPositiveCount == 1u);
    CHECK(invalidResponsiveCount == 1u);
    CHECK(overlappingResponsiveCount == 1u);
    CHECK(responsiveAnchorWithoutBaseCount == 1u);
    CHECK(validation.hasErrors());
}

TEST_CASE(interaction_registry_validates_and_projects_event_trigger_graph) {
    Button resolved;
    resolved.setId("resolved_button");
    resolved.setControllerId("MenuController");
    resolved.setEventBinding("onClick", "openMenu");

    Button missingController;
    missingController.setId("missing_controller");
    missingController.setControllerId("UnknownController");
    missingController.setEventBinding("onClick", "openMenu");

    Button missingHandler;
    missingHandler.setId("missing_handler");
    missingHandler.setControllerId("MenuController");
    missingHandler.setEventBinding("onClick", "notRegistered");

    Button incompatible;
    incompatible.setId("incompatible_handler");
    incompatible.setControllerId("MenuController");
    incompatible.setEventBinding("onClick", "submitText");

    LayoutInteractionRegistry registry;
    registry.replace({
        {"MenuController", {
            {"openMenu", {"onClick"}},
            {"submitText", {"onSubmit"}},
        }},
    });
    const std::vector<Widget*> widgets = {
        &resolved, &missingController, &missingHandler, &incompatible};

    LayoutInteractionGraphModel graph;
    graph.rebuild(widgets, &registry);
    CHECK(graph.edges().size() == 4u);
    CHECK(graph.resolvedCount() == 1u);
    CHECK(graph.unresolvedCount() == 3u);
    CHECK(graph.displayLabels().size() == 4u);

    LayoutValidationContext context;
    context.interactionRegistry = &registry;
    context.reportOutsideParent = false;
    LayoutValidationModel validation;
    validation.run(widgets, context);
    size_t controllerErrors = 0;
    size_t handlerErrors = 0;
    size_t eventErrors = 0;
    for (const LayoutDiagnostic& diagnostic : validation.diagnostics()) {
        if (diagnostic.code == LayoutDiagnosticCode::MissingController)
            ++controllerErrors;
        else if (diagnostic.code == LayoutDiagnosticCode::MissingEventHandler)
            ++handlerErrors;
        else if (diagnostic.code == LayoutDiagnosticCode::EventTypeMismatch)
            ++eventErrors;
    }
    CHECK(controllerErrors == 1u);
    CHECK(handlerErrors == 1u);
    CHECK(eventErrors == 1u);
}

TEST_CASE(preview_model_maps_physical_resolution_dpi_and_safe_area_to_dip) {
    LayoutPreviewModel preview;
    CHECK(preview.selectPreset(3));
    const FVector2 logical = preview.logicalSize({640.0f, 480.0f});
    CHECK_FLOAT_EQ(logical.x, 390.0f, 1e-5f);
    CHECK_FLOAT_EQ(logical.y, 844.0f, 1e-5f);
    const FVector4 safe = preview.logicalSafeArea();
    CHECK_FLOAT_EQ(safe.y, 44.0f, 1e-5f);
    CHECK_FLOAT_EQ(safe.w, 34.0f, 1e-5f);

    preview.setPixelSize(1920.0f, 1080.0f);
    preview.setDpiScale(2.0f);
    CHECK(preview.presetIndex() == -1);
    const FVector2 custom = preview.logicalSize({1.0f, 1.0f});
    CHECK_FLOAT_EQ(custom.x, 960.0f, 1e-5f);
    CHECK_FLOAT_EQ(custom.y, 540.0f, 1e-5f);
}

TEST_CASE(responsive_model_authors_standard_breakpoint_visibility_and_anchor) {
    LayoutResponsiveModel responsive;
    CHECK(responsive.breakpoints().size() == 3u);
    CHECK(responsive.breakpointForWidth(390.0f) == 0);
    CHECK(responsive.breakpointForWidth(800.0f) == 1);
    CHECK(responsive.breakpointForWidth(1280.0f) == 2);

    Panel parent;
    Button child;
    parent.setSize({800.0f, 480.0f});
    child.setPosition({20.0f, 20.0f});
    child.setSize({120.0f, 32.0f});
    child.setLayoutPositionManaged(false);
    child.setLayoutSizeManaged(false);
    parent.addChildExternal(&child);
    child.setAnchorLayoutPreservingRect({0.0f, 0.0f}, {0.0f, 0.0f});

    CHECK(responsive.setVisibility(
        child, 0, ResponsiveVisibility::Hidden));
    CHECK(responsive.captureAnchorOverride(child, 0));
    CHECK(responsive.visibility(child, 0) == ResponsiveVisibility::Hidden);
    CHECK(responsive.rule(child, 0)->overrideAnchors);
    parent.setSize({390.0f, 480.0f});
    CHECK_FALSE(child.isVisible());
    CHECK(responsive.clearRule(child, 0));
    CHECK(child.isVisible());
    CHECK(child.getResponsiveLayoutRules().empty());
    parent.removeChild(&child);
}

TEST_CASE(reuse_library_persists_definitions_and_instantiates_expanded_copies) {
    auto* root = new Panel();
    root->setId("document_root");
    auto* source = new Button();
    source->setId("source_button");
    source->setText(L"Reusable action");
    root->addChild(source);

    LayoutReuseLibrary library;
    std::string error;
    CHECK(library.define("Primary Action", source, &error));
    CHECK(error.empty());
    CHECK(library.size() == 1u);
    Widget* copy = library.instantiate("Primary Action");
    CHECK_NOT_NULL(copy);
    if (copy != nullptr) {
        CHECK(copy != source);
        CHECK(copy->getId() == "source_button");
        auto* button = dynamic_cast<Button*>(copy);
        CHECK_NOT_NULL(button);
        if (button != nullptr) CHECK(button->getText() == L"Reusable action");
    }

    const std::string document = library.encodeDocument(root, false);
    CHECK(document.find("\"reusable\"") != std::string::npos);
    LayoutReuseLibrary decoded;
    std::string rootJson;
    CHECK(decoded.decodeDocument(document, rootJson, &error));
    CHECK(decoded.size() == 1u);
    CHECK(rootJson.find("document_root") != std::string::npos);

    UILayoutLoader loader;
    Widget* runtimeRoot = loader.loadFromString(document);
    CHECK_NOT_NULL(runtimeRoot);
    CHECK(loader.findWidgetById("source_button") != nullptr);

    destroyWidgetTree(copy);
    destroyWidgetTree(runtimeRoot);
    destroyWidgetTree(root);
}

TEST_CASE(document_animation_library_round_trips_and_builds_runtime_timeline) {
    auto* root = new Panel();
    root->setId("document_root");
    root->setSize({640.0f, 480.0f});
    auto* button = new Button();
    button->setId("animated_button");
    button->setPosition({10.0f, 20.0f});
    button->setSize({120.0f, 32.0f});
    root->addChild(button);

    UIAnimationLibrary animations;
    std::string error;
    const int clip = animations.addClip("Intro", &error);
    CHECK(clip == 0);
    CHECK(animations.addClip("Intro", &error) == -1);
    const int track = animations.addTrack(
        clip, "animated_button", UIAnimationProperty::Position, &error);
    CHECK(track == 0);
    UIAnimationKeyframe start;
    start.timeMs = 0.0f;
    start.value = FVector4(10.0f, 20.0f, 0.0f, 0.0f);
    CHECK(animations.upsertKeyframe(clip, track, start) == 0);
    UIAnimationKeyframe end;
    end.timeMs = 100.0f;
    end.value = FVector4(110.0f, 60.0f, 0.0f, 0.0f);
    end.curve = AnimationCurve::Linear;
    CHECK(animations.upsertKeyframe(clip, track, end) == 1);
    CHECK(animations.setPlayback(clip, 1, true,
                                 AnimationImportance::Essential));
    CHECK(animations.retargetWidget(
        "animated_button", "renamed_button", &error));
    button->setId("renamed_button");
    CHECK(animations.clips()[0].tracks[0].targetId == "renamed_button");

    LayoutReuseLibrary reusable;
    const std::string document = reusable.encodeDocument(
        root, animations, false);
    CHECK(document.find("\"animations\"") != std::string::npos);

    LayoutReuseLibrary decodedReuse;
    UIAnimationLibrary decodedAnimations;
    std::string rootJson;
    CHECK(decodedReuse.decodeDocument(
        document, rootJson, decodedAnimations, &error));
    CHECK(decodedAnimations.size() == 1u);
    CHECK(decodedAnimations.clips()[0].tracks[0].keyframes.size() == 2u);
    CHECK(decodedAnimations.clips()[0].repeatCount == 1);
    CHECK(decodedAnimations.clips()[0].yoyo);
    CHECK(decodedAnimations.clips()[0].importance ==
          AnimationImportance::Essential);

    UILayoutLoader loader;
    Widget* runtimeRoot = loader.loadFromString(document);
    CHECK_NOT_NULL(runtimeRoot);
    Widget* runtimeButton = loader.findWidgetById("renamed_button");
    CHECK_NOT_NULL(runtimeButton);
    std::size_t unresolved = 99u;
    AnimationTimeline timeline = loader.createAnimationTimeline(
        "Intro", &unresolved);
    CHECK(unresolved == 0u);
    timeline.seek(50.0f);
    if (runtimeButton != nullptr) {
        CHECK_FLOAT_EQ(runtimeButton->getPosition().x, 60.0f, 1e-5f);
        CHECK_FLOAT_EQ(runtimeButton->getPosition().y, 40.0f, 1e-5f);
    }

    destroyWidgetTree(runtimeRoot);
    destroyWidgetTree(root);
}

TEST_CASE(document_animation_bezier_parameters_round_trip_and_sample) {
    UIAnimationLibrary animations;
    const int clip = animations.addClip("Bezier");
    const int track = animations.addTrack(
        clip, "fade_target", UIAnimationProperty::Opacity);
    UIAnimationKeyframe start;
    start.value.x = 0.0f;
    UIAnimationKeyframe end;
    end.timeMs = 1000.0f;
    end.value.x = 1.0f;
    CHECK(animations.upsertKeyframe(clip, track, start) == 0);
    CHECK(animations.upsertKeyframe(clip, track, end) == 1);

    CubicBezierParameters easeIn;
    easeIn.x1 = 0.42f;
    easeIn.y1 = 0.0f;
    easeIn.x2 = 1.0f;
    easeIn.y2 = 1.0f;
    CHECK(animations.setKeyframeCurve(
        clip, track, 1, AnimationCurve::CubicBezier, easeIn));
    const std::string encoded = animations.serialize(false);
    CHECK(encoded.find("cubicBezier") != std::string::npos);
    CHECK(encoded.find("\"bezier\"") != std::string::npos);

    UIAnimationLibrary decoded;
    std::string error;
    CHECK(decoded.deserialize(encoded, &error));
    const UIAnimationKeyframe& restored =
        decoded.clips()[0].tracks[0].keyframes[1];
    CHECK(restored.curve == AnimationCurve::CubicBezier);
    CHECK(restored.hasBezierParameters);
    CHECK_FLOAT_EQ(restored.bezier.x1, 0.42f, 1e-5f);

    Widget target;
    target.setId("fade_target");
    AnimationTimeline timeline = decoded.createTimeline(
        0, [&target](const std::string&) { return &target; });
    timeline.seek(500.0f);
    CHECK(target.getOpacity() > 0.30f);
    CHECK(target.getOpacity() < 0.33f);

    SpringParameters spring;
    spring.mass = 1.5f;
    spring.stiffness = 210.0f;
    spring.clampOvershoot = true;
    CHECK(decoded.setKeyframeCurve(
        0, 0, 1, AnimationCurve::Spring, {}, spring));
    const UIAnimationKeyframe& springKey =
        decoded.clips()[0].tracks[0].keyframes[1];
    CHECK(springKey.hasSpringParameters);
    CHECK_FALSE(springKey.hasBezierParameters);
    CHECK_FLOAT_EQ(springKey.spring.stiffness, 210.0f, 1e-5f);
    const std::string springEncoded = decoded.serialize(false);
    CHECK(springEncoded.find("\"spring\"") != std::string::npos);
    UIAnimationLibrary springDecoded;
    CHECK(springDecoded.deserialize(springEncoded, &error));
    const UIAnimationKeyframe& restoredSpring =
        springDecoded.clips()[0].tracks[0].keyframes[1];
    CHECK(restoredSpring.hasSpringParameters);
    CHECK_FLOAT_EQ(restoredSpring.spring.mass, 1.5f, 1e-5f);
    CHECK_FLOAT_EQ(restoredSpring.spring.stiffness, 210.0f, 1e-5f);
    CHECK(restoredSpring.spring.clampOvershoot);
}

TEST_CASE(animation_key_retime_and_timeline_surface_keep_sorted_interaction) {
    UIAnimationLibrary animations;
    const int clip = animations.addClip("Motion");
    const int track = animations.addTrack(
        clip, "target", UIAnimationProperty::Opacity);
    UIAnimationKeyframe first;
    first.timeMs = 100.0f;
    first.value.x = 0.25f;
    UIAnimationKeyframe second;
    second.timeMs = 500.0f;
    second.value.x = 0.75f;
    CHECK(animations.upsertKeyframe(clip, track, first) == 0);
    CHECK(animations.upsertKeyframe(clip, track, second) == 1);
    CHECK(animations.moveKeyframeTime(clip, track, 1, 50.0f) == 0);
    CHECK_FLOAT_EQ(
        animations.clips()[0].tracks[0].keyframes[0].timeMs, 50.0f, 1e-5f);
    CHECK_FLOAT_EQ(
        animations.clips()[0].tracks[0].keyframes[1].timeMs, 100.0f, 1e-5f);
    CHECK(animations.moveKeyframeTime(clip, track, 0, 100.0f) == 0);
    CHECK(animations.clips()[0].tracks[0].keyframes.size() == 1u);
    CHECK_FLOAT_EQ(
        animations.clips()[0].tracks[0].keyframes[0].value.x, 0.75f, 1e-5f);

    LayoutAnimationTimelineView view;
    view.setPosition({10.0f, 20.0f});
    view.setSize({650.0f, 150.0f});
    view.setDurationMs(1000.0f);
    view.setTracks({{L"target · opacity", {100.0f, 500.0f}}});
    view.setSelection(0, 1);
    int beginCount = 0;
    int updateCount = 0;
    int endCount = 0;
    int cancelCount = 0;
    float draggedTime = 0.0f;
    view.setOnKeyDragged(
        [&](int trackIndex, int keyIndex, float timeMs,
            LayoutAnimationKeyDragPhase phase) {
            CHECK(trackIndex == 0);
            CHECK(keyIndex >= 0);
            draggedTime = timeMs;
            if (phase == LayoutAnimationKeyDragPhase::Begin) ++beginCount;
            else if (phase == LayoutAnimationKeyDragPhase::Update) ++updateCount;
            else if (phase == LayoutAnimationKeyDragPhase::End) ++endCount;
            else ++cancelCount;
            return keyIndex;
        });
    const FRectangle key = view.keyframeBounds(0, 1);
    const FVector2 keyCenter(
        (key.minX + key.maxX) * 0.5f, (key.minY + key.maxY) * 0.5f);
    CHECK(view.onMouseButtonDown(UIMouseEvent(keyCenter, 0)));
    const FRectangle plot = view.plotBounds();
    const float targetX = plot.minX +
        (plot.maxX - plot.minX) * 0.75f;
    CHECK(view.onMouseMove(UIMouseEvent({targetX, keyCenter.y}, 0)));
    CHECK(view.onMouseButtonUp(UIMouseEvent({targetX, keyCenter.y}, 0)));
    CHECK(beginCount == 1);
    CHECK(updateCount == 1);
    CHECK(endCount == 1);
    CHECK(cancelCount == 0);
    CHECK_FLOAT_EQ(draggedTime, 750.0f, 1.0f);

    CHECK(view.onMouseButtonDown(UIMouseEvent(keyCenter, 0)));
    CHECK(view.onMouseMove(UIMouseEvent({targetX, keyCenter.y}, 0)));
    view.onCaptureCancelled();
    CHECK(beginCount == 2);
    CHECK(endCount == 1);
    CHECK(cancelCount == 1);
    CHECK(view.onMouseWheel(UIMouseWheelEvent(
        {plot.minX + 20.0f, plot.minY + 10.0f}, -40.0f)));
    CHECK(view.zoom() > 1.0f);

    MockRenderer renderer;
    view.render(renderer);
    CHECK(renderer.getDrawCalls().size() > 10u);
}

TEST_CASE(animation_timeline_scrolls_tracks_and_updates_one_track_in_place) {
    LayoutAnimationTimelineView view;
    view.setPosition({10.0f, 20.0f});
    view.setSize({650.0f, 150.0f});
    view.setDurationMs(1000.0f);

    std::vector<LayoutAnimationTimelineTrackView> tracks;
    for (int i = 0; i < 12; ++i) {
        tracks.push_back({L"track " + std::to_wstring(i),
                          {static_cast<float>(i * 50)}});
    }
    view.setTracks(std::move(tracks));
    CHECK(view.maxVerticalScrollOffset() > 0.0f);
    CHECK_FLOAT_EQ(view.verticalScrollOffset(), 0.0f, 1e-5f);

    const FRectangle plot = view.plotBounds();
    CHECK(view.onMouseWheel(UIMouseWheelEvent(
        {view.getWorldBounds().minX + 20.0f, plot.minY + 20.0f}, 40.0f)));
    CHECK(view.verticalScrollOffset() > 0.0f);

    view.setSelection(11, 0);
    const FRectangle lastKey = view.keyframeBounds(11, 0);
    const float lastCenterY = (lastKey.minY + lastKey.maxY) * 0.5f;
    CHECK(lastCenterY >= plot.minY);
    CHECK(lastCenterY <= plot.maxY);

    const float untouched = view.tracks()[6].keyTimesMs[0];
    CHECK(view.setTrackKeyTimes(5, {125.0f, 375.0f}));
    CHECK(view.tracks()[5].keyTimesMs.size() == 2u);
    CHECK_FLOAT_EQ(view.tracks()[6].keyTimesMs[0], untouched, 1e-5f);

    MockRenderer renderer;
    view.render(renderer);
    CHECK(renderer.getDrawCalls().size() > 10u);
}

TEST_CASE(animation_timeline_preserves_key_grab_offset_and_scrubs_the_ruler) {
    LayoutAnimationTimelineView view;
    view.setPosition({10.0f, 20.0f});
    view.setSize({650.0f, 150.0f});
    view.setDurationMs(1000.0f);
    view.setTracks({{L"target", {500.25f}}});
    std::vector<float> updates;
    std::vector<float> finished;
    view.setOnKeyDragged([&](int, int key, float time, LayoutAnimationKeyDragPhase phase) {
        if (phase == LayoutAnimationKeyDragPhase::Update) updates.push_back(time);
        if (phase == LayoutAnimationKeyDragPhase::End) finished.push_back(time);
        return key;
    });
    const auto key = view.keyframeBounds(0, 0);
    const FVector2 grab{(key.minX + key.maxX) * 0.5f + 4.0f,
                        (key.minY + key.maxY) * 0.5f};
    CHECK(view.onMouseButtonDown(UIMouseEvent(grab, 0)));
    CHECK(view.onMouseMove(UIMouseEvent(grab, 0)));
    CHECK(view.onMouseButtonUp(UIMouseEvent(grab, 0)));
    CHECK(updates.empty());
    CHECK((finished == std::vector<float>{500.25f}));

    CHECK(view.onMouseButtonDown(UIMouseEvent(grab, 0)));
    const auto moved = grab + FVector2(50.0f, 0.0f);
    CHECK(view.onMouseMove(UIMouseEvent(moved, 0)));
    CHECK(view.onMouseButtonUp(UIMouseEvent(moved, 0)));
    CHECK((updates == std::vector<float>{600.0f}));

    std::vector<float> seeks;
    view.setOnSeek([&](float time) { seeks.push_back(time); });
    const auto plot = view.plotBounds();
    const FVector2 ruler{plot.minX + (plot.maxX - plot.minX) * 0.25f, plot.minY - 10.0f};
    CHECK(view.onMouseButtonDown(UIMouseEvent(ruler, 0)));
    CHECK(view.onMouseButtonUp(UIMouseEvent(ruler, 0)));
    CHECK(seeks.size() == 2u);
    CHECK_FLOAT_EQ(view.currentTimeMs(), 250.0f, 0.001f);
    CHECK(!view.onMouseButtonDown(UIMouseEvent({plot.minX - 5.0f, ruler.y}, 0)));
}

TEST_CASE(animation_keyframe_selection_preserves_redo_history) {
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    ui.setClientSize(1360.0f, 820.0f);
    const auto chrome = std::filesystem::path(AYUI_SOURCE_DIR)
        / "../../EngineAssets/AYUI/ui/layout_editor.ui.json";
    const auto loaded = ui.loadLayout(chrome.lexically_normal().string());
    CHECK(loaded);
    if (!loaded) return;

    LayoutEditorSession session;
    const auto attached = session.attach(ui, ui.root());
    CHECK(attached);
    if (!attached) return;
    session.addWidget("Button");
    CHECK(session.createAnimationClip("Motion"));
    CHECK(session.addAnimationTrack(0, UIAnimationProperty::Opacity));
    CHECK(session.captureAnimationKeyframe(0, 0, 0.0f, AnimationCurve::Linear));
    CHECK(session.captureAnimationKeyframe(0, 0, 100.0f, AnimationCurve::Linear));
    const auto& animations = session.animationLibrary();
    const auto keyframes = [&]() -> const auto& {
        return animations.clips().at(0).tracks.at(0).keyframes;
    };
    CHECK(keyframes().size() == 2);
    session.undo();
    CHECK(keyframes().size() == 1);
    CHECK(session.canRedo());

    CHECK(session.beginAnimationKeyframeDrag(0, 0, 0));
    session.endAnimationKeyframeDrag();
    CHECK(session.canRedo());
    session.redo();
    CHECK(keyframes().size() == 2);

    CHECK(session.beginAnimationKeyframeDrag(0, 0, 0));
    CHECK(session.updateAnimationKeyframeDrag(10.0f) == 0);
    session.endAnimationKeyframeDrag();
    CHECK(keyframes().front().timeMs == 10.0f);
    session.undo();
    CHECK(keyframes().front().timeMs == 0.0f);
    session.redo();
    CHECK(keyframes().front().timeMs == 10.0f);
}

TEST_CASE(validation_reports_animation_target_key_and_layout_conflicts) {
    Panel root;
    root.setId("document_root");
    root.setSize({640.0f, 480.0f});
    Button anchored;
    anchored.setId("anchored");
    anchored.setSize({120.0f, 32.0f});
    root.addChildExternal(&anchored);
    anchored.setAnchorLayoutPreservingRect({0.5f, 0.5f}, {0.5f, 0.5f});

    UIAnimationLibrary animations;
    const int clip = animations.addClip("\xe5\x8a\xa8\xe7\x94\xbb");
    const int single = animations.addTrack(
        clip, "anchored", UIAnimationProperty::Position);
    UIAnimationKeyframe key;
    CHECK(animations.upsertKeyframe(clip, single, key) == 0);
    CHECK(animations.addTrack(
        clip, "missing", UIAnimationProperty::Opacity) == 1);

    LayoutValidationContext context;
    context.animations = &animations;
    LayoutValidationModel validation;
    validation.run({&root, &anchored}, context);

    size_t missing = 0;
    size_t singleKey = 0;
    size_t layoutConflict = 0;
    for (const LayoutDiagnostic& diagnostic : validation.diagnostics()) {
        if (diagnostic.code == LayoutDiagnosticCode::AnimationTargetMissing) {
            ++missing;
            CHECK(diagnostic.message == L"Animation \u52a8\u753b targets missing Widget: missing");
        } else if (diagnostic.code == LayoutDiagnosticCode::AnimationTrackSingleKey) {
            ++singleKey;
            CHECK(diagnostic.message.find(L"\u52a8\u753b") != std::wstring::npos);
        } else if (diagnostic.code == LayoutDiagnosticCode::AnimationLayoutConflict) {
            ++layoutConflict;
        }
    }
    CHECK(missing == 1u);
    CHECK(singleKey == 1u);
    CHECK(layoutConflict == 1u);
    CHECK(validation.hasErrors());
    root.removeChild(&anchored);
}

TEST_CASE(external_component_library_read_failure_does_not_discard_entries) {
    ayt::test::ScratchDirectory scratch("layout-component-read-failure");
    const auto path = scratch.path() / "components.json";
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    Panel chrome;
    auto* canvasHost = new Panel();
    canvasHost->setId("canvas_host");
    chrome.addChild(canvasHost);

    LayoutEditorSession session;
    const bool attached = session.attach(ui, &chrome);
    CHECK(attached);
    if (!attached) return;
    session.setExternalComponentLibraryPath(path.string());
    CHECK(session.refreshExternalComponentLibrary());
    session.addWidget("Button");
    CHECK(session.defineExternalComponent("first", "First", "Common"));
    CHECK(session.defineExternalComponent("second", "Second", "Common"));
    const auto saved = session.externalComponentLibrary().serialize(false);

    std::ofstream(path, std::ios::trunc).close();
    CHECK_FALSE(session.refreshExternalComponentLibrary());
    CHECK_INT_EQ(session.externalComponentLibrary().size(), 2u);
    CHECK_FALSE(session.defineExternalComponent("third", "Third", "Common"));
    CHECK_FALSE(session.removeExternalComponent("first"));
    CHECK_INT_EQ(std::filesystem::file_size(path), 0u);

    std::ofstream(path, std::ios::binary | std::ios::trunc) << saved;
    CHECK(session.defineExternalComponent("third", "Third", "Common"));
    CHECK(session.refreshExternalComponentLibrary());
    CHECK_INT_EQ(session.externalComponentLibrary().size(), 3u);
    CHECK(session.externalComponentLibrary().find("first") != nullptr);
    CHECK(session.externalComponentLibrary().find("second") != nullptr);
    CHECK(session.externalComponentLibrary().find("third") != nullptr);
    session.detach();
    ui.shutdown();
}

TEST_CASE(external_component_library_roundtrips_and_expands_widgets) {
    Panel panel;
    panel.setId("card_root");
    panel.setSize({240.0f, 120.0f});
    Button button;
    button.setId("confirm_button");
    button.setText(L"Confirm");
    panel.addChildExternal(&button);

    LayoutComponentLibrary library;
    std::string error;
    CHECK(library.define("common.confirm-card", "Confirm Card", "Common",
                         &panel, &error, "Confirmation card with primary action",
                         {"dialog", "action", "dialog"}));
    CHECK(library.size() == 1u);
    const std::string encoded = library.serialize(false);

    LayoutComponentLibrary restored;
    CHECK(restored.deserialize(encoded, &error));
    const LayoutComponentDefinition* definition =
        restored.find("common.confirm-card");
    CHECK(definition != nullptr);
    CHECK(definition != nullptr && definition->displayName == "Confirm Card");
    CHECK(definition != nullptr && definition->category == "Common");
    CHECK(definition != nullptr
          && definition->description ==
             "Confirmation card with primary action");
    CHECK(definition != nullptr && definition->tags.size() == 2u);
    CHECK(encoded.find("\"version\":3") != std::string::npos);
    CHECK(definition != nullptr && !definition->sourceRevision.empty());

    Widget* instance = restored.instantiate("common.confirm-card");
    CHECK(instance != nullptr);
    CHECK(instance != nullptr && instance->getId() == "card_root");
    CHECK(instance != nullptr && instance->getChildren().size() == 1u);
    if (instance != nullptr) destroyWidgetTree(instance);

    LayoutComponentInstance tracked;
    CHECK(restored.createInstance("common.confirm-card", tracked));
    tracked.overrides.push_back({"/children/0/text", "\"Proceed\""});
    const std::string trackedJson =
        LayoutComponentLibrary::serializeInstance(tracked, false);
    LayoutComponentInstance decodedTracked;
    CHECK(LayoutComponentLibrary::deserializeInstance(
        trackedJson, decodedTracked, &error));
    LayoutComponentMaterialization materialized =
        restored.materialize(decodedTracked);
    CHECK_NOT_NULL(materialized.widget);
    CHECK(materialized.conflicts.empty());
    CHECK_FALSE(materialized.sourceChanged);
    if (materialized.widget != nullptr) {
        const auto& children = materialized.widget->getChildren();
        auto* materializedButton = children.empty()
            ? nullptr : dynamic_cast<Button*>(children.front());
        CHECK_NOT_NULL(materializedButton);
        CHECK(materializedButton != nullptr
              && materializedButton->getText() == L"Proceed");
        destroyWidgetTree(materialized.widget);
    }

    panel.setSize({300.0f, 140.0f});
    CHECK(restored.define("common.confirm-card", "Confirm Card", "Common",
                          &panel, &error));
    materialized = restored.materialize(decodedTracked);
    CHECK(materialized.sourceChanged);
    CHECK(materialized.conflicts.empty());
    if (materialized.widget != nullptr) destroyWidgetTree(materialized.widget);
    decodedTracked.overrides.push_back({"/children/9/text", "\"Missing\""});
    const std::string oldRevision = decodedTracked.sourceRevision;
    materialized = restored.rebase(decodedTracked);
    CHECK(materialized.widget == nullptr);
    CHECK(materialized.conflicts.size() == 1u);
    CHECK(decodedTracked.sourceRevision == oldRevision);

    LayoutComponentLibrary legacy;
    CHECK(legacy.deserialize(R"({
      "format":"AYUIComponentLibrary","version":1,"components":[{
        "id":"legacy.card","displayName":"Legacy Card",
        "category":"Legacy","widget":{"type":"Panel","id":"legacy"}
      }]
    })", &error));
    const LayoutComponentDefinition* legacyDefinition =
        legacy.find("legacy.card");
    CHECK(legacyDefinition != nullptr);
    CHECK(legacyDefinition != nullptr && legacyDefinition->tags.empty());
    CHECK(legacyDefinition != nullptr && legacyDefinition->description.empty());
    panel.removeChild(&button);
}

TEST_CASE(theme_editor_renames_tokens_and_repairs_style_references) {
    const std::string source = R"({
        "tokens":{
            "color":{"accent":[0.2,0.4,0.8,1.0]},
            "space":{"md":8.0}
        },
        "sheets":{"controls":{"styles":{"primary":{
            "backgroundColor":"$color.accent"
        }}}}
    })";
    LayoutThemeEditorModel model;
    std::string error;
    CHECK(model.load(source, &error));
    CHECK(model.tokens().size() == 2u);
    CHECK(model.styles().size() == 1u);
    CHECK(model.referenceCount("color.accent") == 1u);
    CHECK(model.renameToken("color.accent", "color.brand.primary", &error));
    CHECK(model.referenceCount("color.accent") == 0u);
    CHECK(model.referenceCount("color.brand.primary") == 1u);
    CHECK(!model.removeToken("color.brand.primary", false, &error));
    CHECK(model.setStyleProperty("controls", "primary", "textColor",
                                 "$color.brand.primary", &error));
    CHECK(model.styleProperty("controls", "primary", "textColor")
          == "$color.brand.primary");
    CHECK(model.createStyle("controls", "secondary", &error));
    CHECK(!model.createStyle("controls", "secondary", &error));
    CHECK(model.duplicateStyle("controls", "primary", "dialogs", "confirm",
                               &error));
    CHECK(model.styleProperty("dialogs", "confirm", "backgroundColor")
          == "$color.brand.primary");
    CHECK(model.removeStyle("controls", "secondary", &error));
    CHECK(!model.removeStyle("controls", "missing", &error));
    CHECK(model.styles().size() == 2u);
    CHECK(model.setFloatToken("radius.compact", 3.0f, &error));
    CHECK(model.renameToken("radius.compact", "radius.control", &error));

    Theme preview = model.buildPreviewTheme();
    CHECK(preview.hasColorToken("color.brand.primary"));
    CHECK(!preview.hasColorToken("color.accent"));
    CHECK(preview.hasFloatToken("space.md"));
    CHECK(preview.hasFloatToken("radius.control"));
}

TEST_CASE(theme_editor_keeps_border_binding_and_protects_group_contents) {
    const std::string source = R"({
        "tokens":{
            "color":{"menu":{"normal":[0.1,0.1,0.1,1],"light":[1,1,1,1]},
                     "accent":[0.2,0.4,0.8,1]}
        },
        "sheets":{"controls":{"styles":{
            "target":{"border":{"width":2,"color":"$color.menu.normal"}},
            "legacy":{"border":{"width":3},"borderColor":"$color.accent"}
        }}}
    })";
    LayoutThemeEditorModel model;
    std::string error;
    CHECK(model.load(source, &error));
    CHECK(model.styleProperty("controls", "target", "borderColor") == "$color.menu.normal");
    CHECK(model.setStyleProperty("controls", "target", "borderColor", "$color.accent", &error));
    CHECK(model.styleProperty("controls", "target", "borderColor") == "$color.accent");
    const auto authored = model.serialize(false);
    CHECK_FALSE(model.setColorToken("color.menu", {1.0f, 0.0f, 0.0f, 1.0f}, &error));
    CHECK_FALSE(model.setColorToken("color.accent.child", {1.0f, 0.0f, 0.0f, 1.0f}, &error));
    CHECK_FALSE(model.renameToken("color.menu", "space.menu", &error));
    CHECK(model.serialize(false) == authored);

    Theme preview = model.buildPreviewTheme();
    CHECK(preview.hasColorToken("color.menu.normal"));
    CHECK(preview.hasColorToken("color.menu.light"));
    CHECK(preview.hasColorToken("color.accent"));
    std::unique_ptr<StyleSheet> sheet(preview.buildComposedSheet());
    const auto* target = sheet->getStyle("target");
    const auto* legacy = sheet->getStyle("legacy");
    CHECK_NOT_NULL(target);
    CHECK_NOT_NULL(legacy);
    if (target) {
        CHECK(target->borderColorToken == "color.accent");
        CHECK_FLOAT_EQ(target->border.width, 2.0f, 1e-5f);
    }
    if (legacy) {
        CHECK(legacy->borderColorToken == "color.accent");
        CHECK_FLOAT_EQ(legacy->border.width, 3.0f, 1e-5f);
    }
}

TEST_SUITE_END
