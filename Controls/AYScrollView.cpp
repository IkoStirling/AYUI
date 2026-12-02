#include "AYUI/ScrollView.h"
#include "AYUI/IRenderBackend.h"
#include "AYUI/Style.h"
#include "AYUI/ScrollBarSync.h"
#include "AYMath/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace ayt::ui {

ScrollView::ScrollView() {
    ensureBarsCreated();
}

ScrollView::~ScrollView() {
    // Bars were added via addChildExternal (host-lifetime semantics so
    // TextArea / ListView can hold a ScrollView without re-owning its
    // bars). But when *we* are destroyed, destroyWidgetTree SKIPS
    // externally-owned children — which would leak both ScrollBars.
    // Mirror the rebuildRows() teardown pattern: detach + delete.
    //
    // _content is host-owned (caller passes a Widget* whose lifetime it
    // manages), so do NOT free it here.
    const auto contentIt = std::find(getChildren().begin(), getChildren().end(),
                                     _content);
    if (_content != nullptr && contentIt != getChildren().end()) {
        if (_content->isExternallyOwned()) {
            removeChild(_content);
        } else {
            destroyWidgetTree(_content);
        }
    }
    _content = nullptr;

    if (_vbar != nullptr) {
        if (_vbar->getParent() == this) {
            removeChild(_vbar);
        }
        delete _vbar;
        _vbar = nullptr;
    }
    if (_hbar != nullptr) {
        if (_hbar->getParent() == this) {
            removeChild(_hbar);
        }
        delete _hbar;
        _hbar = nullptr;
    }
}

void ScrollView::setContent(Widget* content) {
    setContentImpl(content, false);
}

void ScrollView::setContentOwned(Widget* content) {
    setContentImpl(content, true);
}

void ScrollView::setContentImpl(Widget* content, bool owned) {
    const auto oldIt = std::find(getChildren().begin(), getChildren().end(),
                                 _content);
    if (_content != nullptr && oldIt != getChildren().end()) {
        if (_content == content || _content->isExternallyOwned()) {
            removeChild(_content);
        } else {
            destroyWidgetTree(_content);
        }
    }
    _content = nullptr;
    if (content != nullptr) {
        if (content->getParent() != nullptr) {
            content->detachFromParent();
        }
        if (owned) addChild(content);
        else addChildExternal(content);
        _content = content;
        if (_vbar == nullptr
            && _vbarVisibility != ScrollBarVisibility::Hidden) {
            ensureBarsCreated();
        }
        syncBarsToOffset();
    }
}

void ScrollView::setContentSize(const math::FVector2& size) {
    _scrollState.setContentSize(size);
    _contentSizeExplicit = true;
    markDirty();
    syncBarsToOffset();
}

void ScrollView::setVerticalScrollBarVisibility(
    ScrollBarVisibility visibility) {
    if (_vbarVisibility == visibility) return;
    _vbarVisibility = visibility;
    if (visibility != ScrollBarVisibility::Hidden) ensureBarsCreated();
    syncBarsToOffset();
    markBoundsDirty();
    markDirty();
}

void ScrollView::setHorizontalScrollBarVisibility(
    ScrollBarVisibility visibility) {
    if (_hbarVisibility == visibility) return;
    _hbarVisibility = visibility;
    if (visibility != ScrollBarVisibility::Hidden) ensureBarsCreated();
    syncBarsToOffset();
    markBoundsDirty();
    markDirty();
}

void ScrollView::setVerticalScrollBarEnabled(bool enabled) {
    setVerticalScrollBarVisibility(enabled
        ? ScrollBarVisibility::Auto
        : ScrollBarVisibility::Hidden);
}

void ScrollView::setHorizontalScrollBarEnabled(bool enabled) {
    setHorizontalScrollBarVisibility(enabled
        ? ScrollBarVisibility::Auto
        : ScrollBarVisibility::Hidden);
}

void ScrollView::ensureBarsCreated() {
    if (_vbarVisibility != ScrollBarVisibility::Hidden && _vbar == nullptr) {
        _vbar = new ScrollBar();
        _vbar->setOrientation(ScrollBar::Orientation::Vertical);
        _vbar->setOnValueChanged([this](float v) {
            // A bar drag takes over from any glide in flight.
            if (!_syncingBars) {
                _scrollState.clearMomentum();
            }
            // PR-Container-Shared-Contract: route through ScrollableWidget::scrollBy
            // for the canonical clamp. Preserves ScrollView's behaviour: syncContent
            // position + fire _onScroll whenever the offset actually moved.
            const math::FVector2 vp = getViewportSize();
            const math::FVector2 delta(
                0.0f,
                v - _scrollState.getScrollOffset().y);
            if (_scrollState.scrollBy(delta, vp)) {
                syncContentPosition();
                if (_onScroll) _onScroll(_scrollState.getScrollOffset());
            }
        });
        addChildExternal(_vbar);
        _vbar->setVisible(_vbarVisibility == ScrollBarVisibility::Always);
    }
    if (_hbarVisibility != ScrollBarVisibility::Hidden && _hbar == nullptr) {
        _hbar = new ScrollBar();
        _hbar->setOrientation(ScrollBar::Orientation::Horizontal);
        _hbar->setOnValueChanged([this](float v) {
            if (!_syncingBars) {
                _scrollState.clearMomentum();
            }
            const math::FVector2 vp = getViewportSize();
            const math::FVector2 delta(
                v - _scrollState.getScrollOffset().x,
                0.0f);
            if (_scrollState.scrollBy(delta, vp)) {
                syncContentPosition();
                if (_onScroll) _onScroll(_scrollState.getScrollOffset());
            }
        });
        addChildExternal(_hbar);
        _hbar->setVisible(_hbarVisibility == ScrollBarVisibility::Always);
    }
}

math::FVector2 ScrollView::getViewportSize() const {
    const float barW = ScrollBar::kDefaultBarWidth;
    return math::FVector2(
        std::max(0.0f, getWidth()
            - ((_vbar != nullptr && _vbar->isVisible()) ? barW : 0.0f)),
        std::max(0.0f, getHeight()
            - ((_hbar != nullptr && _hbar->isVisible()) ? barW : 0.0f)));
}

void ScrollView::syncContentPosition() {
    if (_content == nullptr) return;
    // Pixel-snap: scroll state is already rounded in ScrollableWidget,
    // but belt-and-suspenders so layout never parks content on a
    // half-pixel (1px SDF borders shimmer under fractional offsets).
    const math::FVector2 off = _scrollState.getScrollOffset();
    const math::FVector2 prevPos = _content->getPosition();
    const math::FVector2 nextPos(-std::round(off.x), -std::round(off.y));
    // AYUI-DirtyRect-2026-08-26: only dirty when the offset actually
    // changed. setPosition already short-circuits on equal values, but
    // we want to markDirty() here only when work happened — otherwise a
    // scrollBy(0,0) would propagate a no-op markDirty up the tree.
    if (prevPos.x != nextPos.x || prevPos.y != nextPos.y) {
        _content->setPosition(nextPos);
        _content->markDirty();
        markDirty();
    }
}

// PR-Container-Contract-Cut2: getClientRect is the single source of truth
// for both render clip and hit-test gate. Same math as the legacy
// contentClipRect() helper (kept below as a thin alias so call sites that
// want to be explicit can still use it).
math::FRectangle ScrollView::getClientRect() const {
    math::FRectangle clip = getWorldBounds();
    // Inset by the frame stroke so scrolled children (e.g. ListView)
    // cannot paint over the border pixels — Gallery "page edge covered
    // by list" was getClientRect == full bounds while border was drawn
    // underneath content.
    constexpr float kBorder = 1.0f;
    clip.minX += kBorder;
    clip.minY += kBorder;
    clip.maxX -= kBorder;
    clip.maxY -= kBorder;
    if (clip.maxX < clip.minX) clip.maxX = clip.minX;
    if (clip.maxY < clip.minY) clip.maxY = clip.minY;

    const float barW = ScrollBar::kDefaultBarWidth;
    if (_vbar != nullptr && _vbar->isVisible()) {
        clip.maxX = std::max(clip.minX, clip.maxX - barW);
    }
    if (_hbar != nullptr && _hbar->isVisible()) {
        clip.maxY = std::max(clip.minY, clip.maxY - barW);
    }
    return clip;
}

math::FRectangle ScrollView::contentClipRect() const {
    // Legacy alias — kept so call sites that read this name still compile.
    return getClientRect();
}

void ScrollView::updateBarVisibility() {
    const math::FVector2 content = _scrollState.getContentSize();
    const float width = std::max(0.0f, getWidth());
    const float height = std::max(0.0f, getHeight());
    const float barW = ScrollBar::kDefaultBarWidth;
    constexpr float kOverflowEpsilon = 0.5f;

    bool showV = _vbarVisibility == ScrollBarVisibility::Always;
    bool showH = _hbarVisibility == ScrollBarVisibility::Always;

    // Start with only Always gutters, then add Auto gutters monotonically.
    // Two axes can trigger each other: a vertical gutter narrows the viewport
    // enough to require a horizontal bar, whose gutter can then require the
    // vertical bar. A bounded fixed-point pass makes that result stable and
    // avoids frame-to-frame visibility oscillation.
    for (int pass = 0; pass < 3; ++pass) {
        const float viewportW = std::max(0.0f, width - (showV ? barW : 0.0f));
        const float viewportH = std::max(0.0f, height - (showH ? barW : 0.0f));
        const bool nextV = _vbarVisibility == ScrollBarVisibility::Always
            || (_vbarVisibility == ScrollBarVisibility::Auto
                && height > 0.0f
                && content.y > viewportH + kOverflowEpsilon);
        const bool nextH = _hbarVisibility == ScrollBarVisibility::Always
            || (_hbarVisibility == ScrollBarVisibility::Auto
                && width > 0.0f
                && content.x > viewportW + kOverflowEpsilon);
        if (nextV == showV && nextH == showH) break;
        showV = nextV;
        showH = nextH;
    }

    if (_vbar != nullptr) _vbar->setVisible(showV);
    if (_hbar != nullptr) _hbar->setVisible(showH);
}

void ScrollView::layoutBars() {
    const float barW = ScrollBar::kDefaultBarWidth;
    const bool showV = _vbar != nullptr && _vbar->isVisible();
    const bool showH = _hbar != nullptr && _hbar->isVisible();
    if (_vbar != nullptr) {
        _vbar->setPosition(math::FVector2(getWidth() - barW, 0.0f));
        _vbar->setSize(math::FVector2(
            barW, std::max(0.0f, getHeight() - (showH ? barW : 0.0f))));
    }
    if (_hbar != nullptr) {
        _hbar->setPosition(math::FVector2(0.0f, getHeight() - barW));
        _hbar->setSize(math::FVector2(
            std::max(0.0f, getWidth() - (showV ? barW : 0.0f)), barW));
    }
}

void ScrollView::syncBarsToOffset() {
    const bool wasSyncing = _syncingBars;
    _syncingBars = true;
    updateBarVisibility();
    layoutBars();
    const math::FVector2 vp = getViewportSize();
    const math::FVector2 content = _scrollState.getContentSize();

    // A content shrink or an Auto bar disappearing enlarges the viewport.
    // Clamp a formerly valid offset immediately so hidden overflow cannot
    // leave the content parked outside its new range.
    const math::FVector2 oldOffset = _scrollState.getScrollOffset();
    const math::FVector2 clamped = ScrollableWidget::clampScrollOffset(
        oldOffset, vp, content);
    const bool offsetChanged = std::fabs(clamped.x - oldOffset.x) > 1e-5f
        || std::fabs(clamped.y - oldOffset.y) > 1e-5f;
    if (offsetChanged) {
        _scrollState.setScrollOffset(clamped);
        syncContentPosition();
    }
    // PR-SyncVerticalBar: direction-agnostic helper. ScrollView is the
    // only H consumer — passing .x keeps the contract identical.
    if (_vbarVisibility != ScrollBarVisibility::Hidden) {
        syncVerticalBar(_vbar, content.y, vp.y,
                        _scrollState.getScrollOffset().y);
    } else if (_vbar != nullptr) {
        _vbar->setVisible(false);
    }
    if (_hbarVisibility != ScrollBarVisibility::Hidden) {
        syncVerticalBar(_hbar, content.x, vp.x,
                        _scrollState.getScrollOffset().x);
    } else if (_hbar != nullptr) {
        _hbar->setVisible(false);
    }
    _syncingBars = wasSyncing;
    if (offsetChanged && _onScroll) {
        _onScroll(_scrollState.getScrollOffset());
    }
}

// AYUI-DirtyRect-2026-08-26 Batch B (rebase fix): performLayout was
// already declared public in the header (rebase fix for Test_DirtyRect's
// ScrollOffsetChangeTriggersRerender). The actual implementation lives
// further down in this file — see the second occurrence below.

bool ScrollView::scrollBy(const math::FVector2& delta) {
    _scrollState.clearMomentum();
    const bool changed = _scrollState.scrollBy(delta, getViewportSize());
    if (changed) {
        syncContentPosition();
        syncBarsToOffset();
        if (_onScroll) _onScroll(_scrollState.getScrollOffset());
    }
    return changed;
}

// PR-B3 — wheel handler. scrollBy accepts (dx, dy) where positive dy
// moves the scroll offset DOWN — i.e. reveals more content below the
// cursor (content moves up out of the viewport). Wheel conventions on
// every desktop OS are the same: positive deltaY = "user rolled the
// wheel away from them" = content moves UP = scrollOffset INCREASES.
// So we pass deltaY through unchanged here.
bool ScrollView::onMouseWheel(const UIMouseWheelEvent& e) {
    // UI-anim cut 2: applyWheel keeps the immediate scroll AND seeds the
    // glide velocity. The container-side sync (content position, bars,
    // _onScroll) still runs right here so the wheel frame paints
    // instantly — the glide only adds the post-wheel drift.
    const bool changed =
        _scrollState.applyWheel(math::FVector2(0.0f, e.deltaY), getViewportSize());
    if (changed) {
        syncContentPosition();
        syncBarsToOffset();
        if (_onScroll) _onScroll(_scrollState.getScrollOffset());
    }
    return changed;
}

void ScrollView::tick(float dt) {
    // Chain the base cascade first (opacity/position tweens of this
    // widget + virtual tick of content children), then glide.
    CompoundWidget::tick(dt);
    math::FVector2 d;
    if (_scrollState.advanceMomentum(dt, getViewportSize(), d)) {
        scrollBy(d);
    }
}

void ScrollView::performLayout() {
    // Default size — sensible default 200x150 if not set by host.
    if (getWidth() <= 0.0f) {
        setSize(math::FVector2(200.0f, 150.0f));
    }
    if (_vbarVisibility != ScrollBarVisibility::Hidden) ensureBarsCreated();
    if (_hbarVisibility != ScrollBarVisibility::Hidden) ensureBarsCreated();
    updateBarVisibility();
    layoutBars();

    auto clientSize = [this]() -> math::FVector2 {
        const math::FRectangle c = getClientRect();
        return math::FVector2(
            std::max(0.0f, c.maxX - c.minX),
            std::max(0.0f, c.maxY - c.minY));
    };

    // Vertical-scroll hosts (Gallery content_scroll: hbar off) size the
    // content widget to the client width / preferred height so hit-test
    // bounds match paint. Horizontal overflow hosts (ToolBar) size their
    // content strip themselves — forcing viewport size first would squash
    // natural width and hide the hbar.
    const bool sizeContentToClient = (_content != nullptr)
        && _content->isLayoutSizeManaged()
        && _hbarVisibility == ScrollBarVisibility::Hidden
        && !_contentSizeExplicit;

    if (sizeContentToClient) {
        const math::FVector2 cs = clientSize();
        const math::FVector2 probe(
            cs.x > 0.0f ? cs.x : std::max(getWidth(), 1.0f),
            cs.y > 0.0f ? cs.y : std::max(getHeight(), 1.0f));
        if (std::fabs(_content->getSize().x - probe.x) > 0.5f
            || std::fabs(_content->getSize().y - probe.y) > 0.5f) {
            _content->setSize(probe);
        }
    }

    CompoundWidget::performLayout();

    if (_content != nullptr) {
        if (sizeContentToClient) {
            // H-R-4: cap the refit loop. Pre-fix the post-vbar refit ran
            // exactly once on mismatch. If the second fitContent() still
            // disagrees with clientSize (because the content's preferred
            // height depends on its own width in pathological hosts),
            // we would never converge. We bound the number of fitContent
            // invocations by kMaxRefitIterations and stop with the latest
            // best effort once we hit the cap. Empirically 4 iterations
            // is enough for vbar/hbar appearing/disappearing cascades.
            constexpr int kMaxRefitIterations = 4;
            int refitCount = 0;
            auto fitContent = [&]() {
                const math::FVector2 cs = clientSize();
                const math::FVector2 pref = _content->getPreferredContentSize();
                math::FVector2 next(cs.x > 0.0f ? cs.x : pref.x,
                                    std::max(cs.y, pref.y));
                if (std::fabs(_content->getSize().x - next.x) > 0.5f
                    || std::fabs(_content->getSize().y - next.y) > 0.5f) {
                    _content->setSize(next);
                    if (!_content->getChildren().empty()) {
                        _content->performLayout();
                    }
                }
                const math::FVector2 known = _scrollState.getContentSize();
                const math::FVector2 contentSz = _content->getSize();
                if (!_contentSizeExplicit
                    && (std::fabs(contentSz.x - known.x) > 0.5f
                        || std::fabs(contentSz.y - known.y) > 0.5f)) {
                    _scrollState.setContentSize(contentSz);
                }
                syncContentPosition();
                syncBarsToOffset();
            };
            fitContent();
            // VBar may have just appeared and inset the client — refit.
            // H-R-4: bounded by kMaxRefitIterations to avoid pathological
            // hosts where content preferred height depends on its own
            // width (would otherwise refit forever).
            while (refitCount < kMaxRefitIterations) {
                const float w1 = _content->getSize().x;
                const float w2 = clientSize().x;
                if (w2 <= 0.0f || std::fabs(w1 - w2) <= 0.5f) break;
                ++refitCount;
                fitContent();
            }
        } else {
            // Legacy / horizontal-overflow path: sample preferred without
            // rewriting the content widget's size.
            const math::FVector2 pref = _content->getPreferredContentSize();
            const math::FVector2 sz = _content->getSize();
            const math::FVector2 next(
                std::max(pref.x, sz.x),
                std::max(pref.y, sz.y));
            const math::FVector2 known = _scrollState.getContentSize();
            if (!_contentSizeExplicit
                && (std::fabs(next.x - known.x) > 0.5f
                    || std::fabs(next.y - known.y) > 0.5f)) {
                _scrollState.setContentSize(next);
            }
            syncContentPosition();
            syncBarsToOffset();
        }
    }
    // Content measurement can change Auto visibility. Reposition both bars
    // after the final fixed-point result so they meet without overlapping.
    layoutBars();
}

void ScrollView::onRender(IRenderBackend& renderer) {
    math::FRectangle bounds = getWorldBounds();
    if (bounds.maxX <= bounds.minX || bounds.maxY <= bounds.minY) return;

    // Background (resolveStyle pattern).
    const ResolvedStyle style = resolveStyle(getStyleId(), this);
    math::FVector4 bg = math::FVector4(0.12f, 0.12f, 0.13f, 1.0f);
    if (style.hasStyle) bg = style.backgroundColor;
    // B3: rounded fill matches the 2px rounded border (drawn last).
    renderer.drawRoundedRect(bounds, bg, 2.0f);

    // Clip + permanently-offset content (see syncContentPosition).
    // getClientRect is inset by the frame border so content cannot cover
    // the stroke. Border is painted AFTER content/bars so chrome wins
    // z-order even if a child kisses the clip edge.
    if (_content != nullptr) {
        syncContentPosition();
        renderer.pushClip(getClientRect());
        _content->render(renderer);
        renderer.popClip();
    }
    if (_vbar != nullptr) _vbar->render(renderer);
    if (_hbar != nullptr) _hbar->render(renderer);

    renderer.drawBorderRect(bounds,
        math::FVector4(0.45f, 0.45f, 0.5f, 1.0f), 1.0f, 2.0f);
}

void ScrollView::renderChildren(IRenderBackend& renderer) {
    // PR-Container-Contract-Cut2: helper handles push/pop balance and
    // skips _vbar/_hbar so bars remain painted after popClip (in
    // onRender above) instead of being clipped out by the cascade.
    // _content is also skipped — it has its own onRender path because
    // of the -scrollOffset sync; double-painting it under the helper
    // would redraw the scrolled frame over the chrome.
    compoundDescendClippedRender(this, renderer, {_vbar, _hbar, _content});
}

Widget* ScrollView::hitTest(const math::FVector2& worldPos) {
    if (!isVisible()) return nullptr;
    const math::FRectangle bounds = getWorldBounds();
    if (!bounds.contains(worldPos)) return nullptr;

    // PR-Container-Contract-Cut2: bars get first crack at the click
    // (they're chrome — visible above content). After bars, defer to
    // the shared clipped helper so the descent path matches the
    // render clip exactly (same getClientRect gate).
    if (_vbar != nullptr && _vbar->isVisible()) {
        if (Widget* hit = _vbar->hitTest(worldPos)) {
            return hit;
        }
    }
    if (_hbar != nullptr && _hbar->isVisible()) {
        if (Widget* hit = _hbar->hitTest(worldPos)) {
            return hit;
        }
    }
    // syncContentPosition must run BEFORE the helper so the descendant
    // tree (rooted at _content) has the -scrollOffset layout that the
    // clipped gate was derived against.
    if (_content != nullptr) {
        syncContentPosition();
    }
    return compoundDescendHitTestClipped(this, worldPos);
}

Widget* createScrollViewWidget() {
    return new ScrollView();
}

} // namespace ayt::ui
