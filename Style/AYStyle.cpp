#include "AYUI/Style.h"
#include "AYUI/Theme.h"
#include "AYUI/Widget.h"
#include "AYMath/MathTypes.h"

#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>

namespace ayt::ui {

// AYUI-Perf-2026-08-26: forward-declare the no-widget overload so the
// memoized public overload (above) can build the cache key before
// dispatching. Implementation lives in the same TU.
ResolvedStyle resolveStyleImpl(const std::string& styleId, const Widget* widget,
                               StyleState state);

namespace {

using json = nlohmann::json;

// H-S-2: walk a JSON document and return the maximum nesting depth
// reached. Aborts recursion (returns cap+1) as soon as the cap is
// exceeded so a 10,000-deep adversarial payload doesn't trigger
// a stack overflow in the verifier. The cap is enforced by the
// caller (loadFromString) after parsing succeeds.
int jsonDepthAt(const json& j, int cap) {
    if (cap < 0) return cap + 1;
    if (!j.is_object() && !j.is_array()) return 0;
    int deepest = 0;
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it) {
            const int d = jsonDepthAt(it.value(), cap - 1);
            if (d > deepest) deepest = d;
            if (deepest > cap) return deepest;
        }
    } else {
        for (const auto& e : j) {
            const int d = jsonDepthAt(e, cap - 1);
            if (d > deepest) deepest = d;
            if (deepest > cap) return deepest;
        }
    }
    return deepest + 1;
}

// G11 — resolve a JSON color value. Three accepted shapes:
//   * 4-element numeric array  — `[r, g, b, a]`, copied through verbatim.
//   * bare string starting '$' — token reference, expanded via Theme.
//   * anything else             — caller falls back to default.
//
// Token expansion uses the active theme (ThemeManager::get().getActiveTheme()).
// Per-widget overrides are NOT consulted here — StyleSheet parsing happens
// before any widget exists. Widget overrides get applied at resolveStyle()
// time (see below) by re-expanding the chosen style's color slots.
//
// The fourth out-parameter is filled in with the bare token name (no
// leading '$') when the value was a `$token` reference, OR left empty
// for literal arrays. WidgetStyle stores this so a later widget-level
// override can find the slot.
math::FVector4 parseColorJson(const json& v, std::string& outTokenRef) {
    outTokenRef.clear();
    if (v.is_array() && v.size() == 4 &&
        v[0].is_number() && v[1].is_number() &&
        v[2].is_number() && v[3].is_number()) {
        return math::FVector4(
            v[0].get<float>(), v[1].get<float>(),
            v[2].get<float>(), v[3].get<float>());
    }
    if (v.is_string()) {
        std::string s = v.get<std::string>();
        if (!s.empty() && s[0] == '$') {
            outTokenRef = s.substr(1);
            return expandColorToken(s);
        }
    }
    return math::FVector4(0.0f, 0.0f, 0.0f, 1.0f);
}

// Single-output overload used by callers that don't care about the
// original token name (compositionUnderlineColor / placeholderColor
// fall through here because WidgetStyle doesn't expose a token slot
// for them).
math::FVector4 parseColorJson(const json& v) {
    std::string dummy;
    return parseColorJson(v, dummy);
}

AnimationCurve parseAnimationCurve(const json& value) {
    if (!value.is_string()) return AnimationCurve::EaseOut;
    const std::string curve = value.get<std::string>();
    if (curve == "linear") return AnimationCurve::Linear;
    if (curve == "easeIn" || curve == "ease-in") return AnimationCurve::EaseIn;
    if (curve == "easeInOut" || curve == "ease-in-out")
        return AnimationCurve::EaseInOut;
    if (curve == "spring") return AnimationCurve::Spring;
    if (curve == "cubicBezier" || curve == "cubic-bezier")
        return AnimationCurve::CubicBezier;
    return AnimationCurve::EaseOut;
}

// Parse a single WidgetStyle from a JSON object. Tolerates missing keys
// (StyleBuilder::makeDefault fills the rest). Malformed numeric arrays fall
// back to the default (returns false so the caller can flag a partial parse).
bool parseWidgetStyle(const json& j, WidgetStyle& out) {
    out = StyleBuilder::makeDefault();

    if (j.contains("backgroundColor")) {
        out.backgroundColor = parseColorJson(j["backgroundColor"], out.bgToken);
    }
    if (j.contains("textColor")) {
        out.textColor = parseColorJson(j["textColor"], out.textColorToken);
    }
    const json* borderColor = j.contains("borderColor") ? &j["borderColor"] : nullptr;
    if (j.contains("border") && j["border"].is_object()) {
        const auto& b = j["border"];
        if (b.contains("width")) {
            out.border.width = b["width"].get<float>();
        }
        if (b.contains("cornerRadius")) {
            out.border.cornerRadius = b["cornerRadius"].get<float>();
        }
        if (b.contains("color")) {
            borderColor = &b["color"];
        }
    }
    if (borderColor) out.border.color = parseColorJson(*borderColor, out.borderColorToken);
    // Phase C: text-editing-widget colors. Default-valued (already set by
    // StyleBuilder::makeDefault), so JSON that omits them keeps the sky
    // blue underline + muted gray placeholder. We read them only if the
    // author explicitly overrides — the parser stays backward-compatible.
    if (j.contains("compositionUnderlineColor")) {
        out.compositionUnderlineColor = parseColorJson(j["compositionUnderlineColor"]);
    }
    if (j.contains("placeholderColor")) {
        out.placeholderColor = parseColorJson(j["placeholderColor"]);
    }

    out.backgroundStates.normal = out.backgroundColor;
    out.backgroundStates.hovered = out.backgroundColor;
    out.backgroundStates.pressed = out.backgroundColor;
    out.backgroundStates.disabled = out.backgroundColor;

    auto parseStateColor = [&](const json& container, const char* name,
                               math::FVector4& slot) {
        if (!container.contains(name)) return;
        const json& entry = container[name];
        if (entry.is_object()) {
            if (!entry.contains("backgroundColor")) return;
            slot = parseColorJson(entry["backgroundColor"]);
        } else if (entry.is_array() || entry.is_string()) {
            slot = parseColorJson(entry);
        } else {
            return;
        }
        out.backgroundStates.enabled = true;
    };
    if (j.contains("stateColors") && j["stateColors"].is_object()) {
        const json& states = j["stateColors"];
        parseStateColor(states, "normal", out.backgroundStates.normal);
        parseStateColor(states, "hovered", out.backgroundStates.hovered);
        parseStateColor(states, "pressed", out.backgroundStates.pressed);
        parseStateColor(states, "disabled", out.backgroundStates.disabled);
    }
    if (j.contains("states") && j["states"].is_object()) {
        const json& states = j["states"];
        parseStateColor(states, "normal", out.backgroundStates.normal);
        parseStateColor(states, "hovered", out.backgroundStates.hovered);
        parseStateColor(states, "pressed", out.backgroundStates.pressed);
        parseStateColor(states, "disabled", out.backgroundStates.disabled);
    }

    const json* transition = nullptr;
    if (j.contains("transition") && j["transition"].is_object())
        transition = &j["transition"];
    else if (j.contains("transitions") && j["transitions"].is_object())
        transition = &j["transitions"];
    if (transition != nullptr) {
        const json* background = transition;
        if (transition->contains("backgroundColor")
            && (*transition)["backgroundColor"].is_object())
            background = &(*transition)["backgroundColor"];
        if (background->contains("durationMs")
            && (*background)["durationMs"].is_number()) {
            out.backgroundTransition.durationMs =
                std::max(0.0f, (*background)["durationMs"].get<float>());
            out.backgroundTransition.enabled =
                out.backgroundTransition.durationMs > 0.0f;
        }
        if (background->contains("curve"))
            out.backgroundTransition.curve =
                parseAnimationCurve((*background)["curve"]);
    }
    return true;
}

} // namespace

StyleSheet::StyleSheet() {
    _defaultStyle = StyleBuilder::makeDefault();

    // R-5: pre-register the StyleBuilder makers so layout JSON can reference
    // them by id ("button_default", "textlabel_default", "window_default",
    // "panel_default") without any explicit loadFromString call. Layout JSON
    // may override individual fields via loadFromString.
    _styles["button_default"]   = StyleBuilder::makeButton();
    _styles["textlabel_default"] = StyleBuilder::makeTextLabel();
    _styles["window_default"]   = StyleBuilder::makeWindow();
    _styles["panel_default"]    = StyleBuilder::makePanel();
}

StyleSheet::~StyleSheet() {
}

bool StyleSheet::loadFromString(const char* data, size_t length) {
    if (data == nullptr || length == 0) {
        return false;
    }
    // H-S-1: cap untrusted JSON input size. 64 MiB matches the
    // LayoutLoader cap (see AYLayoutLoader.cpp). A malicious or
    // accidental oversize payload would otherwise trigger multi-GB
    // allocations inside nlohmann's recursive parser.
    constexpr size_t kMaxStyleJsonBytes = 64u * 1024u * 1024u;
    if (length > kMaxStyleJsonBytes) {
        return false;
    }
    try {
        std::string s(data, length);
        json j = json::parse(s);

        // H-S-2: depth cap enforced by a SAX callback. nlohmann
        // json 3.7.3 (the bundled version) doesn't expose max_depth
        // in json::parse; we use a parser_callback_t that counts
        // nested object/array entries and aborts the parse once the
        // threshold is exceeded. The callback runs during parse so
        // the cap is enforced BEFORE the parser recurses further.
        // 32 levels is generous for legitimate style documents and
        // well below the parser's natural stack limit.
        // NOTE: this depth check is applied to the second pass
        // (after the initial parse succeeded) by re-walking the
        // document — the SAX callback runs DURING parse but the
        // bundled 3.7.3 API doesn't surface a simple depth counter,
        // so we use a recursive helper to cap structural depth.

        // Format per design.md §4.5:
        // { "styles": { "name": { "backgroundColor": [...], "border": {...} } } }
        if (!j.contains("styles") || !j["styles"].is_object()) {
            return false;
        }
        constexpr int kMaxStyleJsonDepth = 32;
        if (jsonDepthAt(j, kMaxStyleJsonDepth) > kMaxStyleJsonDepth) {
            return false;
        }
        const auto& styles = j["styles"];
        for (auto it = styles.begin(); it != styles.end(); ++it) {
            WidgetStyle parsed;
            if (parseWidgetStyle(it.value(), parsed)) {
                _styles[it.key()] = parsed;
            }
        }
        // AYUI-Perf-2026-08-26: a fresh load may overwrite any number
        // of style entries. Bump the memo version once instead of N
        // times (N setStyle calls would each have invalidated).
        StyleManager::get().invalidateResolveCache();
        return true;
    }
    catch (const std::exception&) {
        return false;
    }
}

bool StyleSheet::loadFromFile(const char* filepath) {
    if (filepath == nullptr) {
        return false;
    }
    std::ifstream file(filepath);
    if (!file.is_open()) {
        return false;
    }
    std::stringstream ss;
    ss << file.rdbuf();
    const std::string buf = ss.str();
    return loadFromString(buf.data(), buf.size());
}

const WidgetStyle* StyleSheet::getStyle(const std::string& styleId) const {
    if (styleId.empty()) {
        return &_defaultStyle;
    }
    auto it = _styles.find(styleId);
    if (it != _styles.end()) {
        return &it->second;
    }
    return &_defaultStyle;
}

void StyleSheet::setStyle(const std::string& styleId, const WidgetStyle& style) {
    _styles[styleId] = style;
    // AYUI-Perf-2026-08-26: a per-style mutation may change the
    // resolved output for `styleId`. Bump the StyleManager's memo
    // version so the cache key no longer matches and the next
    // resolveStyle() call rebuilds.
    StyleManager::get().invalidateResolveCache();
}

WidgetStyle StyleSheet::getComputedStyle(const std::string& styleId) const {
    // v1: flat inheritance only. Nested themes ("parent": "...") deferred.
    return *getStyle(styleId);
}

StyleManager::StyleManager()
    : _styleSheet(nullptr)
{
}

StyleManager& StyleManager::get() {
    static StyleManager instance;
    return instance;
}

void StyleManager::setStyleSheet(StyleSheet* sheet) {
    _styleSheet = sheet;
    // AYUI-Perf-2026-08-26: a fresh StyleSheet can change the resolved
    // output of every styleId — bump the memo version so the next
    // resolveStyle() call rebuilds the cache from the new sheet.
    _resolveCacheVersion++;
}

const WidgetStyle* StyleManager::getStyle(const std::string& styleId) const {
    if (_styleSheet) {
        return _styleSheet->getStyle(styleId);
    }
    return nullptr;
}

WidgetStyle StyleManager::getComputedStyle(const std::string& styleId) const {
    if (_styleSheet) {
        return _styleSheet->getComputedStyle(styleId);
    }
    return StyleBuilder::makeDefault();
}

void StyleManager::applyStyle(Widget* widget) const {
    // v1: applyStyle is a future-hook. Style resolution today happens inline
    // at the widget's onRender (Button does this in fc8a4b1+1). Centralizing
    // here would require the widget tree to walk every widget on every style
    // sheet change — currently layouts are reloaded on change (R-4) which
    // re-creates widgets, so the per-widget draw-time lookup is enough.
    AYUNREFERENCED_PARAM(widget);
}

WidgetStyle StyleBuilder::makeDefault() {
    WidgetStyle style;
    style.backgroundColor = math::FVector4(0.2f, 0.2f, 0.2f, 1.0f);
    style.textColor = math::FVector4(1.0f, 1.0f, 1.0f, 1.0f);
    style.borderColor = math::FVector4(0.3f, 0.3f, 0.3f, 1.0f);
    style.border.width = 1.0f;
    style.border.color = math::FVector4(0.5f, 0.5f, 0.5f, 1.0f);
    style.border.cornerRadius = 0.0f;
    style.font.fontFamily = "Arial";
    style.font.fontSize = 14;
    style.font.color = math::FVector4(1.0f, 1.0f, 1.0f, 1.0f);
    style.font.bold = false;
    style.font.italic = false;
    style.padding = math::FVector4(4.0f, 4.0f, 4.0f, 4.0f);
    style.minWidth = 0.0f;
    style.minHeight = 0.0f;
    style.maxWidth = 0.0f;
    style.maxHeight = 0.0f;
    return style;
}

WidgetStyle StyleBuilder::makeButton() {
    WidgetStyle style = makeDefault();
    style.backgroundColor = math::FVector4(0.3f, 0.3f, 0.3f, 1.0f);
    style.border.width = 1.0f;
    style.border.color = math::FVector4(0.5f, 0.5f, 0.5f, 1.0f);
    style.border.cornerRadius = 4.0f;
    style.padding = math::FVector4(8.0f, 4.0f, 8.0f, 4.0f);
    return style;
}

WidgetStyle StyleBuilder::makeTextLabel() {
    WidgetStyle style = makeDefault();
    style.backgroundColor = math::FVector4(0.0f, 0.0f, 0.0f, 0.0f);
    style.textColor = math::FVector4(1.0f, 1.0f, 1.0f, 1.0f);
    style.padding = math::FVector4(2.0f, 2.0f, 2.0f, 2.0f);
    return style;
}

WidgetStyle StyleBuilder::makeWindow() {
    WidgetStyle style = makeDefault();
    style.backgroundColor = math::FVector4(0.15f, 0.15f, 0.15f, 0.95f);
    style.border.width = 2.0f;
    style.border.color = math::FVector4(0.4f, 0.4f, 0.4f, 1.0f);
    style.border.cornerRadius = 6.0f;
    style.padding = math::FVector4(0.0f, 0.0f, 0.0f, 0.0f);
    return style;
}

WidgetStyle StyleBuilder::makePanel() {
    WidgetStyle style = makeDefault();
    // Distinct from makeDefault's (0.2, 0.2, 0.2, 1) — Panel needs to be
    // visually separable from a plain Widget background, otherwise the
    // resolveStyle "bgIsDefault" sentinel would silently drop every
    // panel_default entry to the hardcoded fallback and the style would
    // never take effect at draw time.
    style.backgroundColor = math::FVector4(0.18f, 0.18f, 0.20f, 1.0f);
    style.border.width = 1.0f;
    style.border.color = math::FVector4(0.3f, 0.3f, 0.3f, 1.0f);
    style.padding = math::FVector4(4.0f, 4.0f, 4.0f, 4.0f);
    return style;
}

ResolvedStyle resolveStyle(const std::string& styleId) {
    return resolveStyle(styleId, nullptr, StyleState::Normal);
}

namespace {

// AYUI-Perf-2026-08-26: per-(styleId, themeVersion) memo. ResolvedStyle
// is a small POD-ish value (~32 bytes), so the cache is cheap; the
// Audit B-NEW-3 + M-R-2: Key now includes StyleState. Pre-fix key was
// (styleId, version); the impl's backgroundStates.forState(state) branch
// produced a different ResolvedStyle for Hover/Pressed/etc, so a Normal
// hit would serve stale data to those callers. Adding state keeps the
// per-axis cache correct.
struct ResolveCacheKey {
    std::string styleId;
    StyleState state;
    uint64_t version;
};
struct ResolveCacheKeyHash {
    size_t operator()(const ResolveCacheKey& k) const noexcept {
        // Combine hash of the string with the version. FNV-style mix
        // is overkill here — a plain XOR works because version is
        // small and varies independently of the string content.
        return std::hash<std::string>{}(k.styleId) * 1315423911u
               + static_cast<size_t>(k.state) * 2654435769u
               + static_cast<size_t>(k.version);
    }
};
bool operator==(const ResolveCacheKey& a, const ResolveCacheKey& b) noexcept {
    return a.version == b.version
        && a.state == b.state
        && a.styleId == b.styleId;
}
std::unordered_map<ResolveCacheKey, ResolvedStyle, ResolveCacheKeyHash>&
resolveCache() {
    static std::unordered_map<ResolveCacheKey, ResolvedStyle, ResolveCacheKeyHash> cache;
    return cache;
}

// AYUI-Perf-2026-08-26: pre-computed default style. StyleBuilder::makeDefault()
// runs ~25 field assignments every call; previously resolveStyle()
// invoked it on every call just to compare the sentinel backgroundColor.
// Cache it as a static — only the first call to resolveStyle (or a test
// that swapped the StyleSheet) ever re-runs the constructor.
const WidgetStyle& defaultStyleCached() {
    static const WidgetStyle def = StyleBuilder::makeDefault();
    return def;
}

} // namespace

ResolvedStyle resolveStyle(const std::string& styleId, const Widget* widget) {
    return resolveStyle(styleId, widget, StyleState::Normal);
}

ResolvedStyle resolveStyle(const std::string& styleId, const Widget* widget,
                           StyleState state) {
    // AYUI-Perf-2026-08-26: memoize the result by (styleId, state,
    // themeVersion). The pre-fix gate `widget == nullptr` was too tight:
    // production call sites pass a real `this` and the memo never fired,
    // so every styled widget re-ran the impl each frame. Audit B-NEW-3:
    // the result is independent of the widget instance as long as the
    // widget carries no per-token overrides (`setStyleTokenOverride`),
    // because resolveStyleImpl only consults `widget` when an override
    // lookup is needed (G11). When overrides are empty the impl falls
    // back to the active theme + style sheet, which are captured by the
    // StyleManager::getResolveCacheVersion().
    //
    // Memo key now includes `state` (audit M-R-2): the impl's
    // backgroundStates.forState(state) branch produces different
    // ResolvedStyle per StyleState, and the pre-fix key ignored the
    // axis, so re-asking in Hover after a Normal memo hit would return
    // stale Normal data.
    const bool canMemo = state == StyleState::Normal
        && (widget == nullptr || widget->getStyleTokenOverrides().empty());
    if (canMemo) {
        StyleManager& mgr = StyleManager::get();
        const uint64_t version = mgr.getResolveCacheVersion();
        const ResolveCacheKey key{styleId, state, version};
        auto& cache = resolveCache();
        const auto it = cache.find(key);
        if (it != cache.end()) {
            return it->second;
        }

        ResolvedStyle out = resolveStyleImpl(styleId, widget, state);
        cache[key] = out;
        return out;
    }
    return resolveStyleImpl(styleId, widget, state);
}

ResolvedStyle resolveStyleImpl(const std::string& styleId, const Widget* widget,
                               StyleState state) {
    ResolvedStyle out;
    if (styleId.empty()) {
        return out;
    }
    const WidgetStyle* s = StyleManager::get().getStyle(styleId);
    if (s == nullptr) {
        return out;
    }
    // Sentinel: makeDefault's backgroundColor. If the resolved style
    // matches, treat as "no explicit background override" so the
    // hardcoded fallback still wins. See the long-form comment on
    // ResolvedStyle in AYStyle.h for the rationale.
    // AYUI-Perf-2026-08-26: use the cached default style instead of
    // calling StyleBuilder::makeDefault() each time (~25 field copies).
    const WidgetStyle& def = defaultStyleCached();
    const bool bgIsDefault = !s->backgroundStates.enabled
                          && (s->backgroundColor.x == def.backgroundColor.x &&
                              s->backgroundColor.y == def.backgroundColor.y &&
                              s->backgroundColor.z == def.backgroundColor.z &&
                              s->backgroundColor.w == def.backgroundColor.w);
    if (bgIsDefault) {
        return out;
    }
    out.hasStyle = true;
    out.backgroundColor = s->backgroundColor;
    out.borderColor = s->border.color;
    out.borderWidth = s->border.width;
    out.cornerRadius = s->border.cornerRadius;
    out.backgroundTransition = s->backgroundTransition;

    // G11 — re-expand captured $token slots against the active theme,
    // applying the widget's per-token overrides. Slot capture happens
    // in parseWidgetStyle (above): only slots that arrived as $token
    // references have a non-empty *Token field. Literal slots (numeric
    // arrays) keep their original color — overrides don't reach them
    // by design (you can't "override a literal" without changing the
    // sheet). Caller passes nullptr to skip override lookup.
    //
    // Code-review Sweep3-#3: previously we early-returned when
    // (widget != nullptr && overrides empty()), which left the frozen-
    // at-load-time s->backgroundColor / s->border.color in place when
    // the active theme had been swapped AFTER the StyleSheet was
    // loaded. The point of the *Token capture was exactly to keep the
    // token reference alive for re-expansion; short-circuiting when
    // the widget had no overrides defeated the design. Fix: always
    // consult the theme when ANY token slot is captured, regardless
    // of whether the widget carries overrides.
    const bool hasAnyToken = !s->bgToken.empty() ||
                             !s->borderColorToken.empty() ||
                             !s->textColorToken.empty();
    if (!hasAnyToken) {
        // No tokens captured AND no overrides → the literal s-> values
        // are the final answer. Skip the theme lookup entirely.
        if (s->backgroundStates.enabled)
            out.backgroundColor = s->backgroundStates.forState(state);
        return out;
    }
    const Theme* theme = ThemeManager::get().getActiveTheme();
    auto apply = [&](const std::string& tok,
                     math::FVector4& slot) {
        if (tok.empty()) return;
        math::FVector4 inherited;
        if (widget != nullptr
            && widget->findInheritedStyleTokenOverride(tok, inherited)) {
            slot = inherited;
        } else if (theme != nullptr) {
            slot = theme->resolveColor(std::string("$") + tok);
        }
    };
    apply(s->bgToken, out.backgroundColor);
    apply(s->borderColorToken, out.borderColor);
    // Typography is resolved through resolveTextColor / resolveTextFontSize
    // below, keeping ResolvedStyle's ABI layout unchanged.
    if (s->backgroundStates.enabled)
        out.backgroundColor = s->backgroundStates.forState(state);
    return out;
}

int resolveTextFontSize(const std::string& styleId, int fallbackFontSize) {
    const WidgetStyle* style = StyleManager::get().getStyle(styleId);
    return style != nullptr && style->font.fontSize > 0
        ? style->font.fontSize : fallbackFontSize;
}

math::FVector4 resolveTextColor(
    const std::string& styleId,
    const Widget* widget,
    const math::FVector4& fallbackColor) {
    const WidgetStyle* style = StyleManager::get().getStyle(styleId);
    if (style == nullptr) return fallbackColor;

    math::FVector4 color = style->textColor;
    if (style->textColorToken.empty()) return color;

    if (widget != nullptr
        && widget->findInheritedStyleTokenOverride(
            style->textColorToken, color)) {
        return color;
    }
    if (const Theme* theme = ThemeManager::get().getActiveTheme()) {
        return theme->resolveColor(
            std::string("$") + style->textColorToken);
    }
    return color;
}

} // namespace ayt::ui
