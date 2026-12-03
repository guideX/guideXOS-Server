#pragma once

#include "desktop_storage_paths.h"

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
        case Store::AppData: return desktop::kDisplayOptionsStorePath;
        case Store::WritableRoot: return desktop::kDisplayOptionsLegacyPrimaryPath;
        case Store::Unavailable:
        default: return nullptr;
    }
}

inline const char* display_options_temp_path(Store store)
{
    switch (store) {
        case Store::AppData: return desktop::kDisplayOptionsTemporaryPath;
        case Store::WritableRoot: return "/desktop.tmp";
        case Store::Unavailable:
        default: return nullptr;
    }
}

inline const char* display_options_backup_path(Store store)
{
    switch (store) {
        case Store::AppData: return desktop::kDisplayOptionsBackupPath;
        case Store::WritableRoot: return desktop::kDisplayOptionsLegacyBackupPath;
        case Store::Unavailable:
        default: return nullptr;
    }
}

inline const char* legacy_display_options_path(Store store)
{
    switch (store) {
        case Store::AppData: return "/AppData/display-options.cfg";
        case Store::WritableRoot: return desktop::kDisplayOptionsLegacyStorePath;
        case Store::Unavailable:
        default: return nullptr;
    }
}

inline const char* taskbar_pins_path(Store store)
{
    switch (store) {
        case Store::AppData: return desktop::kTaskbarPinStorePath;
        case Store::WritableRoot: return desktop::kTaskbarPinLegacyStorePath;
        case Store::Unavailable:
        default: return nullptr;
    }
}

} // namespace taskbar_persistence
} // namespace kernel
