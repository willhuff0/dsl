#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include <functional>
#include <memory>
#include <utility>
#include <type_traits>

template<class T, class P = void>
struct SettingsRegisterInfo {
    const std::string& categoryKey;
    const std::string& categoryDisplayName = "";
    const std::string& key;
    const std::string& displayName;
    T defaultValue;
    P properties;
    std::function<void(const T&)> callback = [](const T& _){};
};

template<class T>
struct SettingsRegisterInfo<T, void> {
    const std::string& categoryKey;
    const std::string& categoryDisplayName = "";
    const std::string& key;
    const std::string& displayName;
    T defaultValue;
    std::function<void(const T&)> callback = [](const T& _){};
};

class Settings {
public:
    struct Empty {};
    class PropertyBase {
    public:
        virtual ~PropertyBase() = default;

        virtual void Draw() = 0;
    };
    template<class T, class P>
    class Property : public PropertyBase {
    public:
        explicit Property(const SettingsRegisterInfo<T, P>& info) requires !std::is_void_v<P>;
        explicit Property(const SettingsRegisterInfo<T>& info) requires std::is_void_v<P>;

        [[nodiscard]] const T& GetValue() const;

        void Draw() override;

    private:
        std::string _key;
        std::string _displayName;
        T _value;
        [[no_unique_address]]
        std::conditional_t<std::is_void_v<P>, Empty, P> _properties{};
        std::function<void(const T&)> _callback;
    };
    struct Category {
        std::string key;
        std::string displayName;
        std::vector<std::unique_ptr<PropertyBase>> properties;
    };

    [[nodiscard]] const std::vector<Category>& GetCategories() const;

    void RegisterCategory(const std::string& key, const std::string& displayName);

    template<class T, class P = void>
    const T& RegisterSetting(const SettingsRegisterInfo<T, P>& info);

private:
    std::vector<Category> _categories;
    std::unordered_map<std::string, size_t> _keyToCategoryIndex;
};

inline const std::vector<Settings::Category>& Settings::GetCategories() const {
    return _categories;
}

inline void Settings::RegisterCategory(const std::string& key, const std::string& displayName) {
    auto iter = _keyToCategoryIndex.find(key);
    if (iter != _keyToCategoryIndex.end()) return;

    _keyToCategoryIndex[key] = _categories.size();
    _categories.emplace_back(Category {
        .key = key,
        .displayName = displayName,
        .properties = {},
    });
}

template<class T, class P>
const T& Settings::RegisterSetting(const SettingsRegisterInfo<T, P>& info) {
    std::unique_ptr<Property<T, P>> newProperty = std::make_unique<Property<T, P>>(info);
    const T& value = newProperty->GetValue();

    auto iter = _keyToCategoryIndex.find(info.categoryKey);
    if (iter == _keyToCategoryIndex.end()) {
        _keyToCategoryIndex[info.categoryKey] = _categories.size();
        auto& category = _categories.emplace_back(Category {
            .key = info.categoryKey,
            .displayName = info.categoryDisplayName,
            .properties = std::vector<std::unique_ptr<PropertyBase>>(),
        });
        category.properties.emplace_back(std::move(newProperty));
    } else {
        _categories[iter->second].properties.emplace_back(std::move(newProperty));
    }

    info.callback(value);
    return value;
}

template<class T, class P>
Settings::Property<T, P>::Property(const SettingsRegisterInfo<T, P>& info) requires !std::is_void_v<P>
    : _key(std::move(info.key)),
      _displayName(std::move(info.displayName)),
      _value(info.defaultValue),
      _properties(info.properties),
      _callback(std::move(info.callback)) { }

template<class T, class P>
Settings::Property<T, P>::Property(const SettingsRegisterInfo<T>& info) requires std::is_void_v<P>
    : _key(std::move(info.key)),
      _displayName(std::move(info.displayName)),
      _value(info.defaultValue),
      _callback(std::move(info.callback)) { }

template<class T, class P>
const T& Settings::Property<T, P>::GetValue() const {
    return _value;
}
