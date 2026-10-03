#include "AYTest.h"
#include "AYUI/DisplayList.h"
#include "AYUI/MockRenderer.h"
#include "AYUI/SvgIcon.h"
#include "AYUI/UIManager.h"
#include "AYUI/Widget.h"

#include <array>
#include <exception>
#include <stdexcept>
#include <thread>

using namespace ayt::ui;
using namespace ayt::math;

TEST_SUITE(AYUI_UIFrameSnapshot)

namespace {

struct FrameBackend : MockRenderer {
    std::vector<std::string> trace;
    int pathsCreated = 0;
    int pathsReleased = 0;
    int mutations = 0;
    int draws = 0;
    FRectangle canvas;
    void beginFrame() override { trace.push_back("begin"); MockRenderer::beginFrame(); }
    void endFrame() override { trace.push_back("end"); }
    void beginCanvas(const FRectangle& bounds) override { trace.push_back("canvas"); canvas = bounds; }
    void endCanvas() override { trace.push_back("endCanvas"); }
    void setUiScale(float value) override { trace.push_back("scale"); MockRenderer::setUiScale(value); }
    void drawRect(const FRectangle& b, const FVector4& c) override {
        ++draws; MockRenderer::drawRect(b, c);
    }
    PathHandle createPath() override { ++pathsCreated; return MockRenderer::createPath(); }
    void releasePath(PathHandle p) override { ++pathsReleased; MockRenderer::releasePath(p); }
    RenderTargetHandle createRenderTarget(int w, int h, bool a) override {
        ++mutations; return MockRenderer::createRenderTarget(w, h, a);
    }
    void releaseParticleSystem(ParticleHandle) override { ++mutations; }
    void releaseFont(FontHandle) override { ++mutations; }
    void setLayerCacheBudgetBytes(size_t) override { ++mutations; }
    void releaseAnimation(AnimationHandle) override { ++mutations; }
};

struct Painter : Widget {
    FVector4 color{1, 0, 0, 1};
    int paints = 0;
    void onRender(IRenderBackend& backend) override {
        ++paints;
        backend.drawRect(getWorldBounds(), color);
    }
};

struct NestedPainter : Widget {
    Widget* nested = nullptr;
    void onRender(IRenderBackend& backend) override {
        backend.drawRect(getWorldBounds(), FVector4(0, 0, 0, 1));
        backend.pushClip(getWorldBounds());
        if (nested) nested->render(backend);
        backend.popClip();
        backend.drawRect(getWorldBounds(), FVector4(0, 0, 1, 1));
    }
    void renderChildren(IRenderBackend&) override {}
};

bool rejected(FrameBackend& backend, const UIFrameSnapshot::Paint& paint) {
    try { (void)UIFrameSnapshot::capture(backend, paint); }
    catch (const std::logic_error&) { return true; }
    return false;
}

} // namespace

TEST_CASE(FrameCapture_DoesNotSubmitAndOwnsTextStyleAndScale) {
    FrameBackend producer;
    std::wstring text = L"frame";
    IRenderBackend::TextStyle style;
    style.fontFamily = L"owned family";
    style.language = "en";
    auto frame = UIFrameSnapshot::capture(producer, [&](IRenderBackend& b) {
        b.beginFrame(); b.setUiScale(1.5f); b.beginCanvas(FRectangle(0, 0, 900, 600));
        b.drawText(FRectangle(2, 3, 100, 40), text, 14, style);
        b.endCanvas(); b.endFrame();
    });
    text = L"changed"; style.fontFamily = L"changed";
    CHECK(producer.trace.empty());
    CHECK(producer.getDrawCalls().empty());
    CHECK(frame.size() == 6u);
    FrameBackend consumer;
    frame.replay(consumer);
    CHECK(consumer.trace == std::vector<std::string>({"begin", "scale", "canvas", "endCanvas", "end"}));
    CHECK(consumer.getUiScale() == 1.5f);
    CHECK(consumer.canvas.maxX == 900.0f);
    CHECK(consumer.getDrawCalls().size() == 1u);
    CHECK(consumer.getDrawCalls()[0].text == L"frame");
    CHECK(consumer.getDrawCalls()[0].textStyle.fontFamily == L"owned family");
}

TEST_CASE(FrameCapture_FlattensNestedWidgetsAndReplaysAfterDestructionOnWorker) {
    FrameBackend producer;
    UIFrameSnapshot frame;
    {
        NestedPainter parent;
        Painter child;
        parent.setSize(FVector2(100, 100));
        child.setPosition(FVector2(4, 5));
        child.setOpacity(0.5f);
        parent.addChildExternal(&child);
        parent.nested = &child;
        // Prime the old retained cache, including its live-child closure.
        parent.render(producer);
        producer.clear(); producer.draws = 0;
        frame = UIFrameSnapshot::capture(producer, [&](IRenderBackend& b) { parent.render(b); });
        child.color = FVector4(0, 1, 0, 1);
        CHECK(child.paints == 2);
        CHECK(producer.draws == 0);
    }
    FrameBackend consumer;
    std::exception_ptr failure;
    const auto owner = std::this_thread::get_id();
    std::thread::id replayThread;
    std::thread worker([frame, &consumer, &failure, &replayThread] {
        replayThread = std::this_thread::get_id();
        try { frame.replay(consumer); } catch (...) { failure = std::current_exception(); }
    });
    worker.join();
    CHECK(failure == nullptr);
    CHECK(replayThread != owner);
    CHECK(consumer.getDrawCalls().size() == 3u);
    CHECK(consumer.getDrawCalls()[1].color.x == 1.0f);
    CHECK(consumer.getDrawCalls()[1].color.w == 0.5f);
    CHECK(consumer.getDrawCalls()[1].bounds.minX == 4.0f);
    CHECK(consumer.isClipStackBalanced());
}

TEST_CASE(FrameCapture_OwnsPathRecipesAndPolygonPoints) {
    FrameBackend producer;
    std::array<FVector2, 3> points{FVector2(0, 0), FVector2(20, 0), FVector2(0, 20)};
    auto frame = UIFrameSnapshot::capture(producer, [&](IRenderBackend& b) {
        const auto p = b.createPath();
        b.addPathPolygon(p, points.data(), 3);
        b.setPathFillColor(p, FVector4(1, 0, 0, 1));
        b.drawPath(p);
        b.setPathFillColor(p, FVector4(0, 1, 0, 1));
        b.drawPath(p);
        b.pushPathClip(p); b.popClip();
        b.releasePath(p);
    });
    points.fill(FVector2(900, 900));
    CHECK(producer.pathsCreated == 0);
    CHECK(producer.pathsReleased == 0);
    FrameBackend consumer;
    frame.replay(consumer);
    CHECK(consumer.pathsCreated == 3);
    CHECK(consumer.pathsReleased == 3);
    CHECK(consumer.getDrawCalls().size() == 2u);
    CHECK(consumer.getDrawCalls()[0].color.x == 1.0f);
    CHECK(consumer.getDrawCalls()[1].color.y == 1.0f);
    CHECK(consumer.getDrawCalls()[0].bounds.maxX == 20.0f);
    CHECK(consumer.isClipStackBalanced());
}

TEST_CASE(FrameCapture_RejectsResourceOperationsBeforeForwarding) {
    FrameBackend producer;
    const std::vector<UIFrameSnapshot::Paint> operations{
        [](IRenderBackend& b) { b.createRenderTarget(8, 8); },
        [](IRenderBackend& b) { b.bindRenderTarget({1}); },
        [](IRenderBackend& b) { b.releaseParticleSystem({1}); },
        [](IRenderBackend& b) { b.releaseFont({1}); },
        [](IRenderBackend& b) { b.setLayerCacheBudgetBytes(64); },
        [](IRenderBackend& b) { b.releaseAnimation({1}); },
        [](IRenderBackend& b) { b.compositeLayer({1}, FRectangle(0, 0, 8, 8)); },
        [](IRenderBackend& b) { b.getAnimationValue({1}); },
        [](IRenderBackend& b) { b.getFontHandle(L"family", 14); }
    };
    size_t rejectedCount = 0;
    for (const auto& operation : operations) if (rejected(producer, operation)) ++rejectedCount;
    CHECK(rejectedCount == operations.size());
    CHECK(producer.mutations == 0);
    CHECK(producer.getDrawCalls().empty());
}

TEST_CASE(FrameCapture_RejectsAllBorrowedTextureDrawingForms) {
    FrameBackend producer;
    void* handle = &producer;
    const FRectangle bounds(0, 0, 8, 8);
    const std::vector<UIFrameSnapshot::Paint> operations{
        [=](IRenderBackend& b) { b.drawRect(bounds, handle, bounds); },
        [=](IRenderBackend& b) { b.drawNinePatch(bounds, handle, bounds, FVector4(1, 1, 1, 1)); },
        [=](IRenderBackend& b) { b.drawWithAlpha(bounds, handle, 0.5f); },
        [=](IRenderBackend& b) { b.drawSprite(bounds, handle, L"sprite"); },
        [=](IRenderBackend& b) { b.addTexturedQuad(bounds, handle, bounds); }
    };
    size_t rejectedCount = 0;
    for (const auto& operation : operations) if (rejected(producer, operation)) ++rejectedCount;
    CHECK(rejectedCount == operations.size());
    CHECK(producer.getDrawCalls().empty());
}

TEST_CASE(FrameCapture_CaughtUnsupportedOperationStillPreventsPublication) {
    FrameBackend producer;
    CHECK(rejected(producer, [](IRenderBackend& b) {
        b.drawRect(FRectangle(0, 0, 4, 4), FVector4(1, 1, 1, 1));
        try { b.createRenderTarget(8, 8); } catch (const std::logic_error&) {}
        b.drawRect(FRectangle(0, 0, 4, 4), FVector4(1, 1, 1, 1));
    }));
    CHECK(producer.draws == 0);
    auto valid = UIFrameSnapshot::capture(producer, [](IRenderBackend& b) {
        b.drawRect(FRectangle(0, 0, 4, 4), FVector4(1, 1, 1, 1));
    });
    CHECK(valid.size() == 1u);
}

TEST_CASE(FrameCapture_DoesNotConsumeDisplayListInvalidation) {
    FrameBackend producer;
    Painter painter;
    painter.render(producer);
    painter.color = FVector4(0, 1, 0, 1); painter.markDirty();
    auto frame = UIFrameSnapshot::capture(producer, [&](IRenderBackend& b) { painter.render(b); });
    CHECK(painter.isDirtyThis());
    producer.beginFrame(); painter.render(producer);
    CHECK(painter.paints == 3);
    CHECK(producer.getDrawCalls()[0].color.y == 1.0f);
    FrameBackend consumer;
    frame.replay(consumer);
    CHECK(consumer.getDrawCalls()[0].color.y == 1.0f);
}

TEST_CASE(FrameCapture_BypassesPixelLayersWithoutReleasingThem) {
    FrameBackend producer;
    Painter painter;
    painter.setLayerCachePolicy(LayerCachePolicy::Always);
    painter.render(producer);
    const auto before = producer.getLayerCacheStats();
    CHECK(painter.hasActiveLayerCache());
    painter.color = FVector4(0, 1, 0, 1); painter.markDirty();
    auto frame = UIFrameSnapshot::capture(producer, [&](IRenderBackend& b) { painter.render(b); });
    const auto after = producer.getLayerCacheStats();
    CHECK(after.layerCreates == before.layerCreates);
    CHECK(after.layerReleases == before.layerReleases);
    CHECK(after.fullPaints == before.fullPaints);
    CHECK(painter.isDirtyThis());
    producer.beginFrame(); painter.render(producer);
    CHECK(producer.getLayerCacheStats().fullPaints == before.fullPaints + 1u);
    FrameBackend consumer; frame.replay(consumer);
    CHECK(consumer.getDrawCalls()[0].color.y == 1.0f);
    painter.setLayerCachePolicy(LayerCachePolicy::Disabled);
}

TEST_CASE(FrameCapture_UIManagerCapturesScaleAndSurvivesShutdown) {
    FrameBackend producer;
    UIFrameSnapshot frame;
    {
        UIManager manager;
        manager.initialize(&producer);
        manager.setClientSize(800, 600); manager.setDpiScale(2);
        CHECK(manager.loadFromString(R"({"type":"Panel","id":"root","children":[{"type":"TextLabel","text":"Snapshot"}]})"));
        manager.layout();
        producer.trace.clear(); producer.clear();
        manager.setRootLayerCachingEnabled(true);
        frame = manager.captureFrame(producer);
        CHECK(producer.trace.empty());
        CHECK(producer.getDrawCalls().empty());
        CHECK(producer.getLayerCacheStats().layerCreates == 0u);
        CHECK(manager.isRootLayerCachingEnabled());
        manager.shutdown();
    }
    FrameBackend consumer;
    frame.replay(consumer);
    CHECK(consumer.getUiScale() == 2.0f);
    CHECK(consumer.canvas.maxX == 800.0f);
    CHECK(consumer.canvas.maxY == 600.0f);
    CHECK(!consumer.getDrawCalls().empty());
    CHECK(consumer.trace.front() == "begin");
    CHECK(consumer.trace.back() == "end");
}

TEST_CASE(FrameCapture_IndependentSnapshotsAndCopiesKeepTheirOwnCommands) {
    FrameBackend producer;
    auto first = UIFrameSnapshot::capture(producer, [](IRenderBackend& b) {
        b.drawText(FRectangle(0, 0, 50, 20), L"first", 12, FVector4(1, 1, 1, 1));
    });
    auto copy = first;
    first = UIFrameSnapshot::capture(producer, [](IRenderBackend& b) {
        b.drawText(FRectangle(0, 0, 50, 20), L"second", 12, FVector4(1, 1, 1, 1));
    });
    FrameBackend consumer;
    copy.replay(consumer); first.replay(consumer);
    CHECK(consumer.getDrawCalls().size() == 2u);
    CHECK(consumer.getDrawCalls()[0].text == L"first");
    CHECK(consumer.getDrawCalls()[1].text == L"second");
    UIFrameSnapshot empty; empty.replay(consumer);
    CHECK(empty.empty());
    CHECK(empty.size() == 0u);
}

TEST_CASE(FrameCapture_ColoredBatchFallbackAlwaysReplaysRequiredPrimitive) {
    FrameBackend producer;
    auto frame = UIFrameSnapshot::capture(producer, [](IRenderBackend& b) {
        b.addColoredQuad(FRectangle(0, 0, 5, 5), FVector4(1, 1, 1, 1));
    });
    FrameBackend consumer;
    frame.replay(consumer);
    CHECK(consumer.getDrawCalls().size() == 1u);
    CHECK(producer.draws == 0);
}

TEST_CASE(FrameCapture_CompositeKeepsSceneDispatchBetweenPopulateAndFlush) {
    FrameBackend producer;
    auto frame = UIFrameSnapshot::captureComposite(producer, [](IRenderBackend& b) {
        b.beginFrame(); b.beginCanvas(FRectangle(0, 0, 5, 5));
        b.drawRect(FRectangle(0, 0, 5, 5), FVector4(1, 1, 1, 1));
    }, [](IRenderBackend& b) { b.endCanvas(); b.endFrame(); });
    FrameBackend consumer;
    frame.replayPopulate(consumer);
    CHECK(consumer.trace == std::vector<std::string>({"begin", "canvas"}));
    CHECK(consumer.getDrawCalls().size() == 1u);
    consumer.trace.push_back("scenePass");
    frame.replayFlush(consumer);
    CHECK(consumer.trace == std::vector<std::string>({"begin", "canvas", "scenePass", "endCanvas", "end"}));
    CHECK(producer.trace.empty());
}

TEST_CASE(FrameCapture_ManagerBackendLookupIsRecordedAndRestoredAfterFailure) {
    struct BackendLookupPainter : Widget {
        bool fail = false;
        void onRender(IRenderBackend&) override {
            auto* backend = UIManager::tryGet()->backend();
            backend->drawRect(getWorldBounds(), FVector4(1, 0, 0, 1));
            if (fail) backend->createRenderTarget(8, 8);
        }
    } painter;
    FrameBackend producer;
    UIManager manager;
    manager.initialize(&producer);
    CHECK(manager.loadFromString(R"({"type":"Panel","id":"root"})"));
    manager.root()->addChildExternal(&painter);
    auto frame = manager.captureFrame(producer);
    CHECK(manager.backend() == &producer);
    CHECK(producer.draws == 0);
    FrameBackend consumer;
    frame.replay(consumer);
    CHECK(consumer.draws > 0);
    painter.fail = true;
    bool failed = false;
    try { (void)manager.captureFrame(producer); } catch (const std::logic_error&) { failed = true; }
    CHECK(failed);
    CHECK(manager.backend() == &producer);
    CHECK(producer.mutations == 0);
    manager.shutdown();
}

TEST_CASE(FrameCapture_SvgIconRecipeSurvivesDocumentAndWidgetDestruction) {
    FrameBackend producer;
    UIFrameSnapshot frame;
    {
        SvgIcon icon;
        auto document = SvgDocument::parse(R"(<svg viewBox="0 0 24 24"><path d="M 3 3 L 21 12 L 3 21 Z" fill="currentColor"/></svg>)");
        CHECK(document != nullptr);
        icon.setDocument(document); icon.setSize(FVector2(24, 24));
        icon.setColor(FVector4(0, 1, 0, 1));
        frame = UIFrameSnapshot::capture(producer, [&](IRenderBackend& b) { icon.render(b); });
    }
    CHECK(producer.pathsCreated == 0);
    FrameBackend consumer;
    frame.replay(consumer);
    CHECK(consumer.getDrawCalls().size() == 1u);
    CHECK(consumer.getDrawCalls()[0].type == MockRenderer::DrawCall::Path);
    CHECK(consumer.getDrawCalls()[0].color.y == 1.0f);
    CHECK(consumer.pathsCreated == consumer.pathsReleased);
}

TEST_CASE(FrameCapture_OverlayIsPaintedAfterMainTreeAndSurvivesShutdown) {
    FrameBackend producer;
    UIFrameSnapshot frame;
    {
        UIManager manager; manager.initialize(&producer);
        CHECK(manager.loadFromString(R"({"type":"Panel","id":"root"})"));
        auto* rootPaint = new Painter();
        auto* overlayPaint = new Painter(); overlayPaint->color = FVector4(0, 1, 0, 1);
        manager.root()->addChild(rootPaint);
        manager.getOverlayRoot()->addChild(overlayPaint);
        frame = manager.captureFrame(producer);
        manager.shutdown();
    }
    FrameBackend consumer; frame.replay(consumer);
    const auto& calls = consumer.getDrawCalls();
    CHECK(calls.size() >= 2u);
    CHECK(calls[calls.size() - 2u].color.x == 1.0f);
    CHECK(calls.back().color.y == 1.0f);
}

TEST_CASE(FrameCapture_ReplayReleasesTemporaryPathIfBackendDrawThrows) {
    FrameBackend producer;
    auto frame = UIFrameSnapshot::capture(producer, [](IRenderBackend& b) {
        auto path = b.createPath(); b.addPathRect(path, FRectangle(0, 0, 8, 8));
        b.drawPath(path); b.releasePath(path);
    });
    struct FailingBackend : FrameBackend {
        void drawPath(PathHandle, PathFillMode) override { throw std::runtime_error("draw failed"); }
    } consumer;
    bool failed = false;
    try { frame.replay(consumer); } catch (const std::runtime_error&) { failed = true; }
    CHECK(failed);
    CHECK(consumer.pathsCreated == 1);
    CHECK(consumer.pathsReleased == 1);
}

TEST_SUITE_END
