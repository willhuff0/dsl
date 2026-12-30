#include <settings/SettingsGui.hpp>

#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>

template<>
void Settings::Property<bool, void>::Draw() {
    if (ImGui::Checkbox(_displayName.c_str(), &_value)) {
        _callback(_value);
    }
    ImGui::SetItemTooltip(_key.c_str());
}

template<>
void Settings::Property<int, EnumSettingsProperties>::Draw() {
    if (ImGui::Combo(
        _displayName.c_str(),
        &_value,
        _properties.enumeratorDisplayNames.data(),
        static_cast<int>(_properties.enumeratorDisplayNames.size())
    )) {
        _callback(_value);
    }
    ImGui::SetItemTooltip(_key.c_str());
}

template<>
void Settings::Property<int, void>::Draw() {
    if (ImGui::InputInt(_displayName.c_str(), &_value)) {
        _callback(_value);
    }
    ImGui::SetItemTooltip(_key.c_str());
}

template<>
void Settings::Property<int, IntSettingsProperties<int>>::Draw() {
    if (ImGui::SliderInt(
        _displayName.c_str(),
        &_value,
        _properties.minValue,
        _properties.maxValue
    )) {
        _callback(_value);
    }
    ImGui::SetItemTooltip(_key.c_str());
}

template<>
void Settings::Property<float, void>::Draw() {
    if (ImGui::InputFloat(_displayName.c_str(), &_value)) {
        _callback(_value);
    }
    ImGui::SetItemTooltip(_key.c_str());
}

template<>
void Settings::Property<float, ScalarSettingsProperties<float>>::Draw() {
    if (ImGui::SliderFloat(
        _displayName.c_str(),
        &_value,
        _properties.minValue,
        _properties.maxValue
    )) {
        _callback(_value);
    }
    ImGui::SetItemTooltip(_key.c_str());
}

template<>
void Settings::Property<glm::vec2, void>::Draw() {
    if (ImGui::InputFloat2(_displayName.c_str(), glm::value_ptr(_value))) {
        _callback(_value);
    }
    ImGui::SetItemTooltip(_key.c_str());
}

template<>
void Settings::Property<glm::vec3, void>::Draw() {
    if (ImGui::InputFloat3(_displayName.c_str(), glm::value_ptr(_value))) {
        _callback(_value);
    }
    ImGui::SetItemTooltip(_key.c_str());
}
