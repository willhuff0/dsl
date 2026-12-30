#pragma once

#include "Settings.hpp"
#include "SettingsProperties.hpp"

#include <glm/glm.hpp>

template<>
void Settings::Property<bool, void>::Draw();

template<>
void Settings::Property<int, EnumSettingsProperties>::Draw();

template<>
void Settings::Property<int, void>::Draw();

template<>
void Settings::Property<int, IntSettingsProperties<int>>::Draw();

template<>
void Settings::Property<float, void>::Draw();

template<>
void Settings::Property<float, ScalarSettingsProperties<float>>::Draw();

template<>
void Settings::Property<glm::vec2, void>::Draw();

template<>
void Settings::Property<glm::vec3, void>::Draw();
