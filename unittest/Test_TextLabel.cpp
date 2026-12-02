#include "AYTest.h"
#include "AYUI/Button.h"
#include "AYUI/TextLabel.h"
#include "AYUI/MockRenderer.h"
#include <iostream>

using namespace ayt::ui;
using namespace ayt::math;

TEST_SUITE(AYUI_TextLabel)

TEST_CASE(textlabel_initial_state) {
    TextLabel label;
    CHECK(label.getText() == L"");
    CHECK(label.getFontSize() == 14);  // default font size
    CHECK(label.getWordWrap() == false);
}

TEST_CASE(textlabel_set_text) {
    TextLabel label;
    label.setText(L"Hello World");
    CHECK(label.getText() == L"Hello World");
}

TEST_CASE(textlabel_font_size) {
    TextLabel label;
    label.setFontSize(24);
    CHECK(label.getFontSize() == 24);
}

TEST_CASE(textlabel_text_color) {
    TextLabel label;
    FVector4 color(1.0f, 0.0f, 0.0f, 1.0f);
    label.setTextColor(color);
    CHECK(label.getTextColor().x == 1.0f);
    CHECK(label.getTextColor().y == 0.0f);
}

TEST_CASE(textlabel_alignment) {
    TextLabel label;
    label.setHorizontalAlignment(TextLabel::HAlignment::Center);
    label.setVerticalAlignment(TextLabel::VAlignment::Center);
    CHECK(label.getWordWrap() == false);

    label.setWordWrap(true);
    CHECK(label.getWordWrap() == true);

    label.setWrapWidth(200.0f);
}

TEST_CASE(textlabel_content_change) {
    TextLabel label;
    label.setText(L"Initial");
    CHECK(label.getText() == L"Initial");

    label.setText(L"Updated");
    CHECK(label.getText() == L"Updated");
}

TEST_CASE(textlabel_applies_font_family_and_wrap_width_to_retained_text) {
    struct TextCapture : MockRenderer {
        std::wstring family;
        bool wrapping = false;
        FRectangle bounds;
        void drawText(const FRectangle& rectangularBounds, const std::wstring& text,
                      int fontSize, const TextStyle& style) override {
            family = style.fontFamily;
            wrapping = style.wrapToBounds;
            bounds = rectangularBounds;
            MockRenderer::drawText(rectangularBounds, text, fontSize, style);
        }
    } renderer;
    TextLabel label;
    label.setPosition({10.0f, 10.0f});
    label.setSize({240.0f, 60.0f});
    label.setText(L"Wrapper");
    label.setFontFamily(L"Consolas");
    label.setWordWrap(true);
    label.setWrapWidth(70.0f);
    label.render(renderer);
    CHECK(renderer.family == L"Consolas");
    CHECK(renderer.wrapping);
    CHECK_FLOAT_EQ(renderer.bounds.maxX - renderer.bounds.minX, 70.0f, 1e-5f);

    label.setHorizontalAlignment(TextLabel::HAlignment::Right);
    renderer.beginFrame();
    label.render(renderer);
    CHECK_FLOAT_EQ(renderer.bounds.maxX, 250.0f, 1e-5f);
    CHECK_FLOAT_EQ(renderer.bounds.minX, 180.0f, 1e-5f);
}

TEST_CASE(textlabel_no_button_inheritance) {
    // R-3 (2026-07-17): proves B1 is fixed at runtime. Pre-R-3 a TextLabel
    // would dynamic_cast<Button*> to non-null because it extended Button.
    TextLabel label;
    CHECK(dynamic_cast<Button*>(&label) == nullptr);
    CHECK(dynamic_cast<InteractiveWidget*>(&label) == nullptr);
    CHECK(dynamic_cast<LeafWidget*>(&label) != nullptr);
}

TEST_SUITE_END
