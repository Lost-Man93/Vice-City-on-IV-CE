/* ASI Settings stand-in (VCCore build). The user, 2026-12-02: merged plugins keep "whatever the settings are right
 * now" built in, with no settings file or menu. With no settings description, every rain setting keeps the value
 * vcrain.cpp gives it before start-up (xrd.h SettingInt/SettingFloat/SettingBool fall back to the current value), no
 * .cfg is read, written or watched, and no AsiSettings_GetApi export exists for other plugins' menus to find. */
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>
namespace asi_settings {
struct Setting { std::string id; };
struct Description {
    std::vector<Setting> settings;
    const Setting *Find(std::string_view) const { return nullptr; }
};
class Plugin {
    Description description;
public:
    bool Load() { return false; }
    bool Loaded() const { return false; }
    const Description &GetDescription() const { return description; }
    int Int(std::string_view) const { return 0; }
    float Float(std::string_view) const { return 0.0f; }
    bool Bool(std::string_view) const { return false; }
    std::wstring CfgPath() const { return L"VCCore.rain"; }
    void OnChange(std::string_view, std::function<void()>) {}
    void WatchFile() {}
};
}
#define ASI_SETTINGS_EXPORT(...)
