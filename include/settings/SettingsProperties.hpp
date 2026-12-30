#pragma once

#include <concepts>

template<std::integral T>
struct IntSettingsProperties {
    T minValue = 0;
    T maxValue = 100;
};

template<std::floating_point T>
struct ScalarSettingsProperties {
    T minValue = 0.0;
    T maxValue = 1.0;
};

struct EnumSettingsProperties {
    std::vector<const char*> enumeratorDisplayNames;
};
