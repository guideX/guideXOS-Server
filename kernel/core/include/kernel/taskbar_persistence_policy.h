#pragma once

namespace kernel {
namespace taskbar_persistence {

enum class Store : unsigned char {
    Unavailable = 0,
    WritableRoot = 1,
    AppData = 2,
};

inline Store select_store(bool appDataWritable, bool rootWritable)
{
    if (appDataWritable) return Store::AppData;
    if (rootWritable) return Store::WritableRoot;
    return Store::Unavailable;
}

inline const char* display_options_path(Store store)
{
    switch (store) {
        case Store::AppData: return "/AppData/desktop.cfg";
        case Store::WritableRoot: return "/desktop.cfg";
        case Store::Unavailable:
        default: return nullptr;
    }
}

inline const char* display_options_temp_path(Store store)
{
    switch (store) {
        case Store::AppData: return "/AppData/desktop.tmp";
        case Store::WritableRoot: return "/desktop.tmp";
        case Store::Unavailable:
        default: return nullptr;
    }
}

inline const char* display_options_backup_path(Store store)
{
    switch (store) {
        case Store::AppData: return "/AppData/desktop.bak";
        case Store::WritableRoot: return "/desktop.bak";
        case Store::Unavailable:
        default: return nullptr;
    }
}

inline const char* legacy_display_options_path(Store store)
{
    switch (store) {
        case Store::AppData: return "/AppData/display-options.cfg";
        case Store::WritableRoot: return "/display-options.cfg";
        case Store::Unavailable:
        default: return nullptr;
    }
}

inline const char* taskbar_pins_path(Store store)
{
    switch (store) {
        case Store::AppData: return "/AppData/taskbar.pin";
        case Store::WritableRoot: return "/taskbar.pin";
        case Store::Unavailable:
        default: return nullptr;
    }
}

} // namespace taskbar_persistence
} // namespace kernel
