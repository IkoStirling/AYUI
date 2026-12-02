#pragma once

#include "AYUI/ColorPicker.h"
#include "AYUI/ScrollBar.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace ayt::ui::widgetFields {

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
