#pragma once

#include "AYUI/FocusableWidget.h"
#include <functional>
#include <string>
#include <vector>

namespace ayt::ui {

// Single-line FocusableWidget editor. Caret, selection, deletion and mouse
// hit-testing snap to Unicode grapheme boundaries and use backend-aware text
// measurement. Supports IME composition preview/commit, placeholder text,
// password/read-only modes, Left/Center/Right alignment, drag and double-click
// selection, clipboard, undo/redo and optional numeric scrubbing. Multi-line
// editing remains the responsibility of TextArea.

class TextInput : public FocusableWidget {
public:
    static constexpr float kDefaultWidth  = 200.0f;
    static constexpr float kDefaultHeight = 24.0f;
    static constexpr float kPaddingX      = 6.0f;
    static constexpr float kCaretWidth    = 1.0f;
    static constexpr float kCaretBlinkSeconds = 0.5f;
    // PR-A3: double-click threshold for word-select. Windows default 0.4s;
    // macOS is 0.5s but we standardize on 0.4 for consistency.
    static constexpr float kDoubleClickSeconds = 0.4f;
    static constexpr int   kDoubleClickColSlack = 2;  // ±2 col distance still counts as double-click
    // PR-A3: undo history cap. Mirrors TextArea::kMaxHistoryEntries=100.
    // 100 entries × O(few KB) per snapshot stays well within memory budget
    // even for 10k+ character typing sessions.
    static constexpr size_t kMaxHistoryEntries = 100;

    TextInput();
    ~TextInput() override;

    // Text payload.
    const std::wstring& getText() const { return _text; }
    void setText(const std::wstring& text);

    // Insert a single char at the caret (or replace current selection).
    // Returns true if text changed.
    bool insertChar(wchar_t ch);

    // Delete the char to the left of the caret (or selection range).
    // Returns true if text changed.
    bool deleteLeft();

    // Delete the char to the right of the caret (or selection range).
    bool deleteRight();

    void clear();
    void appendText(const std::wstring& s);

    // Caret position is a 0..len index. setCaret clamps; clearSelection
    // collapses selection to caret (single-position).
    void  setCaret(size_t pos);
    size_t getCaret() const { return _caret; }

    // Selection is half-open [start, end). setSelection(start, end) sets
    // the range and moves caret to end. clearSelection collapses to
    // caret.
    void setSelection(size_t start, size_t end);
    void clearSelection();
    void selectAll();
    bool hasSelection() const { return _selStart != _selEnd; }
    size_t getSelectionStart() const { return _selStart; }
    size_t getSelectionEnd() const { return _selEnd; }

    // Length cap (0 = unlimited). Default unlimited.
    void   setMaxLength(size_t n) { _maxLength = n; markDirty(); }
    size_t getMaxLength() const { return _maxLength; }

    void setReadOnly(bool ro) { _readOnly = ro; markDirty(); }
    bool isReadOnly() const { return _readOnly; }

    void setPasswordMode(bool p) {
        _passwordMode = p;
        if (p) clearSelection();
        markDirty();
    }
    bool isPasswordMode() const { return _passwordMode; }

    void setOnTextChanged(std::function<void(const std::wstring&)> cb) {
        _onTextChanged = std::move(cb);
    }
    void setOnSubmit(std::function<void(const std::wstring&)> cb) {
        _onSubmit = std::move(cb);
    }
    // Fired after focus is cleared (click-away / Tab). Hosts use this to
    // commit typed values without applying on every keystroke.
    void setOnFocusLostNotify(std::function<void()> cb) {
        _onFocusLostNotify = std::move(cb);
    }

    // Horizontal drag adjusts a numeric value (Unity/industry scrub).
    // When armed, a drag past a small pixel threshold switches from
    // caret/selection into value scrubbing; click-without-drag still edits.
    void setNumericScrubEnabled(bool enabled) { _numericScrubEnabled = enabled; }
    bool isNumericScrubEnabled() const { return _numericScrubEnabled; }
    void setOnNumericScrub(std::function<void(double /*newValue*/)> cb) {
        _onNumericScrub = std::move(cb);
    }
    // Optional delta channel for typed numeric editors that cannot safely
    // round-trip their source value through double (notably uint64_t). The
    // value is the total drag delta from mouse-down, in logical units. When
    // installed it takes precedence over the absolute-value callback above.
    void setOnNumericScrubDelta(std::function<void(double /*delta*/)> cb) {
        _onNumericScrubDelta = std::move(cb);
    }

    // Placeholder text. Drawn when the buffer is empty
    // AND the widget is not focused. Style override via
    // `placeholderColor` (WidgetStyle key added in PR-1). Default muted
    // gray, semitransparent.
    void setPlaceholder(const std::wstring& text) { _placeholder = text; markDirty(); }
    const std::wstring& getPlaceholder() const { return _placeholder; }

    bool onMouseButtonDown(const UIMouseEvent& e) override;
    bool onMouseButtonUp(const UIMouseEvent& e) override;
    bool onTextInput(wchar_t ch) override;
    bool onTextInputText(const std::wstring& text) override;
    bool onKeyDown(int keyCode) override;

    // IME composition hooks. See AYFocusableWidget.h for
    // the state-machine contract. We override here because TextInput is
    // the canonical single-line recipient of IME composition.
    //
    // Byte caret (from AYDevice / GCS_CURSORPOS) is converted to a UTF-16
    // code-unit offset on Windows (or wchar_t offset elsewhere). Editing
    // and navigation then snap that offset to a Unicode grapheme boundary,
    // so surrogate pairs and combining sequences remain indivisible.
    bool onImeCompositionStart(const std::string& text, int caret) override;
    bool onImeCompositionUpdate(const std::string& text, int caret) override;
    bool onImeCompositionEnd(const std::string& committed) override;

    // State-query helper for tests + UI hints. True between
    // onImeCompositionStart and the matching onImeCompositionEnd.
    bool isComposing() const { return _composing; }

    // Mouse drag-to-select.
    // onMouseButtonDown returns true (so UIManager captures the widget)
    // and records the click as the drag anchor. onMouseMove (when this
    // is the captured widget) extends the selection from anchor to
    // current position. onMouseButtonUp clears _dragging.
    //
    // Hit testing measures candidate grapheme spans through the renderer,
    // matching the same text path used for drawing.
    bool onMouseMove(const UIMouseEvent& e) override;

    bool isDragging() const { return _dragging; }

    // A TextInput IS a text-editing widget per the
    // UIManager::isTextEditing() helper. AYDevice::TextInput gate is
    // flipped when this widget gains/loses focus.
    bool isTextEditingWidget() const override { return true; }

    // Horizontal alignment for both text and measured caret geometry.
    // Default Left preserves the original layout contract.
    enum class HAlign { Left, Center, Right };
    void  setHAlign(HAlign a) { _hAlign = a; markDirty(); }
    HAlign getHAlign() const   { return _hAlign; }

    UiCursorHint getCursorHint() const override;
    void tick(float dt) override;

    // =================================================================
    // PR-A3 — undo / redo.
    // =================================================================
    // Mirrors TextArea's P1 polish: each mutating op (insertChar /
    // deleteLeft / deleteRight / setText / clear / replaceRange) pushes
    // a TextEditSnapshot onto `_undoStack` BEFORE the change. Ctrl+Z
    // pops `_undoStack` and pushes the current state onto `_redoStack`;
    // Ctrl+Y (or Ctrl+Shift+Z) is the inverse. After undo, the next
    // mutation clears `_redoStack` — standard linear-history semantics.
    //
    // We intentionally do NOT fire `_onTextChanged` from
    // `restoreSnapshot` — undo/redo are user-visible actions; the host
    // already observes them through canUndo/canRedo/getText, and
    // re-firing onTextChanged would double-count the same change
    // (matching the equivalent TextArea history contract).
    // =================================================================
    bool canUndo() const { return !_undoStack.empty(); }
    bool canRedo() const { return !_redoStack.empty(); }
    void undo();
    void redo();
    size_t getUndoStackSize() const { return _undoStack.size(); }
    size_t getRedoStackSize() const { return _redoStack.size(); }

protected:
    void onRender(IRenderBackend& renderer) override;
    void onFocusGained() override;
    void onFocusLost() override;

    // Internal: replaces [a, b) in _text with `replacement`. Updates
    // caret / selection / fires _onTextChanged.
    bool replaceRange(size_t a, size_t b, const std::wstring& replacement);
    void clampCaret();
    void resetSelectionToCaret();
    size_t textIndexAt(float worldX) const;

    // PR-A3: shift+arrow helper. Moves caret to `newCaret` while keeping
    // the existing anchor side of the selection stable. Used by
    // onKeyDown's Shift+Left/Right/Home/End branches.
    //
    // Convention: `_caret` is the *active* end, `_selStart` is the
    // fixed *anchor* end. When the user starts shift-extending from a
    // collapsed selection, the anchor becomes the original caret
    // position (set by resetSelectionToCaret). On the next shift+arrow,
    // `_selStart` no longer moves — only `_caret` and `_selEnd` do.
    void setCaretExtendingSelection(size_t newCaret);

    // PR-A3: double-click word-select. Walks left/right from `col`
    // while the character is a word char (alnum or underscore) per
    // std::iswalnum. If neither side yields a word (clicked on
    // whitespace / punctuation), collapses selection to a single
    // caret at `col` — matches Windows TextBox behavior.
    void selectWordAt(size_t col);

    // PR-A3: undo snapshot helpers. captureSnapshot reads the current
    // editing state; restoreSnapshot writes a snapshot back WITHOUT
    // firing _onTextChanged. pushUndo appends to `_undoStack` and
    // clears `_redoStack`. replaceRange is the single source of truth
    // for push calls — it fires for insertChar / deleteLeft /
    // deleteRight (all three call replaceRange). setText / clear push
    // directly because they bypass replaceRange.
    struct TextEditSnapshot {
        std::wstring text;
        size_t caret     = 0;
        size_t selStart  = 0;
        size_t selEnd    = 0;
        bool   hasSelection = false;
    };
    TextEditSnapshot captureSnapshot() const;
    void restoreSnapshot(const TextEditSnapshot& s);
    void pushUndo();

    std::wstring _text;
    size_t _caret = 0;
    size_t _selStart = 0;
    size_t _selEnd = 0;
    size_t _maxLength = 0;     // 0 = unlimited
    bool _readOnly = false;
    bool _passwordMode = false;
    // Caret blink: toggled each kCaretBlinkSeconds when focused.
    float _caretBlinkTimer = 0.0f;
    bool _caretVisible = true;
    std::function<void(const std::wstring&)> _onTextChanged;
    std::function<void(const std::wstring&)> _onSubmit;
    std::function<void()> _onFocusLostNotify;

    // Numeric scrub (optional).
    bool _numericScrubEnabled = false;
    bool _scrubArmed = false;
    bool _scrubbing = false;
    float _scrubStartX = 0.0f;
    double _scrubStartValue = 0.0;
    std::function<void(double)> _onNumericScrub;
    std::function<void(double)> _onNumericScrubDelta;
    static constexpr float kScrubThresholdPx = 3.0f;
    static constexpr float kScrubPixelsPerUnit = 2.0f;

    // =================================================================
    // IME composition state.
    // =================================================================
    // _compositionPreview holds the IME's pre-edit string (UTF-16
    // decoded from AYDevice's UTF-8 chunk). It's NOT merged into _text
    // until End fires — render shows it visually distinct (underline)
    // so users can see what's still being composed.
    //
    // _compositionCaretBytes is the byte offset from AYDevice (Win32
    // GCS_CURSORPOS). We translate to wchar_t-codepoint offset when we
    // actually need it (selection / replaceRange). Storing the byte
    // offset avoids re-decoding on every Update.
    //
    // _composing is the flag UIManager's state machine flips on
    // Start/End. Render uses it to decide whether to draw the
    // underline.
    std::wstring _compositionPreview;
    int          _compositionCaretBytes = 0;
    bool         _composing = false;

    // Placeholder state.
    std::wstring _placeholder;

    // =================================================================
    // Drag-select state.
    // =================================================================
    // _dragging is set by onMouseButtonDown (returns true so UIManager
    // captures) and cleared by onMouseButtonUp. While _dragging is true,
    // onMouseMove extends _selStart.._selEnd from _dragAnchorCol to the
    // current measured grapheme boundary.
    //
    // _dragAnchorWorld is the world-space mouse position at button-down.
    // We translate to a column through the same backend-aware measurement
    // helper used by rendering, so proportional fonts and grapheme clusters
    // share one geometry path.
    bool           _dragging = false;
    math::FVector2 _dragAnchorWorld = math::FVector2(0.0f, 0.0f);
    size_t         _dragAnchorCol = 0;

    // G6 — text alignment. Default Left preserves v1 contract.
    HAlign _hAlign = HAlign::Left;

    // =================================================================
    // PR-A3 — double-click detection state.
    // =================================================================
    // `_lastClickTime` is the elapsed-time value (in seconds, advanced
    // by tick(dt)) at which the most recent click landed. Negative
    // value means "no click pending" (initial state, or after a
    // successful double-click reset). On the second click within
    // kDoubleClickSeconds of the first AND within
    // kDoubleClickColSlack columns, onMouseButtonDown treats the click
    // as a double-click and calls selectWordAt.
    //
    // Using a tick-accumulated float rather than wall-clock avoids
    // pulling in a system-time API just for a single UX nicety. Tests
    // can drive the timer with explicit `tick(dt)` calls.
    // =================================================================
    float  _lastClickTime  = -1.0f;
    size_t _lastClickCol   = 0;

    // =================================================================
    // PR-A3 — undo / redo history.
    // =================================================================
    // Two stacks implementing linear history: every new edit clears
    // `_redoStack` (standard editor semantics). Bounded by
    // kMaxHistoryEntries to keep memory predictable in long sessions.
    // =================================================================
    std::vector<TextEditSnapshot> _undoStack;
    std::vector<TextEditSnapshot> _redoStack;
};

Widget* createTextInputWidget();

} // namespace ayt::ui
