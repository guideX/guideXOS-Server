#ifndef KERNEL_DESKTOP_STORAGE_PATHS_H
#define KERNEL_DESKTOP_STORAGE_PATHS_H

namespace kernel {
namespace desktop {

// Desktop preferences and taskbar pins belong to the writable user-data
// namespace. Keep these paths shared by the runtime and hosted persistence
// contract tests so neither can silently drift back to the immutable root.
static const char kDisplayOptionsStorePath[] = "/AppData/desktop.cfg";
static const char kDisplayOptionsTemporaryPath[] = "/AppData/desktop.tmp";
static const char kDisplayOptionsBackupPath[] = "/AppData/desktop.bak";
static const char kDisplayOptionsLegacyPrimaryPath[] = "/desktop.cfg";
static const char kDisplayOptionsLegacyBackupPath[] = "/desktop.bak";
static const char kDisplayOptionsLegacyStorePath[] = "/display-options.cfg";

static const char kTaskbarPinStorePath[] = "/AppData/taskbar.pin";
static const char kTaskbarPinLegacyStorePath[] = "/taskbar.pin";
static const char kTaskbarPinPreviousLegacyStorePath[] = "/desktop.taskbar.pins";

} // namespace desktop
} // namespace kernel

#endif // KERNEL_DESKTOP_STORAGE_PATHS_H
