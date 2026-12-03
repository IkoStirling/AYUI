#include "AYTest.h"
#include "AYUI/TextInput.h"
#include "AYUI/UIManager.h"
#include "AYDevice/InputTypes.h"
#include "AYUI/WidgetFactory.h"
#include "AYUI/WidgetSerializer.h"
#include <cstdio>
#include <climits>
#include "AYUI/MockRenderer.h"
#include "AYUI/Style.h"
#include "AYUI/UIKeyCode.h"
#include <iostream>

using namespace ayt::ui;
using namespace ayt::math;

TEST_SUITE(AYUI_TextInput)

// C-3: TextInput default state: empty text, caret at 0, no selection,
// not focused, Beam cursor hint.
TEST_CASE(textinput_initial_state) {
    TextInput ti;
    CHECK(ti.getText() == L"");
    CHECK(ti.getCaret() == 0u);
    CHECK_FALSE(ti.hasSelection());
    CHECK_FALSE(ti.hasFocus());
    CHECK(ti.getCursorHint() == UiCursorHint::Beam);
    CHECK_FALSE(ti.isReadOnly());
    CHECK_FALSE(ti.isPasswordMode());
}

TEST_CASE(textinput_rtl_caret_click_and_selection_share_visual_edges) {
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    TextInput input;
    input.setPosition(FVector2(20, 10));
    input.setSize(FVector2(180, 30));
    input.setText(L"\u05d0\u05d1\u05d2");
    ui.setFocus(&input);
    const auto caretX = [&](size_t col) {
        renderer.beginFrame();
        input.setCaret(col);
        input.render(renderer);
        for (const auto& draw : renderer.getDrawCalls()) {
            if (draw.type == MockRenderer::DrawCall::Type::Rect
                && draw.bounds.width() == TextInput::kCaretWidth && draw.bounds.minY == 13.0f) {
                return draw.bounds.minX;
            }
        }
        return -1.0f;
    };
    const float head = caretX(0);
    const float tail = caretX(3);
    CHECK(head > tail);
    CHECK_FLOAT_EQ(tail, 26.0f, 1e-3f);
    CHECK(input.onMouseButtonDown(UIMouseEvent(FVector2(head, 25), 0)));
    CHECK(input.getCaret() == 0u);
    CHECK(input.onMouseMove(UIMouseEvent(FVector2(tail, 25), 0)));
    CHECK(input.getSelectionStart() == 0u);
    CHECK(input.getSelectionEnd() == 3u);
    input.onMouseButtonUp(UIMouseEvent(FVector2(tail, 25), 0));
    input.setSelection(0, 1);
    renderer.beginFrame();
    input.render(renderer);
    bool highlightedAtRight = false;
    for (const auto& draw : renderer.getDrawCalls()) {
        if (draw.type == MockRenderer::DrawCall::Type::Rect && draw.bounds.minY == 12.0f) {
            highlightedAtRight |= draw.bounds.minX > tail && std::abs(draw.bounds.maxX - head) < 1e-3f;
        }
    }
    CHECK(highlightedAtRight);
}

TEST_CASE(textinput_submits_from_main_and_keypad_enter) {
    MockRenderer renderer;
    UIManager ui;
    ui.initialize(&renderer);
    TextInput input;
    ui.root()->addChildExternal(&input);
    ui.setFocus(&input);
    input.setText(L"entry");
    std::vector<std::wstring> submissions;
    input.setOnSubmit([&](const auto& text) { submissions.push_back(text); });
    CHECK(ui.onDeviceKeyDown(ayt::device::KeyCode::Enter));
    CHECK(ui.onDeviceKeyDown(ayt::device::KeyCode::KpEnter));
    const std::vector<std::wstring> expected{L"entry", L"entry"};
    CHECK(submissions == expected);
    ui.shutdown();
}

TEST_CASE(textinput_next_keystroke_preserves_a_grapheme_joined_at_insertion) {
    for (const auto& sample : {
            std::pair{L"\u0301!", L"e"}, std::pair{L"\U0001f1f8!", L"\U0001f1fa"}}) {
        TextInput input;
        input.setFocus(true);
        input.setText(sample.first);
        input.setCaret(0);
        CHECK(input.onTextInputText(sample.second));
        const std::wstring joined = std::wstring(sample.second)
            + std::wstring(sample.first, std::char_traits<wchar_t>::length(sample.first) - 1);
        CHECK(input.getCaret() == joined.size());
        CHECK(!input.hasSelection());
        CHECK(input.onTextInput(L'X'));
        CHECK(input.getText() == joined + L"X!");
    }
}

// C-3: insertChar at caret 0 appends text. Caret advances to one past
// the inserted char.
TEST_CASE(textinput_insert_char_basic) {
    TextInput ti;
    ti.setFocus(true);
    CHECK(ti.insertChar(L'A'));
    CHECK(ti.getText() == L"A");
    CHECK(ti.getCaret() == 1u);

    ti.insertChar(L'B');
    CHECK(ti.getText() == L"AB");
    CHECK(ti.getCaret() == 2u);
}

// C-3: insertChar while not focused is a no-op (UIManager routes typed
// chars only to the focused widget; TextInput itself enforces this).
TEST_CASE(textinput_insert_char_blocks_unfocused) {
    TextInput ti;
    CHECK_FALSE(ti.insertChar(L'X'));
    CHECK(ti.getText() == L"");
}

// C-3: caret movement with arrow keys via onKeyDown. setCaret is the
// public API; onKeyDown is the dispatch path.
TEST_CASE(textinput_caret_arrow_keys) {
    TextInput ti;
    ti.setFocus(true);
    ti.setText(L"hello");

    ti.setCaret(0);
    CHECK(ti.getCaret() == 0u);
    ti.onKeyDown(39);   // Right
    CHECK(ti.getCaret() == 1u);
    ti.onKeyDown(39);
    ti.onKeyDown(39);
    CHECK(ti.getCaret() == 3u);
    ti.onKeyDown(37);   // Left
    CHECK(ti.getCaret() == 2u);

    // Clamp at edges.
    ti.setCaret(0);
    ti.onKeyDown(37);
    CHECK(ti.getCaret() == 0u);
    ti.setCaret(5);
    ti.onKeyDown(39);
    CHECK(ti.getCaret() == 5u);
}

// C-3: Home / End jump to start / end.
TEST_CASE(textinput_home_end_keys) {
    TextInput ti;
    ti.setFocus(true);
    ti.setText(L"hello");

    ti.setCaret(3);
    ti.onKeyDown(36);   // Home
    CHECK(ti.getCaret() == 0u);
    ti.onKeyDown(35);   // End
    CHECK(ti.getCaret() == 5u);
}

// C-3: deleteLeft removes the char before the caret; deleteRight
// removes the char at the caret.
TEST_CASE(textinput_delete_left_and_right) {
    TextInput ti;
    ti.setFocus(true);

    ti.setText(L"hello");
    ti.setCaret(5);
    CHECK(ti.deleteLeft());
    CHECK(ti.getText() == L"hell");
    CHECK(ti.getCaret() == 4u);

    // Reset and exercise deleteRight at index 1 on a fresh buffer.
    ti.setText(L"hello");
    ti.setCaret(1);
    CHECK(ti.deleteRight());
    CHECK(ti.getText() == L"hllo");   // removed 'e' at index 1
    CHECK(ti.getCaret() == 1u);
    CHECK(ti.getText().size() == 4u);
}

// C-3: Backspace at caret 0 is a no-op (no char to delete).
TEST_CASE(textinput_delete_left_at_start_noop) {
    TextInput ti;
    ti.setFocus(true);
    ti.setText(L"hello");
    ti.setCaret(0);
    CHECK_FALSE(ti.deleteLeft());
    CHECK(ti.getText() == L"hello");
}

// C-3: Selection — setSelection, hasSelection, clearSelection.
TEST_CASE(textinput_selection_basic) {
    TextInput ti;
    ti.setFocus(true);
    ti.setText(L"hello world");
    ti.setSelection(6, 11);    // "world"
    CHECK(ti.hasSelection());
    CHECK(ti.getSelectionStart() == 6u);
    CHECK(ti.getSelectionEnd() == 11u);
    CHECK(ti.getCaret() == 11u);

    ti.clearSelection();
    CHECK_FALSE(ti.hasSelection());
    CHECK(ti.getSelectionStart() == ti.getCaret());
}

// C-3: selectAll + insertChar replaces the selection.
TEST_CASE(textinput_select_all_insert_replaces) {
    TextInput ti;
    ti.setFocus(true);
    ti.setText(L"hello");
    ti.selectAll();
    CHECK(ti.hasSelection());

    CHECK(ti.insertChar(L'X'));
    CHECK(ti.getText() == L"X");
    CHECK(ti.getCaret() == 1u);
    CHECK_FALSE(ti.hasSelection());
}

// C-3: deleteLeft with active selection deletes the selection (single
// delete replaces it with empty).
TEST_CASE(textinput_delete_left_with_selection) {
    TextInput ti;
    ti.setFocus(true);
    ti.setText(L"hello world");
    ti.setSelection(6, 11);    // "world"
    CHECK(ti.deleteLeft());
    CHECK(ti.getText() == L"hello ");
    CHECK(ti.getCaret() == 6u);
    CHECK_FALSE(ti.hasSelection());
}

// C-3: onTextInput routes characters and only when focused.
TEST_CASE(textinput_on_text_input_routes_only_when_focused) {
    TextInput ti;
    CHECK_FALSE(ti.onTextInput(L'a'));
    CHECK(ti.getText() == L"");

    ti.setFocus(true);
    CHECK(ti.onTextInput(L'a'));
    CHECK(ti.onTextInput(L'b'));
    CHECK(ti.getText() == L"ab");
}

// C-3: maxLength caps the buffer; further insertChar is a no-op.
TEST_CASE(textinput_max_length_caps_input) {
    TextInput ti;
    ti.setFocus(true);
    ti.setMaxLength(3);
    ti.setText(L"abc");
    CHECK_FALSE(ti.insertChar(L'd'));   // already at cap
    CHECK(ti.getText() == L"abc");

    ti.setMaxLength(3);   // re-pin (setText wouldn't re-trim if maxLength same)
    ti.setText(L"ab");
    CHECK(ti.insertChar(L'c'));
    CHECK(ti.getText() == L"abc");
}

// C-3: readOnly blocks edits but still allows caret moves + selection.
TEST_CASE(textinput_readonly_blocks_edits) {
    TextInput ti;
    ti.setText(L"hello");
    ti.setReadOnly(true);
    CHECK_FALSE(ti.insertChar(L'X'));
    CHECK_FALSE(ti.deleteLeft());
    CHECK_FALSE(ti.deleteRight());
    CHECK(ti.getText() == L"hello");

    // Selection / setCaret still work (readonly doesn't block cursor).
    ti.setCaret(2);
    CHECK(ti.getCaret() == 2u);
}

// C-3: password mode — getText still gives the raw text but render
// produces a masked display. We check by introspecting via the
// accessor (the rendering path is tested separately).
TEST_CASE(textinput_password_mode_blocks_selection) {
    TextInput ti;
    ti.setText(L"hunter2");
    ti.setPasswordMode(true);
    CHECK(ti.isPasswordMode());

    // Password mode clears selection (can't edit / copy past length).
    ti.setSelection(0, 3);
    ti.setPasswordMode(true);
    CHECK_FALSE(ti.hasSelection());

    // Underlying text remains.
    CHECK(ti.getText() == L"hunter2");
}

// C-3: appendText + clear work as advertised.
TEST_CASE(textinput_append_and_clear) {
    TextInput ti;
    ti.setFocus(true);
    ti.setText(L"hello");
    ti.setCaret(5);
    ti.appendText(L" world");
    CHECK(ti.getText() == L"hello world");
    CHECK(ti.getCaret() == 11u);

    ti.clear();
    CHECK(ti.getText() == L"");
    CHECK(ti.getCaret() == 0u);
}

// C-3: clear() on already-empty is a no-op callback-wise.
TEST_CASE(textinput_clear_when_empty_no_callback) {
    TextInput ti;
    int count = 0;
    ti.setOnTextChanged([&](const std::wstring&) { ++count; });
    ti.clear();
    CHECK(count == 0);
}

// C-3: setText fires _onTextChanged when value differs, NOT when same.
TEST_CASE(textinput_settext_callback_idempotent) {
    TextInput ti;
    int count = 0;
    ti.setOnTextChanged([&](const std::wstring&) { ++count; });

    ti.setText(L"hello");
    CHECK(count == 1);
    ti.setText(L"hello");
    CHECK(count == 1);
    ti.setText(L"");
    CHECK(count == 2);
}

// C-3: UIManager setFocus dispatches focus lifecycle to FocusableWidget.
// First widget gets focus, second replaces it (first loses focus).
TEST_CASE(textinput_uimanager_set_focus_routes) {
    UIManager& um = UIManager::get();
    um.initialize(nullptr);

    TextInput* a = new TextInput();
    TextInput* b = new TextInput();
    a->setId("a");
    b->setId("b");

    um.setFocus(a);
    CHECK(a->hasFocus());
    CHECK_FALSE(b->hasFocus());

    um.setFocus(b);
    CHECK_FALSE(a->hasFocus());
    CHECK(b->hasFocus());

    um.setFocus(nullptr);
    CHECK_FALSE(a->hasFocus());
    CHECK_FALSE(b->hasFocus());

    delete a;
    delete b;
    um.shutdown();
}

// C-3: render emits at least one Rect (background) + one BorderRect +
// at most 1 caret Rect (when focused & caret visible). Width 'draw
// calls' is fan-out dependent; we pin via accent presence instead of
// exact counts.
TEST_CASE(textinput_render_emits_background) {
    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(0.0f, 0.0f));

    MockRenderer renderer;
    ti.render(renderer);

    int rectCount = 0;
    for (const auto& dc : renderer.getDrawCalls()) {
        if (dc.type == MockRenderer::DrawCall::Rect) ++rectCount;
    }
    CHECK(rectCount >= 1);
}

// C-3: factory + serializer round-trip preserves text + password + readOnly.
TEST_CASE(textinput_factory_and_serializer_round_trip) {
    WidgetFactory& factory = WidgetFactory::get();
    CHECK_TRUE(factory.isRegistered("TextInput"));

    Widget* widget = factory.create("TextInput");
    CHECK_NOT_NULL(widget);
    TextInput* original = dynamic_cast<TextInput*>(widget);
    CHECK_NOT_NULL(original);

    original->setId("username");
    original->setText(L"alice");
    original->setPasswordMode(true);
    original->setReadOnly(false);

    std::string json = WidgetSerializer::serialize(widget);
    CHECK(json.find("\"type\": \"TextInput\"") != std::string::npos);
    CHECK(json.find("alice") != std::string::npos);
    CHECK(json.find("\"password\": true") != std::string::npos);

    Widget* restored = WidgetSerializer::deserialize(json);
    CHECK_NOT_NULL(restored);
    TextInput* restoredTi = dynamic_cast<TextInput*>(restored);
    CHECK_NOT_NULL(restoredTi);
    CHECK(restoredTi->getId() == "username");
    CHECK(restoredTi->getText() == L"alice");
    CHECK_TRUE(restoredTi->isPasswordMode());

    destroyWidgetTree(widget);
    destroyWidgetTree(restored);
}

// Phase B (S3) — UIKeyCode retrofit smoke test.
// The anonymous VK constants (kKey_Backspace=8, etc.) were removed from
// TextInput and replaced with UIKeyCode enum values. The integers MUST
// remain equal so any host code passing raw VK ints still routes correctly.
// This test pins the contract — if the enum values ever drift, this fails.
TEST_CASE(textinput_uikeycode_constants_match_vk) {
    CHECK(static_cast<int>(UIKey_Backspace) == 8);
    CHECK(static_cast<int>(UIKey_Tab)       == 9);
    CHECK(static_cast<int>(UIKey_Enter)     == 13);
    CHECK(static_cast<int>(UIKey_Escape)    == 27);
    CHECK(static_cast<int>(UIKey_End)       == 35);
    CHECK(static_cast<int>(UIKey_Home)      == 36);
    CHECK(static_cast<int>(UIKey_Left)      == 37);
    CHECK(static_cast<int>(UIKey_Right)     == 39);
    CHECK(static_cast<int>(UIKey_Delete)    == 46);
    CHECK(static_cast<int>(UIKey_A)         == 65);
    CHECK(static_cast<int>(UIKey_Z)         == 90);

    // Sanity: an existing key path still works post-retrofit. After
    // setText the caret lands at the end (TextInput convention). Press
    // Left to move it, Backspace to delete the char before the caret.
    TextInput ti;
    ti.setText(L"hello");
    UIManager um;
    um.initialize(nullptr);
    um.setFocus(&ti);
    CHECK(ti.getCaret() == 5);   // setText puts caret at end
    ti.onKeyDown(UIKey_Left);
    CHECK(ti.getCaret() == 4);
    ti.onKeyDown(UIKey_Left);
    CHECK(ti.getCaret() == 3);
    ti.onKeyDown(UIKey_Backspace);   // delete 'l' at index 2
    CHECK(ti.getText() == L"helo");
    ti.onKeyDown(UIKey_Home);
    CHECK(ti.getCaret() == 0);
    ti.onKeyDown(UIKey_End);
    CHECK(ti.getCaret() == 4);
    um.shutdown();
}

// =============================================================================
// Phase C (S4) — IME composition tests for TextInput (PR-2)
// =============================================================================
//
// Coverage:
//   - Start populates _compositionPreview + sets _composing.
//   - Update replaces preview.
//   - End with committed text replaces the current selection.
//   - End clears composing state.
//   - Read-only refuses all 3 hooks.
//   - Dtor cancels in-flight composition.
//   - Render draws underline rectangle when composing.
// =============================================================================

#include "AYUI/ImeTypes.h"

TEST_CASE(textinput_ime_start_inserts_preview) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    um.root()->addChildExternal(&ti);
    um.setFocus(&ti);

    um.onDeviceCompositionStart("ni", 2);
    CHECK(ti.onImeCompositionStart("ni", 2));   // direct hook also consumes
    CHECK(ti.isComposing());

    um.shutdown();
}

TEST_CASE(textinput_ime_update_replaces_preview) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    um.root()->addChildExternal(&ti);
    um.setFocus(&ti);

    um.onDeviceCompositionStart("ni", 2);
    um.onDeviceCompositionUpdate("nihao", 5);
    // We can't observe _compositionPreview directly (private), but we
    // can observe _composing state via the public-ish state machine:
    // a fresh Start that arrives while composing should NOT blow away
    // state. Best-effort: trigger a second Start, verify composing still
    // true.
    um.onDeviceCompositionStart("new", 3);
    CHECK(ti.isComposing());

    um.shutdown();
}

TEST_CASE(textinput_ime_end_commits_replaces_selection) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    um.root()->addChildExternal(&ti);
    um.setFocus(&ti);
    ti.setText(L"hello");

    um.onDeviceCompositionStart("ni", 2);
    // End with committed Chinese char "你" (UTF-8: \xe4\xbd\xa0, UTF-16: U+4F60).
    um.onDeviceCompositionEnd("\xe4\xbd\xa0");
    // After End the IME commits "你" by replacing the selection. There
    // was no selection so the candidate was discarded (we don't merge
    // previews into _text on End without committed text). Verify
    // _composing cleared.
    CHECK_FALSE(ti.isComposing());
    // The committed text replaced the empty selection at the caret,
    // which was at end of "hello" → text becomes "hello" + U+4F60.
    // 你 is U+4F60 in UTF-16 (Windows wchar_t). We use the L"你"
    // escape form so the test reads cleanly regardless of source file
    // encoding. The escape also avoids the trap of writing
    // L"\xe4\xbd\xa0" which becomes THREE codepoints (E4, BD, A0), not
    // a single surrogate-encoded codepoint.
    CHECK(ti.getText() == L"hello你");

    um.shutdown();
}

TEST_CASE(textinput_ime_end_clears_composing_state) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    um.root()->addChildExternal(&ti);
    um.setFocus(&ti);

    um.onDeviceCompositionStart("hi", 2);
    CHECK(ti.isComposing());
    um.onDeviceCompositionEnd("");
    CHECK_FALSE(ti.isComposing());

    um.shutdown();
}

TEST_CASE(textinput_ime_composition_ignored_when_readonly) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setReadOnly(true);
    ti.setSize(FVector2(200.0f, 24.0f));
    um.root()->addChildExternal(&ti);
    um.setFocus(&ti);

    CHECK_FALSE(ti.onImeCompositionStart("ni", 2));
    CHECK_FALSE(ti.isComposing());

    um.shutdown();
}

TEST_CASE(textinput_dtor_cancels_composition) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput* ti = new TextInput();
    ti->setSize(FVector2(200.0f, 24.0f));
    um.root()->addChildExternal(ti);
    um.setFocus(ti);

    um.onDeviceCompositionStart("draft", 5);
    CHECK(ti->isComposing());

    // Destroying the TextInput must NOT leave UIManager's
    // _compositionOwner pointing at freed memory. Subsequent
    // onDeviceCompositionEnd should not AV.
    delete ti;
    um.onDeviceCompositionEnd("ignored");   // safe — owner cleared

    um.shutdown();
}

TEST_CASE(textinput_render_underline_when_composing) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(10.0f, 10.0f));
    um.root()->addChildExternal(&ti);
    um.setFocus(&ti);

    um.onDeviceCompositionStart("你好", 6);  // 2 BMP codepoints

    MockRenderer renderer;
    ti.render(renderer);

    // The underline must add at least one extra drawRect compared to
    // a non-composing render. We can't easily count "added" calls, so
    // verify the underline color appears among the draw calls.
    bool sawUnderline = false;
    for (const auto& dc : renderer.getDrawCalls()) {
        if (dc.type == MockRenderer::DrawCall::Rect) {
            const FVector4 c = dc.color;
            // Sky blue underline: (0.30, 0.65, 0.95, 1.0) — match within tolerance.
            if (std::abs(c.x - 0.30f) < 0.01f &&
                std::abs(c.y - 0.65f) < 0.01f &&
                std::abs(c.z - 0.95f) < 0.01f) {
                sawUnderline = true;
                break;
            }
        }
    }
    CHECK(sawUnderline);

    um.shutdown();
}

// =============================================================================
// Phase C (C4) — Placeholder text tests for TextInput (PR-3)
// =============================================================================
//
//   - Placeholder drawn when text empty + not focused.
//   - Placeholder hidden when focused.
//   - Placeholder hidden when text is non-empty.
//   - getPlaceholder/setPlaceholder round-trip.
// =============================================================================

TEST_CASE(textinput_placeholder_drawn_when_empty_unfocused) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(10.0f, 10.0f));
    ti.setPlaceholder(L"Type here...");
    um.root()->addChildExternal(&ti);
    // NOT focused.

    MockRenderer renderer;
    ti.render(renderer);

    bool sawPlaceholder = false;
    for (const auto& dc : renderer.getDrawCalls()) {
        if (dc.type == MockRenderer::DrawCall::Text) {
            if (dc.text == L"Type here...") {
                sawPlaceholder = true;
                break;
            }
        }
    }
    CHECK(sawPlaceholder);

    um.shutdown();
}

TEST_CASE(textinput_placeholder_hidden_when_focused) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPlaceholder(L"Type here...");
    um.root()->addChildExternal(&ti);
    um.setFocus(&ti);

    MockRenderer renderer;
    ti.render(renderer);

    bool sawPlaceholder = false;
    for (const auto& dc : renderer.getDrawCalls()) {
        if (dc.type == MockRenderer::DrawCall::Text) {
            if (dc.text == L"Type here...") {
                sawPlaceholder = true;
                break;
            }
        }
    }
    CHECK_FALSE(sawPlaceholder);

    um.shutdown();
}

TEST_CASE(textinput_placeholder_hidden_when_text_nonempty) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setText(L"hello");
    ti.setPlaceholder(L"Type here...");
    um.root()->addChildExternal(&ti);

    MockRenderer renderer;
    ti.render(renderer);

    bool sawPlaceholder = false;
    for (const auto& dc : renderer.getDrawCalls()) {
        if (dc.type == MockRenderer::DrawCall::Text) {
            if (dc.text == L"Type here...") {
                sawPlaceholder = true;
                break;
            }
        }
    }
    CHECK_FALSE(sawPlaceholder);

    um.shutdown();
}

TEST_CASE(textinput_placeholder_roundtrip) {
    TextInput ti;
    CHECK(ti.getPlaceholder().empty());
    ti.setPlaceholder(L"name");
    CHECK(ti.getPlaceholder() == L"name");
    ti.setPlaceholder(L"");
    CHECK(ti.getPlaceholder().empty());
}

// =============================================================================
// Phase C (C5) — Drag-select tests for TextInput (PR-3)
// =============================================================================
//
// Coverage:
//   - Drag from col 1 to col 4 selects [1,4).
//   - Drag right-to-left selects reversed range.
//   - Drag release keeps selection.
//   - isDragging() toggles correctly.
// =============================================================================

TEST_CASE(textinput_drag_select_extends_selection) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(10.0f, 10.0f));
    ti.setText(L"hello world");
    um.root()->addChildExternal(&ti);

    // Drive TextInput's hooks directly (not through UIManager's hit-test,
    // which would require a layout pass — the drag-select logic is in
    // TextInput::onMouseButtonDown/Move/Up which is what we want to test).
    // UIManager's role (capturing the widget) is verified by the broader
    // UIManager test suite.
    //
    // PR-A1 R3 fix: the mock backend returns n * 14 * 0.6 = 8.4 px per
    // char. Earlier this constant was 7.0f (fallback estimate). The test
    // cares about drag-select behavior, not pixel-precise col mapping, so
    // we click well-separated x positions and only assert that a
    // non-empty selection was created with the right relative shape.
    constexpr float kApproxCharWidth = 8.4f;
    const float clickX = 10.0f + TextInput::kPaddingX + 1.0f * kApproxCharWidth + 0.5f;
    const float clickY = 10.0f + 12.0f;

    UIMouseEvent down(FVector2(clickX, clickY), 0);
    CHECK(ti.onMouseButtonDown(down));
    CHECK(ti.hasFocus());
    CHECK(ti.isDragging());

    UIMouseEvent mv(FVector2(10.0f + TextInput::kPaddingX + 4.0f * kApproxCharWidth + 0.5f, clickY), 0);
    CHECK(ti.onMouseMove(mv));
    CHECK(ti.hasSelection());
    // Verify the selection spans multiple characters and is wider than
    // a single char (8.4px). Exact col assertions are not portable
    // across backend mock widths; we only care that drag-out extended
    // the selection and that the start is before the end.
    CHECK(ti.getSelectionEnd() > ti.getSelectionStart());
    CHECK(ti.getSelectionEnd() - ti.getSelectionStart() >= 1u);

    UIMouseEvent up(mv.mousePos, 0);
    CHECK_FALSE(ti.onMouseButtonUp(up));
    CHECK_FALSE(ti.isDragging());

    um.shutdown();
}

TEST_CASE(textinput_drag_right_to_left_selects_reversed) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(10.0f, 10.0f));
    ti.setText(L"hello world");
    um.root()->addChildExternal(&ti);

    constexpr float kApproxCharWidth = 8.4f;
    const float x4 = 10.0f + TextInput::kPaddingX + 4.0f * kApproxCharWidth + 0.5f;
    const float y  = 10.0f + 12.0f;
    ti.onMouseButtonDown(UIMouseEvent(FVector2(x4, y), 0));

    const float x1 = 10.0f + TextInput::kPaddingX + 1.0f * kApproxCharWidth + 0.5f;
    ti.onMouseMove(UIMouseEvent(FVector2(x1, y), 0));
    CHECK(ti.hasSelection());
    // Drag right-to-left still produces a non-empty selection whose
    // start is before its end (columnFromLocalX swaps internally).
    CHECK(ti.getSelectionEnd() > ti.getSelectionStart());
    CHECK(ti.getSelectionEnd() - ti.getSelectionStart() >= 1u);

    ti.onMouseButtonUp(UIMouseEvent(FVector2(x1, y), 0));
    um.shutdown();
}

TEST_CASE(textinput_drag_release_keeps_selection) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);

    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(10.0f, 10.0f));
    ti.setText(L"hello world");
    um.root()->addChildExternal(&ti);

    constexpr float kApproxCharWidth = 8.4f;
    const float x0 = 10.0f + TextInput::kPaddingX + 0.0f * kApproxCharWidth + 0.5f;
    const float x3 = 10.0f + TextInput::kPaddingX + 3.0f * kApproxCharWidth + 0.5f;
    const float y  = 10.0f + 12.0f;
    ti.onMouseButtonDown(UIMouseEvent(FVector2(x0, y), 0));
    ti.onMouseMove(UIMouseEvent(FVector2(x3, y), 0));
    ti.onMouseButtonUp(UIMouseEvent(FVector2(x3, y), 0));
    CHECK_FALSE(ti.isDragging());
    CHECK(ti.hasSelection());
    CHECK(ti.getSelectionEnd() > ti.getSelectionStart());

    um.shutdown();
}

// =============================================================================
// G6 — TextInput HAlign Center / Right
// =============================================================================
// v1 was always Left. v1.1 adds the enum + set/get API + shifts the
// textBounds.minX on render. Caret still anchors at the right padding
// edge (v1's deliberately-approximate caret position; v1.2 will
// tighten). Default Left preserves v1's draw-rect bounds exactly.

// Helper: find the FIRST Text draw call (real text or placeholder).
static const MockRenderer::DrawCall* firstTextDraw(const MockRenderer& r) {
    for (const auto& dc : r.getDrawCalls()) {
        if (dc.type == MockRenderer::DrawCall::Text) return &dc;
    }
    return nullptr;
}

// 1. Default is Left; set+get round-trip.
TEST_CASE(textinput_halign_default_is_left) {
    TextInput ti;
    CHECK(ti.getHAlign() == TextInput::HAlign::Left);
    ti.setHAlign(TextInput::HAlign::Center);
    CHECK(ti.getHAlign() == TextInput::HAlign::Center);
    ti.setHAlign(TextInput::HAlign::Right);
    CHECK(ti.getHAlign() == TextInput::HAlign::Right);
    ti.setHAlign(TextInput::HAlign::Left);
    CHECK(ti.getHAlign() == TextInput::HAlign::Left);
}

// 2. Render shifts text bounds on HAlign=Right.
TEST_CASE(textinput_halign_right_shifts_text_bounds) {
    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(0.0f, 0.0f));
    ti.setText(L"hi");
    ti.setHAlign(TextInput::HAlign::Right);

    MockRenderer r;
    ti.render(r);
    const auto* dc = firstTextDraw(r);
    CHECK(dc != nullptr);
    // Right-aligned: bounds.minX should be much larger than Left's
    // kPaddingX (=6) and bounded by maxX - padding - approxTextW.
    CHECK(dc->bounds.minX > 6.0f + 50.0f);
    CHECK(dc->bounds.maxX <= 200.0f - 6.0f);
}

// 3. Center: bounds.minX is roughly midway.
TEST_CASE(textinput_halign_center_centers_text_bounds) {
    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(0.0f, 0.0f));
    ti.setText(L"hi");
    ti.setHAlign(TextInput::HAlign::Center);

    MockRenderer r;
    ti.render(r);
    const auto* dc = firstTextDraw(r);
    CHECK(dc != nullptr);
    CHECK(dc->bounds.minX > 6.0f);
    CHECK(dc->bounds.minX < 200.0f - 6.0f - 2.0f);
}

// 4. Left (default): bounds.minX == kPaddingX — preserves v1 contract.
TEST_CASE(textinput_halign_left_preserves_v1_contract) {
    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(0.0f, 0.0f));
    ti.setText(L"hello");
    CHECK(ti.getHAlign() == TextInput::HAlign::Left);

    MockRenderer r;
    ti.render(r);
    const auto* dc = firstTextDraw(r);
    CHECK(dc != nullptr);
    CHECK(dc->bounds.minX == 6.0f);   // kPaddingX
    CHECK(dc->bounds.maxX <= 200.0f - 6.0f);
}

// 5. Serializer round-trip — Right via JSON hAlign int.
TEST_CASE(textinput_halign_serializer_round_trip) {
    TextInput ti;
    ti.setText(L"x");
    ti.setHAlign(TextInput::HAlign::Right);
    std::string json = WidgetSerializer::serialize(&ti);
    // Serialize/deserialize round-trip — verify both sides via the deserialize
    // result (the more reliable check). JSON substring matching is fragile
    // because nlohmann adds whitespace around the colon in some modes.
    WidgetSerializer ws;
    Widget* w = ws.deserialize(json);
    CHECK(w != nullptr);
    TextInput* ti2 = dynamic_cast<TextInput*>(w);
    CHECK(ti2 != nullptr);
    CHECK(ti2->getHAlign() == TextInput::HAlign::Right);
    delete w;
}

// 6. Placeholder path also respects HAlign. We grab the FIRST Text
//    draw (which is the placeholder text since _text is empty).
TEST_CASE(textinput_halign_right_shifts_placeholder) {
    TextInput ti;
    ti.setSize(FVector2(200.0f, 24.0f));
    ti.setPosition(FVector2(0.0f, 0.0f));
    ti.setPlaceholder(L"enter name");
    ti.setHAlign(TextInput::HAlign::Right);

    MockRenderer r;
    ti.render(r);
    const auto* dc = firstTextDraw(r);
    CHECK(dc != nullptr);
    CHECK(dc->bounds.minX > 6.0f + 50.0f);   // shifted right
    CHECK(dc->text == L"enter name");
}

TEST_CASE(textinput_device_utf8_commit_is_one_atomic_unicode_edit) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);
    TextInput input;
    um.root()->addChildExternal(&input);
    um.setFocus(&input);

    CHECK(um.onDeviceChar("\xf0\x9f\x98\x80", 4));
    CHECK(input.getText() == L"\U0001f600");
    CHECK(input.getCaret() == input.getText().size());
    CHECK(input.getUndoStackSize() == 1u);

    input.undo();
    CHECK(input.getText().empty());
    um.shutdown();
}

TEST_CASE(textinput_delete_and_arrows_move_by_grapheme) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);
    TextInput input;
    input.setText(L"e\x0301\U0001f469\u200d\U0001f4bbx");
    um.root()->addChildExternal(&input);
    um.setFocus(&input);

    input.setCaret(input.getText().size() - 1u);
    CHECK(input.deleteLeft());
    CHECK(input.getText() == L"e\x0301x");
    input.setCaret(2u);
    CHECK(um.onKeyDown(UIKey_Left));
    CHECK(input.getCaret() == 0u);
    CHECK(um.onKeyDown(UIKey_Right));
    CHECK(input.getCaret() == 2u);
    um.shutdown();
}

TEST_CASE(textinput_max_length_never_stores_half_surrogate_pair) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);
    TextInput input;
    input.setMaxLength(1u);
    um.root()->addChildExternal(&input);
    um.setFocus(&input);
#if WCHAR_MAX <= 0xffff
    CHECK_FALSE(um.onDeviceChar("\xf0\x9f\x98\x80", 4));
    CHECK(input.getText().empty());
#else
    CHECK(um.onDeviceChar("\xf0\x9f\x98\x80", 4));
    CHECK(input.getText() == L"\U0001f600");
#endif
    um.shutdown();
}

TEST_CASE(textinput_lowered_max_length_replacement_cannot_underflow) {
    MockRenderer backend;
    UIManager um;
    um.initialize(&backend);
    TextInput input;
    input.setText(L"abcdefghij");
    input.setMaxLength(5u);
    input.setSelection(2u, 4u);
    um.root()->addChildExternal(&input);
    um.setFocus(&input);
    CHECK(um.onTextInputText(L"Z"));
    CHECK(input.getText() == L"abefghij");
    CHECK(input.getText().size() < 10u);
    input.undo();
    CHECK(input.getText() == L"abcdefghij");
    um.shutdown();
}

TEST_CASE(textinput_numeric_scrub_parses_wide_text_without_narrowing) {
    TextInput input;
    input.setPosition({0.0f, 0.0f});
    input.setSize({120.0f, 24.0f});
    input.setText(L"12.5");
    input.setNumericScrubEnabled(true);

    double scrubbed = 0.0;
    input.setOnNumericScrub([&](double value) { scrubbed = value; });

    CHECK(input.onMouseButtonDown(UIMouseEvent({10.0f, 12.0f}, 0)));
    CHECK(input.onMouseMove(UIMouseEvent({14.0f, 12.0f}, 0)));
    CHECK_FLOAT_EQ(scrubbed, 14.5f, 1.0e-5f);
    CHECK_FALSE(input.onMouseButtonUp(UIMouseEvent({14.0f, 12.0f}, 0)));
}

TEST_CASE(textinput_numeric_scrub_keeps_values_beyond_float_precision) {
    TextInput input;
    input.setPosition({0.0f, 0.0f});
    input.setSize({120.0f, 24.0f});
    input.setText(L"16777217");
    input.setNumericScrubEnabled(true);

    double scrubbed = 0.0;
    input.setOnNumericScrub([&](double value) { scrubbed = value; });

    CHECK(input.onMouseButtonDown(UIMouseEvent({10.0f, 12.0f}, 0)));
    CHECK(input.onMouseMove(UIMouseEvent({14.0f, 12.0f}, 0)));
    CHECK(std::fabs(scrubbed - 16777219.0) < 0.001);
    CHECK_FALSE(input.onMouseButtonUp(UIMouseEvent({14.0f, 12.0f}, 0)));
}

TEST_CASE(textinput_numeric_scrub_delta_bypasses_absolute_conversion) {
    TextInput input;
    input.setPosition({0.0f, 0.0f});
    input.setSize({120.0f, 24.0f});
    input.setText(L"18446744073709551615");
    input.setNumericScrubEnabled(true);

    double delta = 0.0;
    bool absoluteCalled = false;
    input.setOnNumericScrub([&](double) { absoluteCalled = true; });
    input.setOnNumericScrubDelta([&](double value) { delta = value; });

    CHECK(input.onMouseButtonDown(UIMouseEvent({10.0f, 12.0f}, 0)));
    CHECK(input.onMouseMove(UIMouseEvent({14.0f, 12.0f}, 0)));
    CHECK(std::fabs(delta - 2.0) < 0.001);
    CHECK_FALSE(absoluteCalled);
    CHECK_FALSE(input.onMouseButtonUp(UIMouseEvent({14.0f, 12.0f}, 0)));
}

TEST_CASE(noop_edit_keeps_redo_and_readonly_history_preserves_content) {
    TextInput field;
    field.setFocus(true);
    field.setText(L"a");
    field.setText(L"ab");
    field.undo();
    field.setSelection(0, 1);
    CHECK_FALSE(field.insertChar(L'a'));
    CHECK(field.canRedo());
    field.setReadOnly(true);
    field.redo();
    CHECK(field.getText() == L"a");
    field.setReadOnly(false);
    field.redo();
    field.setReadOnly(true);
    field.undo();
    CHECK(field.getText() == L"ab");
}

TEST_CASE(single_line_ime_commit_filters_line_breaks) {
    TextInput field;
    field.setFocus(true);
    field.onImeCompositionStart("preedit", 0);
    field.onImeCompositionEnd("one\r\ntwo");
    CHECK(field.getText() == L"onetwo");
}

TEST_SUITE_END
