#pragma once

#include "AYUI/ColorPicker.h"
#include "AYUI/Box.h"
#include "AYUI/ScrollBar.h"
#include "AYUI/SplitterHandle.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace ayt::ui::widgetFields {

inline void addHBoxChild(HBox& box, Widget& child, const nlohmann::json& childJson) {
    if (auto* splitter = dynamic_cast<SplitterHandle*>(&child)) {
        splitter->setOrientation(SplitterHandle::Orientation::Horizontal);
        box.addWidget(splitter, SplitterHandle::kDefaultWidth);
        return;
    }
    float width = 0.0f;
    if (const auto size = childJson.find("size"); size != childJson.end() && size->is_object()) {
        width = size->value("w", 0.0f);
    }
    BoxSlotLimits limits;
    if (const auto slot = childJson.find("slot"); slot != childJson.end() && slot->is_object()) {
        width = slot->value("width", width);
        limits.minWidth = slot->value("minWidth", 0.0f);
        limits.maxWidth = slot->value("maxWidth", 0.0f);
        limits.minWidthPercent = slot->value("minWidthPercent", 0.0f);
        limits.maxWidthPercent = slot->value("maxWidthPercent", 0.0f);
    }
    box.addWidget(&child, width, limits);
}

inline void writeHBoxSlot(const HBox& box, Widget* child, nlohmann::json& childJson) {
    const int slot = box.slotIndexOf(child);
    if (slot < 0 || box.isSplitterSlot(slot)) return;
    auto& out = childJson["slot"];
    out["width"] = box.slotSize(slot);
    const auto limits = box.slotLimits(slot);
    if (limits.minWidth != 0.0f) out["minWidth"] = limits.minWidth;
    if (limits.maxWidth != 0.0f) out["maxWidth"] = limits.maxWidth;
    if (limits.minWidthPercent != 0.0f) out["minWidthPercent"] = limits.minWidthPercent;
    if (limits.maxWidthPercent != 0.0f) out["maxWidthPercent"] = limits.maxWidthPercent;
}

inline void readAccessibilityRole(const nlohmann::json& value, Widget& widget) {
    const auto roleName = value.find("accessibilityRole");
    AccessibilityRole role;
    if (roleName != value.end() && roleName->is_string()
        && accessibilityRoleFromName(roleName->get<std::string>(), role)) {
        widget.setAccessibilityRole(role);
    }
}

inline void readStyleOverrides(const nlohmann::json& value, Widget& widget) {
    const auto overrides = value.find("styleOverrides");
    if (overrides == value.end()) return;
    if (overrides->is_array()) {
        widget.clearStyleTokenOverrides();
    } else if (overrides->is_object()) {
        for (auto it = overrides->begin(); it != overrides->end(); ++it) {
            const auto& channels = it.value();
            if (channels.is_array() && channels.size() == 4u
                && std::all_of(channels.begin(), channels.end(),
                    [](const auto& channel) { return channel.is_number(); })) {
                widget.setStyleTokenOverride(it.key(), {
                    channels[0].get<float>(), channels[1].get<float>(),
                    channels[2].get<float>(), channels[3].get<float>()});
            }
        }
    }
}

template<class WidgetType>
void readValueRange(const nlohmann::json& value, WidgetType& widget) {
    const auto minimum = value.find("min");
    const auto maximum = value.find("max");
    if (minimum != value.end() && maximum != value.end()) {
        widget.setValueRange(minimum->get<float>(), maximum->get<float>());
    } else if (minimum != value.end()) {
        widget.setMin(minimum->get<float>());
    } else if (maximum != value.end()) {
        widget.setMax(maximum->get<float>());
    }
    if (const auto current = value.find("value"); current != value.end()) {
        widget.setValue(current->get<float>());
    }
}

inline void readScrollBar(const nlohmann::json& value, ScrollBar& bar) {
    const auto orientation = value.find("orientation");
    if (orientation == value.end()) return;
    const auto name = orientation->get<std::string>();
    if (name == "horizontal") bar.setOrientation(ScrollBar::Orientation::Horizontal);
    if (name == "vertical") bar.setOrientation(ScrollBar::Orientation::Vertical);
}

inline void readColorPicker(const nlohmann::json& value, ColorPicker& picker,
                            std::wstring (*toWide)(const std::string&)) {
    if (const auto palettes = value.find("paletteBanks");
        palettes != value.end() && palettes->is_array()) {
        std::vector<ColorPaletteBank> banks;
        for (const auto& palette : *palettes) {
            if (!palette.is_object()) continue;
            ColorPaletteBank bank;
            bank.name = toWide(palette.value("name", ""));
            if (bank.name.empty()) continue;
            if (const auto colors = palette.find("colors");
                colors != palette.end() && colors->is_array()) {
                for (const auto& color : *colors) {
                    if (!color.is_array() || color.size() != 4u) continue;
                    bank.colors.push_back({color[0].get<float>(), color[1].get<float>(),
                                           color[2].get<float>(), color[3].get<float>()});
                }
            }
            banks.push_back(std::move(bank));
        }
        if (!banks.empty()) picker.setPaletteBanks(std::move(banks));
    }
    if (const auto active = value.find("activePalette"); active != value.end()) {
        picker.setActivePalette(active->get<std::size_t>());
    }
    if (const auto color = value.find("color");
        color != value.end() && color->is_array() && color->size() == 4u) {
        picker.setColor({(*color)[0].get<float>(), (*color)[1].get<float>(),
                         (*color)[2].get<float>(), (*color)[3].get<float>()}, false);
    }
}

} // namespace ayt::ui::widgetFields
