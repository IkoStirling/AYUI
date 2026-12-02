#pragma once

#include "AYUI/IRenderBackend.h"

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace ayt::ui {

class UIFrameSnapshot;

enum class DisplayListPolicy {
    Retained,
    Immediate
};

// Backend-independent retained command list. It owns authored UI commands
// (rect/text/style/state), never bgfx transient buffers or backend UiItems.
// Replaying still submits a complete frame to the active IRenderBackend.
class DisplayList {
public:
    using Command = std::function<void(IRenderBackend&)>;

    void clear() { _commands.clear(); }
    bool empty() const { return _commands.empty(); }
    size_t size() const { return _commands.size(); }
    void replay(IRenderBackend& renderer) const;

private:
    friend class DisplayListRecorder;
    friend class UIFrameSnapshot;
    std::vector<Command> _commands;
};

/** Immutable, flattened UI commands; no Widget or producer callback survives
 * capture. Capture must run on the UI owner. Only CPU measurement queries may
 * reach metricsBackend, which must not be accessed concurrently during capture.
 * Replay runs on the backend owner and does not make that backend thread-safe.
 * Borrowed textures, resource mutation and offscreen passes are rejected before
 * touching metricsBackend. Fonts used for replay must remain available there.
 * This is a migration primitive, not an enabled editor render thread.
 */
class UIFrameSnapshot {
public:
    using Paint = std::function<void(IRenderBackend&)>;

    UIFrameSnapshot() = default;
    static UIFrameSnapshot capture(IRenderBackend& metricsBackend, const Paint& paint);
    // Preserve the Renderer composite boundary: populate, scene/Pass dispatch,
    // then flush. Both callbacks run now and are discarded before publication.
    static UIFrameSnapshot captureComposite(IRenderBackend& metricsBackend,
                                            const Paint& populate, const Paint& flush);
    bool empty() const { return !_commands || _commands->empty(); }
    size_t size() const { return _commands ? _commands->size() : 0; }
    void replay(IRenderBackend& backend) const;
    void replayPopulate(IRenderBackend& backend) const;
    void replayFlush(IRenderBackend& backend) const;

private:
    std::shared_ptr<const DisplayList> _commands;
    size_t _flushBegin = 0;
};

// Records one Widget::onRender call while forwarding it to the real backend,
// so the rebuild frame has exactly the same output as the immediate path.
// Path construction is retained as a backend-independent recipe. Other
// resource mutation and backend-pass control stay uncacheable; encountering
// either keeps the Widget on its legacy immediate fallback.
class DisplayListRecorder final : public IRenderBackend {
public:
    DisplayListRecorder(IRenderBackend& target, DisplayList& output);

    bool isCacheable() const { return _cacheable; }
    bool isFrameCapture() const { return _frameCapture; }
    /// Return the backend whose text measurements this recorder forwards.
    IRenderBackend& metricsBackend() const { return _target; }

    // Some complex containers render selected children inside onRender to
    // preserve background/content/chrome order. Keep that child traversal as
    // a dynamic command instead of flattening the child's current pixels or
    // commands into the parent's list.
    void recordAndForwardNested(DisplayList::Command command);

    void beginFrame() override;
    void endFrame() override;
    void setUiScale(float scale) override;
    float getUiScale() const override;
    void beginCanvas(const math::FRectangle& viewport) override;
    void endCanvas() override;
    void setBlendMode(BlendMode mode) override;
    void pushOpacity(float alpha) override;
    void popOpacity() override;
    void pushTransform(const math::Float4x4& transform) override;
    void popTransform() override;
    void pushClip(const math::FRectangle& bounds) override;
    DebugClip debugClip() const override { return _target.debugClip(); }
    void popClip() override;
    void setScissor(const math::FRectangle& bounds) override;

    void drawRect(const math::FRectangle& bounds, const math::FVector4& color) override;
    void drawRect(const math::FRectangle& bounds, void* textureHandle,
                  const math::FRectangle& uv) override;
    void drawText(const math::FRectangle& bounds, const std::wstring& text,
                  int fontSize, const math::FVector4& color) override;
    void drawText(const math::FRectangle& bounds, const std::wstring& text,
                  int fontSize, const TextStyle& style) override;
    void drawNinePatch(const math::FRectangle& bounds, void* textureHandle,
                       const math::FRectangle& uvRegion,
                       const math::FVector4& padding) override;
    void drawGradientRect(const math::FRectangle& bounds,
                          const math::FVector4& topLeft,
                          const math::FVector4& topRight,
                          const math::FVector4& bottomLeft,
                          const math::FVector4& bottomRight) override;
    void drawGradientRect(const math::FRectangle& bounds,
                          const math::FVector4& topColor,
                          const math::FVector4& bottomColor) override;
    void drawRect(const math::FRectangle& bounds, const BorderStyle& border) override;
    void drawBorderRect(const math::FRectangle& bounds, const math::FVector4& color,
                        float borderWidth, float cornerRadius = 0) override;
    void drawRoundedRect(const math::FRectangle& bounds, const math::FVector4& color,
                         float cornerRadius = 0) override;
    void drawRoundedRect(const math::FRectangle& bounds, const math::FVector4& color,
                         const CornerRadii& radii) override;
    void drawBorderRect(const math::FRectangle& bounds, const math::FVector4& color,
                        float borderWidth, const CornerRadii& radii) override;
    void drawCard(const math::FRectangle& bounds, const CardStyle& style) override;
    void drawRectShadow(const math::FRectangle& bounds, const ShadowStyle& shadow) override;
    void pushMask() override;
    void popMask() override;
    void drawWithAlpha(const math::FRectangle& bounds, void* textureHandle,
                       float alpha) override;
    void drawSprite(const math::FRectangle& bounds, void* atlasTexture,
                    const wchar_t* spriteName) override;
    void drawRectBlur(const math::FRectangle& bounds, float blurRadius,
                      BlurType type = BlurType::Gaussian) override;

    // Paths are retained as backend-independent construction recipes. Each
    // replay creates a temporary backend path, applies the recipe, draws or
    // pushes the clip, then releases it; no backend handle enters the list.
    PathHandle createPath() override;
    void releasePath(PathHandle path) override;
    void addPathRect(PathHandle path, const math::FRectangle& bounds,
                     PathWinding winding = PathWinding::CounterClockwise) override;
    void addPathRoundedRect(PathHandle path, const math::FRectangle& bounds,
                            float cornerRadius,
                            PathWinding winding = PathWinding::CounterClockwise) override;
    void addPathEllipse(PathHandle path, const math::FVector2& center,
                        float radiusX, float radiusY,
                        PathWinding winding = PathWinding::CounterClockwise) override;
    void addPathLine(PathHandle path, const math::FVector2& start,
                     const math::FVector2& end) override;
    void addPathBezier(PathHandle path, const math::FVector2& start,
                       const math::FVector2& control1,
                       const math::FVector2& control2,
                       const math::FVector2& end) override;
    void addPathArc(PathHandle path, const math::FVector2& center, float radius,
                    float startAngle, float endAngle,
                    PathWinding winding = PathWinding::CounterClockwise) override;
    void addPathPolygon(PathHandle path, const math::FVector2* points, int count,
                        PathWinding winding = PathWinding::CounterClockwise) override;
    void addPathContour(PathHandle path, const math::FVector2* points, int count,
                        bool closed,
                        PathWinding winding = PathWinding::CounterClockwise) override;
    void setPathFillColor(PathHandle path, const math::FVector4& color) override;
    void setPathStrokeColor(PathHandle path, const math::FVector4& color) override;
    void setPathStrokeWidth(PathHandle path, float width) override;
    void setPathStrokeStyle(PathHandle path, PathStrokeCap cap,
                            PathStrokeJoin join,
                            float miterLimit = 4.0f) override;
    void drawPath(PathHandle path, PathFillMode mode = PathFillMode::Fill) override;
    void pushPathClip(PathHandle path) override;
    void drawRectBlurWithMask(const math::FRectangle& bounds, PathHandle maskPath,
                              float blurRadius,
                              BlurType type = BlurType::Gaussian) override;

    ParticleHandle createParticleSystem(int maxParticles) override;
    void releaseParticleSystem(ParticleHandle system) override;
    void setParticleStyle(ParticleHandle system, const ParticleStyle& style) override;
    void addParticle(ParticleHandle system, const math::FVector2& position,
                     const math::FVector2& velocity, float life, float size) override;
    void updateParticleSystem(ParticleHandle system, float deltaTime) override;
    void drawParticleSystem(ParticleHandle system) override;

    bool supportsRenderTargets() const override;
    RenderTargetHandle createRenderTarget(int width, int height,
                                          bool hasAlpha = true) override;
    RenderTargetHandle createRenderTarget(const RenderTargetDesc& desc) override;
    bool resizeRenderTarget(RenderTargetHandle target,
                            const RenderTargetDesc& desc) override;
    void releaseRenderTarget(RenderTargetHandle target) override;
    void bindRenderTarget(RenderTargetHandle target) override;
    void* getRenderTargetTexture(RenderTargetHandle target) override;
    void blitRenderTarget(RenderTargetHandle source,
                          const math::FRectangle& destBounds) override;

    LayerHandle createLayer(const LayerDesc& desc) override;
    void releaseLayer(LayerHandle layer) override;
    bool updateLayer(LayerHandle layer, const LayerDesc& desc) override;
    bool beginLayerPaint(LayerHandle layer, const LayerPaint& paint) override;
    void endLayerPaint(LayerHandle layer) override;
    void compositeLayer(LayerHandle layer, const math::FRectangle& destBounds,
                        float opacity = 1.0f) override;
    void invalidateLayer(LayerHandle layer,
                         const math::FRectangle& damage = math::FRectangle()) override;
    bool isLayerDirty(LayerHandle layer) const override;
    void setLayerCacheBudgetBytes(size_t bytes) override;
    void resetLayerCacheStats() override;

    AnimationHandle createAnimation(float from, float to, float duration,
                                    AnimationCurve curve = AnimationCurve::EaseOut) override;
    AnimationHandle createAnimationVec2(const math::FVector2& from,
                                        const math::FVector2& to, float duration,
                                        AnimationCurve curve = AnimationCurve::EaseOut) override;
    AnimationHandle createAnimationVec4(const math::FVector4& from,
                                        const math::FVector4& to, float duration,
                                        AnimationCurve curve = AnimationCurve::EaseOut) override;
    void releaseAnimation(AnimationHandle anim) override;
    void setAnimationFlags(AnimationHandle anim, AnimationFlags flags) override;
    bool updateAnimation(AnimationHandle anim, float deltaTime) override;
    float getAnimationValue(AnimationHandle anim) const override;
    math::FVector2 getAnimationValueVec2(AnimationHandle anim) const override;
    math::FVector4 getAnimationValueVec4(AnimationHandle anim) const override;

    bool addColoredQuad(const math::FRectangle& bounds,
                        const math::FVector4& color) override;
    bool addTexturedQuad(const math::FRectangle& bounds, void* textureHandle,
                         const math::FRectangle& uv,
                         const math::FVector4& tint = math::FVector4(1, 1, 1, 1)) override;
    void flushBatches() override;
    void flush() override;
    int getDrawCallCount() const override;
    int getTriangleCount() const override;
    int getVertexCount() const override;
    void pushPerformanceMarker(const char* name) override;
    void popPerformanceMarker() override;

    FontHandle loadFont(const wchar_t* path, int baseSize) override;
    void releaseFont(FontHandle font) override;
    FontHandle getFontHandle(const wchar_t* familyName, int baseSize) override;
    FontHandle registerFontFromMemory(const void* data, size_t dataSize,
                                      int baseSize) override;
    TextMetrics measureText(const std::wstring& text, int fontSize,
                            float maxWidth = 0.0f) const override;
    TextMetrics measureText(const std::wstring& text, int fontSize,
                            const TextStyle& style,
                            float maxWidth = 0.0f) const override;
    ShapedText shapeText(const std::wstring& text, int fontSize,
                         const TextStyle& style) const override;
    ayt::font::FontMetrics getFontMetrics(FontHandle font) const override;
    size_t getAvailableVideoMemory() const override;
    std::string getDriverVersion() const override;
    std::string getBackendName() const override;

private:
    friend class UIFrameSnapshot;
    DisplayListRecorder(IRenderBackend& target, DisplayList& output, bool frameCapture);
    struct RecordedPath;
    void append(DisplayList::Command command);
    void disableCaching();
    void requireOwnedTexture(void* handle);
    [[noreturn]] void rejectCapture(const char* operation) const;
    std::shared_ptr<RecordedPath> findRecordedPath(PathHandle path) const;

    IRenderBackend& _target;
    DisplayList& _output;
    bool _cacheable = true;
    bool _frameCapture = false;
    mutable bool _captureFailed = false;
    float _capturedUiScale = 1.0f;
    int _nextRecordedPathId = 1;
    std::unordered_map<int, std::shared_ptr<RecordedPath>> _recordedPaths;
};

} // namespace ayt::ui
