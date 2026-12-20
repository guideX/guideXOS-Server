#include "compositor.h"
#include "compositor_pointer_buttons.h"
#include "compositor_resize_notification.h"
#include "allocator.h"
#include "built_in_app_metadata.h"
#include "desktop_state.h"
#include "desktop_service.h"
#include "desktop_folder.h"
#include "file_icon_provider.h"
#include "file_explorer.h"
#include "desktop_theme.h"
#include "shutdown_dialog.h"
#include "clock_time_settings.h"
#include "display_options_store.h"
#include "icons.h"
#include "right_click_menu.h"
#include "notification_manager.h"
#include "system_tray.h"
#include "desktop_wallpaper.h"
#include "native_app_process_table.h"
#include "native_elf_executor.h"
#include "bitmap_font.h"
#include "background_store.h"
#include "kernel/core/include/kernel/system_font.h"
#include "window_renderer.h"
#include "special_effects.h"
#include "window_animator.h"
#include "window_bounds_store.h"
#include "focus_indicator.h"
#include "image_renderer.h"
#include "kernel/core/include/kernel/image_adapter.h"
#include "icon_theme_manager.h"
#include "wallpaper_registry.h"
#include "display_model.h"
#include "taskbar_visual_core.h"
#include "kernel/core/include/kernel/startmenubutton_img.h"
#include "kernel/core/include/kernel/start_logo_layers.h"
#include <sstream>
#include <array>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <cstdlib>
#include <iomanip>
#include <cstdint>
#include <utility>
#include <thread>
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#endif

namespace gxos {
    namespace gui {
        using namespace gxos;
        static const char* kGuiChanIn = "gui.input";
        static const char* kGuiSyncChanIn = "gui.sync";
        static const char* kGuiChanOut = "gui.output";
        static TaskbarSizeMode g_taskbarSizeMode = TaskbarSizeMode::Standard;
        static TaskbarPresentation g_taskbarPresentation = TaskbarPresentation::IconsAndLabels;
        static bool g_taskbarAutoHide = false;
        static bool g_taskbarShowPreviews = true;
        static bool g_taskbarShowActivity = true;
        static TaskbarAutoHideController g_taskbarAutoHideController{};
        static int g_taskbarPointerX = 0;
        static int g_taskbarPointerY = 0;
        static bool g_taskbarPointerKnown = false;
        static bool g_taskbarSettingsVisible = false;
        static TaskbarRect g_taskbarSettingsRect{};
        static constexpr int kTaskbarSettingsHeaderHeight = 28;
        static constexpr int kTaskbarSettingsRowHeight = 24;
        static constexpr int kTaskbarSettingsRowCount = 6;
        static uint64_t nowMs();
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static constexpr UINT_PTR kHostedTaskbarVisibilityTimerId = 0x47585033u;
        static constexpr UINT kHostedTaskbarVisibilityIntervalMs = 100u;
#endif
        static std::unordered_map<std::string, ImageBitmap> g_uiImageCache;
        static TaskbarActivityStore g_taskbarActivityStore;
        static std::mutex g_taskbarActivityLock;
        static std::string g_taskbarPreviewAppId;
        static uint64_t g_taskbarPreviewWindowId = 0;
        static uint64_t g_taskbarPreviewHoverTicks = 0;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        // TASKBAR-VISUAL1: Start logo hover spin and taskbar pointer feedback.
        // The spin timer exists only while a rotation runs.
        static constexpr UINT_PTR kHostedStartLogoTimerId = 0x47585034u;
        static gxos::gui::StartLogoSpinAnimator g_startLogoSpin;
        static gxos::gui::TaskbarPressTracker g_taskbarPress;
        static uint32_t g_taskbarPointerVisualKey = 0xFFFFFFFFu;
        static HWND g_startButtonPaintHwnd = nullptr;
        static RECT g_startButtonClientRect{};
        // TASKBAR-VISUAL2: taskbar tooltips appear after a consistent hover
        // delay; a one-shot timer repaints when the delay elapses.
        static constexpr UINT_PTR kHostedTooltipTimerId = 0x47585035u;
        static gxos::gui::TaskbarTooltipTimer g_taskbarTooltip;
#endif

        static ImageBitmap loadCachedUiImage(const std::string& path) {
            auto cached = g_uiImageCache.find(path);
            if (cached != g_uiImageCache.end()) return cached->second;
            ImageBitmap image = ImageAdapter::LoadFromFile(path);
            if (image.status == ImageLoadStatus::Ok) g_uiImageCache.emplace(path, image);
            return image;
        }

        static const ImageBitmap& displayedImage(const DrawImageItem& item) {
            if (item.frames.empty()) return item.image;
            const auto now = std::chrono::steady_clock::now().time_since_epoch();
            const auto tick = std::chrono::duration_cast<std::chrono::milliseconds>(now).count() / 100;
            return item.frames[static_cast<size_t>(tick) % item.frames.size()];
        }

        static std::string hostedBoolText(bool value)
        {
            return value ? "true" : "false";
        }

        static std::string hostedDualWindowEnvValue(const char* name)
        {
            const char* value = std::getenv(name);
            return value ? value : "(unset)";
        }

        static void hostedDualWindowTrace(const std::string& message)
        {
            if (!hostedSyntheticDualWindowOutputEnabled()) {
                return;
            }
            Logger::write(LogLevel::Info, std::string("[hosted-dual-window] ") + message);
        }

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static std::string hostedWindowHandleString(HWND hwnd)
        {
            if (!hwnd) {
                return "(null)";
            }
            std::ostringstream oss;
            oss << "0x" << std::hex << std::uppercase << reinterpret_cast<uintptr_t>(hwnd);
            return oss.str();
        }

        static std::string hostedWindowRectString(HWND hwnd)
        {
            if (!hwnd) {
                return "(null)";
            }
            RECT rc{};
            if (!GetWindowRect(hwnd, &rc)) {
                return "(unavailable)";
            }
            std::ostringstream oss;
            oss << rc.left << ',' << rc.top << '-' << rc.right << ',' << rc.bottom;
            return oss.str();
        }

        static std::string hostedWin32ErrorString(DWORD error)
        {
            LPSTR message = nullptr;
            const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER
                | FORMAT_MESSAGE_FROM_SYSTEM
                | FORMAT_MESSAGE_IGNORE_INSERTS;
            const DWORD length = FormatMessageA(
                flags,
                nullptr,
                error,
                MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                reinterpret_cast<LPSTR>(&message),
                0,
                nullptr);
            std::string text;
            if (length != 0 && message) {
                text.assign(message, message + length);
                while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ' || text.back() == '\t')) {
                    text.pop_back();
                }
            }
            if (message) {
                LocalFree(message);
            }
            return text.empty() ? std::string("unknown error") : text;
        }
#endif

        static bool isImageViewerWindow(const WinInfo& winfo) {
            static const std::string kImageViewerTitle = "Image Viewer";
            static const std::string kImageViewerTitlePrefix = "Image Viewer - ";
            return winfo.title == kImageViewerTitle ||
                (winfo.title.size() >= kImageViewerTitlePrefix.size() &&
                 winfo.title.compare(0, kImageViewerTitlePrefix.size(), kImageViewerTitlePrefix) == 0);
        }

        static bool isCalculatorWindow(const WinInfo& winfo) {
            return winfo.title == "Calculator";
        }

        static bool isCalculatorOperatorButton(const Widget& widget) {
            return widget.text == "+" || widget.text == "-" || widget.text == "*" || widget.text == "/";
        }

        static bool isCalculatorFunctionButton(const Widget& widget) {
            return widget.text == "C" || widget.text == "CE";
        }

        static bool isCalculatorEqualsButton(const Widget& widget) {
            return widget.text == "=";
        }

        static uint32_t calculatorClassicWidgetFillColor(const Widget& widget) {
            return widget.pressed ? 0x00285090u : (widget.hover ? 0x00465A78u : 0x005A5A64u);
        }

        static uint32_t calculatorClassicWidgetBorderColor(const Widget&) {
            return 0x00FFFFFFu;
        }

        static uint32_t calculatorClassicWidgetTextColor(const Widget&) {
            return 0x00F0F0F0u;
        }

        static uint32_t calculatorSciFiWidgetFillColor(const DesktopTheme& theme, const Widget& widget) {
            uint32_t base = WindowRenderer::BlendThemeColor(theme.windowBackground, theme.taskbarBackground, 18);
            if (isCalculatorOperatorButton(widget)) {
                base = WindowRenderer::BlendThemeColor(theme.windowBorder, theme.accent, 18);
            } else if (isCalculatorEqualsButton(widget)) {
                base = WindowRenderer::BlendThemeColor(theme.accent, theme.windowBackground, 18);
            } else if (isCalculatorFunctionButton(widget)) {
                base = WindowRenderer::BlendThemeColor(theme.taskbarBackground, theme.windowBorder, 16);
            }

            if (widget.pressed) {
                return WindowRenderer::BlendThemeColor(base, theme.accent, 22);
            }
            if (widget.hover) {
                return WindowRenderer::BlendThemeColor(base, theme.mutedAccent, 14);
            }
            return base;
        }

        static uint32_t calculatorSciFiWidgetBorderColor(const DesktopTheme& theme, const Widget& widget) {
            uint32_t border = WindowRenderer::BlendThemeColor(theme.windowBorder, theme.taskbarBorder, 20);
            if (isCalculatorOperatorButton(widget) || isCalculatorEqualsButton(widget)) {
                border = WindowRenderer::BlendThemeColor(theme.windowBorder, theme.accent, 34);
            } else if (isCalculatorFunctionButton(widget)) {
                border = WindowRenderer::BlendThemeColor(theme.windowBorder, theme.mutedAccent, 30);
            }

            if (widget.pressed) {
                return WindowRenderer::BlendThemeColor(border, theme.accent, 18);
            }
            if (widget.hover) {
                return WindowRenderer::BlendThemeColor(border, theme.titleBarText, 12);
            }
            return border;
        }

        static uint32_t calculatorSciFiWidgetTextColor(const DesktopTheme& theme, const Widget&) {
            return theme.titleBarText;
        }

        static uint32_t imageViewerClassicWidgetFillColor(const Widget& widget) {
            return calculatorClassicWidgetFillColor(widget);
        }

        static uint32_t imageViewerClassicWidgetBorderColor(const Widget& widget) {
            return calculatorClassicWidgetBorderColor(widget);
        }

        static uint32_t imageViewerClassicWidgetTextColor(const Widget& widget) {
            return calculatorClassicWidgetTextColor(widget);
        }

        static uint32_t imageViewerSciFiWidgetFillColor(const DesktopTheme& theme, const Widget& widget) {
            const uint32_t base = WindowRenderer::BlendThemeColor(theme.windowBackground, theme.taskbarBackground, 18);
            const uint32_t hoverFill = WindowRenderer::BlendThemeColor(base, theme.mutedAccent, 12);
            const uint32_t pressedFill = WindowRenderer::BlendThemeColor(base, theme.accent, 18);
            return widget.pressed ? pressedFill : (widget.hover ? hoverFill : base);
        }

        static uint32_t imageViewerSciFiWidgetBorderColor(const DesktopTheme& theme, const Widget& widget) {
            const uint32_t base = WindowRenderer::BlendThemeColor(theme.windowBorder, theme.taskbarBorder, 18);
            const uint32_t hoverBorder = WindowRenderer::BlendThemeColor(base, theme.mutedAccent, 18);
            const uint32_t pressedBorder = WindowRenderer::BlendThemeColor(base, theme.accent, 26);
            return widget.pressed ? pressedBorder : (widget.hover ? hoverBorder : base);
        }

        static uint32_t imageViewerSciFiWidgetTextColor(const DesktopTheme& theme, const Widget&) {
            return theme.titleBarText;
        }

        static uint32_t calculatorWidgetFillColor(const WinInfo& winfo, const Widget& widget, const DesktopTheme& theme) {
            if (!isCalculatorWindow(winfo) || theme.id != DesktopThemeId::SciFi) {
                return calculatorClassicWidgetFillColor(widget);
            }
            return calculatorSciFiWidgetFillColor(theme, widget);
        }

        static uint32_t calculatorWidgetBorderColor(const WinInfo& winfo, const Widget& widget, const DesktopTheme& theme) {
            if (!isCalculatorWindow(winfo) || theme.id != DesktopThemeId::SciFi) {
                return calculatorClassicWidgetBorderColor(widget);
            }
            return calculatorSciFiWidgetBorderColor(theme, widget);
        }

        static uint32_t calculatorWidgetTextColor(const WinInfo& winfo, const Widget& widget, const DesktopTheme& theme) {
            if (!isCalculatorWindow(winfo) || theme.id != DesktopThemeId::SciFi) {
                return calculatorClassicWidgetTextColor(widget);
            }
            return calculatorSciFiWidgetTextColor(theme, widget);
        }

        static bool isNavigatorWindow(const WinInfo& winfo) {
            static const std::string kNavigatorTitle = "guideXOS Navigator";
            static const std::string kNavigatorTitleSuffix = " - guideXOS Navigator";
            return winfo.title == kNavigatorTitle ||
                (winfo.title.size() >= kNavigatorTitleSuffix.size() &&
                 winfo.title.compare(winfo.title.size() - kNavigatorTitleSuffix.size(),
                     kNavigatorTitleSuffix.size(), kNavigatorTitleSuffix) == 0);
        }

        static uint32_t navigatorClassicWidgetFillColor(const Widget& widget) {
            return calculatorClassicWidgetFillColor(widget);
        }

        static uint32_t navigatorClassicWidgetBorderColor(const Widget& widget) {
            return calculatorClassicWidgetBorderColor(widget);
        }

        static uint32_t navigatorClassicWidgetTextColor(const Widget& widget) {
            return calculatorClassicWidgetTextColor(widget);
        }

        static uint32_t navigatorSciFiWidgetFillColor(const DesktopTheme& theme, const Widget& widget) {
            const uint32_t base = WindowRenderer::BlendThemeColor(theme.windowBackground, theme.taskbarBackground, 16);
            const uint32_t hoverFill = WindowRenderer::BlendThemeColor(base, theme.mutedAccent, 14);
            const uint32_t pressedFill = WindowRenderer::BlendThemeColor(base, theme.accent, 22);
            return widget.pressed ? pressedFill : (widget.hover ? hoverFill : base);
        }

        static uint32_t navigatorSciFiWidgetBorderColor(const DesktopTheme& theme, const Widget& widget) {
            const uint32_t base = WindowRenderer::BlendThemeColor(theme.windowBorder, theme.taskbarBorder, 18);
            const uint32_t hoverBorder = WindowRenderer::BlendThemeColor(base, theme.mutedAccent, 24);
            const uint32_t pressedBorder = WindowRenderer::BlendThemeColor(base, theme.accent, 30);
            return widget.pressed ? pressedBorder : (widget.hover ? hoverBorder : base);
        }

        static uint32_t navigatorSciFiWidgetTextColor(const DesktopTheme& theme, const Widget&) {
            return theme.titleBarText;
        }

        static uint32_t widgetFillColor(const WinInfo& winfo, const Widget& widget, const DesktopTheme& theme) {
            if (isImageViewerWindow(winfo)) {
                return theme.id == DesktopThemeId::SciFi
                    ? imageViewerSciFiWidgetFillColor(theme, widget)
                    : imageViewerClassicWidgetFillColor(widget);
            }
            if (isNavigatorWindow(winfo)) {
                return theme.id == DesktopThemeId::SciFi
                    ? navigatorSciFiWidgetFillColor(theme, widget)
                    : navigatorClassicWidgetFillColor(widget);
            }
            return calculatorWidgetFillColor(winfo, widget, theme);
        }

        static uint32_t widgetBorderColor(const WinInfo& winfo, const Widget& widget, const DesktopTheme& theme) {
            if (isImageViewerWindow(winfo)) {
                return theme.id == DesktopThemeId::SciFi
                    ? imageViewerSciFiWidgetBorderColor(theme, widget)
                    : imageViewerClassicWidgetBorderColor(widget);
            }
            if (isNavigatorWindow(winfo)) {
                return theme.id == DesktopThemeId::SciFi
                    ? navigatorSciFiWidgetBorderColor(theme, widget)
                    : navigatorClassicWidgetBorderColor(widget);
            }
            return calculatorWidgetBorderColor(winfo, widget, theme);
        }

        static uint32_t widgetTextColor(const WinInfo& winfo, const Widget& widget, const DesktopTheme& theme) {
            if (isImageViewerWindow(winfo)) {
                return theme.id == DesktopThemeId::SciFi
                    ? imageViewerSciFiWidgetTextColor(theme, widget)
                    : imageViewerClassicWidgetTextColor(widget);
            }
            if (isNavigatorWindow(winfo)) {
                return theme.id == DesktopThemeId::SciFi
                    ? navigatorSciFiWidgetTextColor(theme, widget)
                    : navigatorClassicWidgetTextColor(widget);
            }
            return calculatorWidgetTextColor(winfo, widget, theme);
        }

        enum class TaskbarPosition {
            Bottom,
            Top,
            Left,
            Right
        };

        static TaskbarPosition g_taskbarPosition = TaskbarPosition::Bottom;
        static clocktime::ClockDisplaySettings g_clockDisplaySettings{};
        static std::atomic<int> g_hostedViewportIndex{1};
        static std::mutex g_displayConfigurationMutex;
        static std::atomic<bool> g_displayReconfigurationRequested{false};
        static std::atomic<bool> g_displayReconfigurationInProgress{false};
        static std::atomic<bool> g_presentationPaused{false};
        static std::atomic<bool> g_presentationBusy{false};
        static std::atomic<bool> g_displayConfigurationInjectedFailureOnce{false};
        static bool g_hasVirtioGpuDisplayInventory = false;
        static DetectedDisplayInventory g_virtioGpuDisplayInventory{};
        static ActiveDisplayConfiguration g_activeDisplayConfiguration{};
        static DisplayReconfigurationState g_displayReconfigurationState{};
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static HWND g_hwndSecondary = nullptr;
#endif

        static std::string taskbarPositionName(TaskbarPosition position) {
            switch (position) {
            case TaskbarPosition::Top: return "top";
            case TaskbarPosition::Left: return "left";
            case TaskbarPosition::Right: return "right";
            case TaskbarPosition::Bottom:
            default: return "bottom";
            }
        }

        static TaskbarPosition parseTaskbarPosition(const std::string& value) {
            std::string lower;
            lower.reserve(value.size());
            for (char c : value) lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            if (lower == "top") return TaskbarPosition::Top;
            if (lower == "left") return TaskbarPosition::Left;
            if (lower == "right") return TaskbarPosition::Right;
            return TaskbarPosition::Bottom;
        }

        static int hostedTaskbarThickness(int width, int height) {
            return TaskbarThickness(g_taskbarSizeMode, width, height);
        }

        static clocktime::ClockDisplaySettings clockDisplaySettingsFromConfig(const DesktopConfigData& cfg) {
            clocktime::ClockDisplaySettings settings;
            settings.timeZoneId = cfg.timeZoneId.empty() ? clocktime::kDefaultTimeZoneId : cfg.timeZoneId;
            settings.use24HourTime = cfg.use24HourTime;
            return clocktime::NormalizeClockDisplaySettings(settings);
        }

        static int hostedDisplayViewportIndexValue()
        {
            const int index = g_hostedViewportIndex.load(std::memory_order_relaxed);
            return index <= 1 ? 1 : 2;
        }

        static const char* hostedPresentationModeName(const DisplayVirtualDesktop& desktop)
        {
            if (!hostedSyntheticDualMonitorEnabled() || desktop.activeMonitorCount() <= 1) {
                return "normal-single-output";
            }
            if (desktop.mode == DisplayModeKind::Mirror) {
                return hostedSyntheticDualWindowOutputEnabled() ? "synthetic-mirror-two-window-output" : "synthetic-mirror-camera";
            }
            if (hostedSyntheticDualWindowOutputEnabled()) {
                return "synthetic-two-window-output";
            }
            return "synthetic-camera";
        }

        static std::vector<DisplayRenderTarget> hostedRenderTargetsForDesktop(const DisplayVirtualDesktop& desktop, int fallbackWidth, int fallbackHeight)
        {
            const DisplayViewport viewport = makeHostedDisplayViewport(desktop, hostedDisplayViewportIndexValue(), fallbackWidth, fallbackHeight);
            return buildDisplayRenderTargets(desktop, viewport, fallbackWidth, fallbackHeight);
        }

        static DisplayRenderTarget hostedRenderTargetForDesktop(const DisplayVirtualDesktop& desktop, int fallbackWidth, int fallbackHeight)
        {
            std::vector<DisplayRenderTarget> targets = hostedRenderTargetsForDesktop(desktop, fallbackWidth, fallbackHeight);
            if (const DisplayRenderTarget* target = activeDisplayRenderTarget(targets)) {
                return *target;
            }
            const DisplayViewport viewport = makeHostedDisplayViewport(desktop, hostedDisplayViewportIndexValue(), fallbackWidth, fallbackHeight);
            DisplayRenderTarget fallback;
            fallback.targetIndex = viewport.index <= 0 ? 1 : viewport.index;
            fallback.targetId = std::string("display-target-") + std::to_string(fallback.targetIndex);
            fallback.monitorId = viewport.monitorId;
            fallback.monitorName = viewport.monitorName;
            fallback.viewportOriginX = viewport.originX;
            fallback.viewportOriginY = viewport.originY;
            fallback.width = std::max(1, viewport.width);
            fallback.height = std::max(1, viewport.height);
            fallback.framebufferRect = DisplayRect{ 0, 0, fallback.width, fallback.height };
            fallback.active = true;
            fallback.backedByHostedFramebuffer = true;
            fallback.syntheticHosted = viewport.syntheticHosted;
            return fallback;
        }

        static DisplayRenderTarget hostedRenderTargetForDesktop(
            const DisplayVirtualDesktop& desktop,
            int fallbackWidth,
            int fallbackHeight,
            int requestedIndex)
        {
            std::vector<DisplayRenderTarget> targets = hostedRenderTargetsForDesktop(desktop, fallbackWidth, fallbackHeight);
            if (const DisplayRenderTarget* requested = displayRenderTargetForIndex(targets, requestedIndex)) {
                return *requested;
            }
            return hostedRenderTargetForDesktop(desktop, fallbackWidth, fallbackHeight);
        }

        static int hostedOutputIndexForWindow(HWND h)
        {
            if (!h) {
                return 1;
            }
            const LONG_PTR value = GetWindowLongPtrA(h, GWLP_USERDATA);
            return value <= 1 ? 1 : 2;
        }

        static DisplayRenderTarget hostedRenderTargetForWindow(
            HWND h,
            const DisplayVirtualDesktop& desktop,
            int fallbackWidth,
            int fallbackHeight)
        {
            const int requestedIndex = hostedSyntheticDualWindowOutputEnabled()
                ? hostedOutputIndexForWindow(h)
                : hostedDisplayViewportIndexValue();
            return hostedRenderTargetForDesktop(desktop, fallbackWidth, fallbackHeight, requestedIndex);
        }

        static DisplayViewport hostedViewportForWindow(
            HWND h,
            const DisplayVirtualDesktop& desktop,
            int fallbackWidth,
            int fallbackHeight)
        {
            return hostedRenderTargetForWindow(h, desktop, fallbackWidth, fallbackHeight).viewportDescriptor();
        }

        static DisplayViewport hostedViewportForDesktop(const DisplayVirtualDesktop& desktop, int fallbackWidth, int fallbackHeight)
        {
            const DisplayRenderTarget target = hostedRenderTargetForDesktop(desktop, fallbackWidth, fallbackHeight);
            return target.viewportDescriptor();
        }

#if !defined(_WIN32)
        static DisplayRenderTarget bareMetalRenderTargetForFramebuffer(
            const DisplayVirtualDesktop& desktop,
            int framebufferWidth,
            int framebufferHeight)
        {
            const int width = std::max(1, framebufferWidth);
            const int height = std::max(1, framebufferHeight);
            const DisplayMonitorDescriptor* monitor = desktop.primaryMonitor();

            DisplayRenderTarget target;
            target.targetIndex = 1;
            target.targetId = "display-target-1";
            target.monitorId = (monitor && !monitor->id.empty()) ? monitor->id : "display-1";
            target.monitorName = (monitor && !monitor->name.empty()) ? monitor->name : "Display 1";
            target.viewportOriginX = 0;
            target.viewportOriginY = 0;
            target.width = width;
            target.height = height;
            target.framebufferRect = DisplayRect{ 0, 0, width, height };
            target.primary = monitor ? (monitor->primary || desktop.activeMonitorCount() <= 1) : true;
            target.active = true;
            target.backedByHostedFramebuffer = true;
            target.syntheticHosted = false;
            // Bare-metal remains a single backed target for now; future multi-output
            // rendering can iterate every backed render target here.
            return target;
        }
#endif

        static DisplayOptionsStoreData displayOptionsFromDesktopConfig(const DesktopConfigData& cfg) {
            DisplayOptionsStoreData out;
            out.wallpaperId = !cfg.wallpaperId.empty()
                ? cfg.wallpaperId
                : WallpaperRegistry::IdForAssetPath(cfg.wallpaperPath);
            out.backgroundScaleMode = cfg.backgroundScaleMode.empty() ? "fill" : cfg.backgroundScaleMode;
            out.desktopThemeId = cfg.desktopThemeId.empty() ? "classic" : cfg.desktopThemeId;
            out.taskbarPosition = cfg.taskbarPosition.empty() ? "bottom" : cfg.taskbarPosition;
            out.displayMode = normalizeDisplayModeName(cfg.displayMode);
            out.displayPrimaryDisplayId = cfg.displayPrimaryDisplayId.empty() ? "display-1" : cfg.displayPrimaryDisplayId;
            out.displayArrangement = cfg.displayArrangement;
            out.displayResolution = cfg.displayResolution;
            out.timeZoneId = clocktime::NormalizeTimeZoneId(cfg.timeZoneId);
            out.use24HourTime = cfg.use24HourTime;
            out.showDesktopTrash = cfg.showDesktopTrash;
            out.showDesktopThisSystem = cfg.showDesktopThisSystem;
            out.showDesktopFileManager = cfg.showDesktopFileManager;
            out.showDesktopSystemSettings = cfg.showDesktopSystemSettings;
            out.smallLiveDesktopFolderIcons = cfg.smallLiveDesktopFolderIcons;
            out.autoArrangeDesktopIcons = cfg.autoArrangeDesktopIcons;
            return out;
        }

        static void applyDisplayOptionsToDesktopConfig(const DisplayOptionsStoreData& store, DesktopConfigData& cfg) {
            cfg.wallpaperId = store.wallpaperId;
            cfg.backgroundScaleMode = store.backgroundScaleMode.empty() ? "fill" : store.backgroundScaleMode;
            cfg.desktopThemeId = store.desktopThemeId.empty() ? "classic" : store.desktopThemeId;
            cfg.taskbarPosition = store.taskbarPosition.empty() ? "bottom" : store.taskbarPosition;
            cfg.displayMode = normalizeDisplayModeName(store.displayMode);
            cfg.displayPrimaryDisplayId = store.displayPrimaryDisplayId.empty() ? "display-1" : store.displayPrimaryDisplayId;
            cfg.displayArrangement = store.displayArrangement;
            cfg.displayResolution = store.displayResolution;
            cfg.timeZoneId = clocktime::NormalizeTimeZoneId(store.timeZoneId);
            cfg.use24HourTime = store.use24HourTime;
            cfg.showDesktopTrash = store.showDesktopTrash;
            cfg.showDesktopThisSystem = store.showDesktopThisSystem;
            cfg.showDesktopFileManager = store.showDesktopFileManager;
            cfg.showDesktopSystemSettings = store.showDesktopSystemSettings;
            cfg.smallLiveDesktopFolderIcons = store.smallLiveDesktopFolderIcons;
            cfg.autoArrangeDesktopIcons = store.autoArrangeDesktopIcons;
        }

        static int hostedSurfaceWidth() {
            return hostedSyntheticDualMonitorEnabled() ? kSyntheticTestMonitorWidth : 1024;
        }

        static int hostedSurfaceHeight() {
            return hostedSyntheticDualMonitorEnabled() ? kSyntheticTestMonitorHeight : 768;
        }

        static std::string currentFramebufferResolutionText() {
            if (Compositor::g_videoBackend) {
                return std::to_string(Compositor::g_videoBackend->getWidth()) + "x" + std::to_string(Compositor::g_videoBackend->getHeight());
            }
            return std::to_string(hostedSurfaceWidth()) + "x" + std::to_string(hostedSurfaceHeight());
        }

        static DisplayVirtualDesktop buildDisplayVirtualDesktop(const DesktopConfigData& cfg) {
            DisplayVirtualDesktop desktop;
            desktop.mode = parseDisplayModeKind(cfg.displayMode);
            const bool syntheticDualMonitor = hostedSyntheticDualMonitorEnabled();

            if (syntheticDualMonitor) {
                desktop = makeSyntheticDualMonitorDesktopForMode(
                    desktop.mode,
                    nullptr,
                    kSyntheticTestMonitorWidth,
                    kSyntheticTestMonitorHeight,
                    Compositor::g_videoBackend ? Compositor::g_videoBackend->getPitch() : 0);
                setDisplayVirtualDesktopPrimary(desktop, cfg.displayPrimaryDisplayId);
                desktop.recomputeBounds();
                return desktop;
            }

            desktop.monitors = parseDisplayArrangement(cfg.displayArrangement);

            bool hasPrimary = false;
            const bool hasConfiguredPrimary = !cfg.displayPrimaryDisplayId.empty();
            for (auto& monitor : desktop.monitors) {
                if (hasConfiguredPrimary) {
                    monitor.primary = monitor.id == cfg.displayPrimaryDisplayId;
                    if (monitor.primary) hasPrimary = true;
                } else if (monitor.primary) {
                    hasPrimary = true;
                }
            }
            if (!hasPrimary) {
                for (auto& monitor : desktop.monitors) {
                    if (monitor.isActive()) {
                        monitor.primary = true;
                        break;
                    }
                }
            }
            if (desktop.mode == DisplayModeKind::Mirror && desktop.activeMonitorCount() > 1) {
                int logicalWidth = 0;
                int logicalHeight = 0;
                if (const DisplayMonitorDescriptor* primary = desktop.primaryMonitor()) {
                    logicalWidth = primary->width;
                    logicalHeight = primary->height;
                }
                for (const auto& monitor : desktop.monitors) {
                    if (!monitor.isActive()) continue;
                    logicalWidth = logicalWidth > 0 ? std::min(logicalWidth, monitor.width) : monitor.width;
                    logicalHeight = logicalHeight > 0 ? std::min(logicalHeight, monitor.height) : monitor.height;
                }
                for (auto& monitor : desktop.monitors) {
                    if (!monitor.isActive()) continue;
                    monitor.virtualX = 0;
                    monitor.virtualY = 0;
                    monitor.width = std::max(1, logicalWidth);
                    monitor.height = std::max(1, logicalHeight);
                }
            }
            if (!desktop.monitors.empty()) {
                desktop.recomputeBounds();
                return desktop;
            }

            int displayW = syntheticDualMonitor ? kSyntheticTestMonitorWidth : hostedSurfaceWidth();
            int displayH = syntheticDualMonitor ? kSyntheticTestMonitorHeight : hostedSurfaceHeight();
            if (!syntheticDualMonitor && !cfg.displayResolution.empty()) {
                const size_t sep = cfg.displayResolution.find('x');
                if (sep != std::string::npos) {
                    try {
                        displayW = std::max(1, std::stoi(cfg.displayResolution.substr(0, sep)));
                        displayH = std::max(1, std::stoi(cfg.displayResolution.substr(sep + 1)));
                    } catch (...) {
                        displayW = hostedSurfaceWidth();
                        displayH = hostedSurfaceHeight();
                    }
                }
            }
            std::vector<DisplayMonitorDescriptor> monitors;
            monitors.push_back(makeDisplayMonitor(
                cfg.displayPrimaryDisplayId.empty() ? "display-1" : cfg.displayPrimaryDisplayId,
                syntheticDualMonitor ? "Synthetic Display 1" : "Display 1",
                0,
                0,
                displayW,
                displayH,
                nullptr,
                0,
                true,
                true));
            if (desktop.mode == DisplayModeKind::Extend) {
                monitors.push_back(makeDisplayMonitor(
                    "display-2",
                    syntheticDualMonitor ? "Synthetic Display 2" : "Display 2",
                    displayW,
                    0,
                    displayW,
                    displayH,
                    nullptr,
                    0,
                    true,
                    false));
            }
            desktop.monitors = std::move(monitors);
            desktop.recomputeBounds();
            return desktop;
        }

        static DetectedDisplayInventory buildDefaultDetectedDisplayInventory(const DesktopConfigData& cfg)
        {
            DetectedDisplayInventory inventory;
            const bool syntheticDual = hostedSyntheticDualMonitorEnabled();
            inventory.backend = syntheticDual ? "hosted-synthetic" : "framebuffer";
            inventory.qemuOnly = false;
            inventory.backendGateActive = false;
            DisplayVirtualDesktop detectedDesktop = syntheticDual
                ? makeSyntheticDualMonitorDesktop(nullptr, kSyntheticTestMonitorWidth, kSyntheticTestMonitorHeight, 0)
                : makeSingleMonitorDesktop(nullptr, hostedSurfaceWidth(), hostedSurfaceHeight(), 0);
            inventory.currentDesktop = detectedDesktop;
            for (auto& monitor : detectedDesktop.monitors) {
                monitor.source = syntheticDual ? "hosted-synthetic" : "framebuffer";
                monitor.sourceType = syntheticDual ? "hosted-synthetic" : "framebuffer";
                monitor.backendId = inventory.backend;
                monitor.outputId = monitor.id;
                monitor.presentationReady = monitor.operational;
                monitor.primaryCapable = true;
                monitor.mirrorCapable = true;
                monitor.extendCapable = true;
                inventory.monitors.push_back(monitor);
            }
            const DisplayVirtualDesktop activeDesktop = buildDisplayVirtualDesktop(cfg);
            const DisplayViewport viewport = makeHostedDisplayViewport(activeDesktop, 1, hostedSurfaceWidth(), hostedSurfaceHeight());
            inventory.renderTargets = buildDisplayRenderTargets(activeDesktop, viewport, hostedSurfaceWidth(), hostedSurfaceHeight());
            return inventory;
        }

        static RequestedDisplayConfiguration requestedDisplayConfigurationFromConfig(const DesktopConfigData& cfg)
        {
            RequestedDisplayConfiguration requested;
            requested.mode = parseDisplayModeKind(cfg.displayMode);
            requested.primaryOutputId = cfg.displayPrimaryDisplayId.empty() ? "display-1" : cfg.displayPrimaryDisplayId;
            requested.arrangement = parseDisplayArrangement(cfg.displayArrangement);
            for (const auto& monitor : requested.arrangement) {
                if (monitor.enabled) requested.enabledOutputIds.push_back(monitor.id);
            }
            return requested;
        }

        static void applyActiveDisplayConfigurationToDesktopConfig(
            const ActiveDisplayConfiguration& active,
            DesktopConfigData& cfg)
        {
            cfg.displayMode = displayModeName(active.mode);
            cfg.displayPrimaryDisplayId = active.primaryOutputId;
            std::vector<DisplayMonitorDescriptor> persisted;
            persisted.reserve(active.monitors.size());
            for (const auto& monitor : active.monitors) {
                persisted.push_back(requestedMonitorForPersistence(monitor));
            }
            cfg.displayArrangement = serializeDisplayArrangement(persisted);
            cfg.displayResolution = active.virtualDesktop.resolutionString();
        }

        static void ensureDisplayConfigDefaults(DesktopConfigData& cfg) {
            cfg.displayMode = normalizeDisplayModeName(cfg.displayMode);
            if (cfg.displayPrimaryDisplayId.empty()) {
                cfg.displayPrimaryDisplayId = "display-1";
            }
            const bool syntheticDualMonitor = hostedSyntheticDualMonitorEnabled();
            if (cfg.displayResolution.empty()) {
                cfg.displayResolution = syntheticDualMonitor
                    ? std::to_string(kSyntheticTestMonitorWidth) + "x" + std::to_string(kSyntheticTestMonitorHeight)
                    : currentFramebufferResolutionText();
            }
            if (syntheticDualMonitor && !hasSyntheticDualMonitorArrangement(parseDisplayArrangement(cfg.displayArrangement))) {
                // A stale v0.1/single-output arrangement must not silently
                // turn on a one-monitor synthetic test. The gate defaults to
                // Extend; a persisted two-monitor Mirror choice remains valid
                // because it still has both descriptors.
                cfg.displayMode = "extend";
                cfg.displayArrangement = serializeDisplayArrangement(makeSyntheticDualMonitorDesktop(nullptr, kSyntheticTestMonitorWidth, kSyntheticTestMonitorHeight, 0).monitors);
                return;
            }
            if (cfg.displayArrangement.empty()) {
                int displayW = 1024;
                int displayH = 768;
                const size_t sep = cfg.displayResolution.find('x');
                if (sep != std::string::npos) {
                    try {
                        displayW = std::max(1, std::stoi(cfg.displayResolution.substr(0, sep)));
                        displayH = std::max(1, std::stoi(cfg.displayResolution.substr(sep + 1)));
                    } catch (...) {
                        displayW = 1024;
                        displayH = 768;
                    }
                }
                std::vector<DisplayMonitorDescriptor> monitors;
                monitors.push_back(makeDisplayMonitor(
                    cfg.displayPrimaryDisplayId.empty() ? "display-1" : cfg.displayPrimaryDisplayId,
                    "Display 1",
                    0,
                    0,
                    displayW,
                    displayH,
                    nullptr,
                    0,
                    true,
                    true));
                if (parseDisplayModeKind(cfg.displayMode) == DisplayModeKind::Extend) {
                    monitors.push_back(makeDisplayMonitor(
                        "display-2",
                        "Display 2",
                        displayW,
                        0,
                        displayW,
                        displayH,
                        nullptr,
                        0,
                        true,
                        false));
                }
                cfg.displayArrangement = serializeDisplayArrangement(monitors);
            }
        }

        static void logWindowPlacementIfOutsidePrimary(const DisplayVirtualDesktop& desktop, const WinInfo& window, const char* reason)
        {
            const DisplayMonitorDescriptor* primary = desktop.primaryMonitor();
            if (!primary) {
                return;
            }

            const bool outsidePrimary =
                window.x < primary->virtualX ||
                window.y < primary->virtualY ||
                window.x >= (primary->virtualX + primary->width) ||
                window.y >= (primary->virtualY + primary->height);
            const bool insideVirtual = desktop.containsPoint(window.x, window.y);
            if (outsidePrimary && insideVirtual) {
                Logger::write(LogLevel::Info,
                    std::string("Compositor window placement virtual-desktop aware reason=") + reason +
                    " id=" + std::to_string(window.id) +
                    " title=" + window.title +
                    " position=" + std::to_string(window.x) + "," + std::to_string(window.y) +
                    " primaryViewport=" + std::to_string(primary->virtualX) + "," + std::to_string(primary->virtualY) +
                    " " + std::to_string(primary->width) + "x" + std::to_string(primary->height) +
                    " virtualDesktop=" + desktop.resolutionString());
            }
        }

        static bool loadDisplayOptionsStore(DisplayOptionsStoreData& out, std::string& err) {
            if (DisplayOptionsStore::Load("display-options.cfg", out, err)) {
                return true;
            }
            DesktopConfigData legacyCfg;
            std::string legacyErr;
            if (DesktopConfig::Load("desktop.json", legacyCfg, legacyErr)) {
                out = displayOptionsFromDesktopConfig(legacyCfg);
                err.clear();
                return true;
            }
            err = legacyErr;
            return false;
        }

        static void syncDesktopThemeFromConfig(DesktopConfigData& cfg) {
            DesktopThemeId themeId = DesktopThemeId::Classic;
            TryParseDesktopThemeId(cfg.desktopThemeId.c_str(), &themeId);
            cfg.desktopThemeId = DesktopThemeIdToString(themeId);
            SetCurrentDesktopTheme(themeId);
        }

        static const BackgroundEntry* resolveConfiguredBackground(const std::string& idOrPath) {
            const BackgroundEntry* entry = BackgroundStore::FindById(idOrPath);
            if (!entry && !idOrPath.empty()) {
                const std::string mappedId = WallpaperRegistry::IdForAssetPath(idOrPath);
                if (!mappedId.empty()) {
                    entry = BackgroundStore::FindById(mappedId);
                }
            }
            return entry;
        }

        struct WorkRect {
            int left{0};
            int top{0};
            int right{0};
            int bottom{0};
        };

        static DisplayRect workRectToDisplayRect(const WorkRect& rect) {
            return DisplayRect{ rect.left, rect.top, rect.right, rect.bottom };
        }

        static WorkRect displayRectToWorkRect(const DisplayRect& rect) {
            return WorkRect{ rect.left, rect.top, rect.right, rect.bottom };
        }

        static WorkRect taskbarRectForBounds(int width, int height) {
            const TaskbarRect rect = TaskbarGeometryForDisplay(0, 0, width, height,
                static_cast<TaskbarDock>(g_taskbarPosition), g_taskbarSizeMode);
            return {rect.left, rect.top, rect.right, rect.bottom};
        }

        static DisplayRect taskbarDisplayRectForBounds(int width, int height)
        {
            const WorkRect rect = taskbarRectForBounds(width, height);
            return workRectToDisplayRect(rect);
        }

        static WorkRect desktopWorkAreaForBounds(int width, int height) {
            const TaskbarRect rect = TaskbarWorkAreaForDisplay(0, 0, width, height,
                static_cast<TaskbarDock>(g_taskbarPosition), g_taskbarSizeMode, g_taskbarAutoHide);
            return {rect.left, rect.top, rect.right, rect.bottom};
        }

        static bool syntheticExtendModeActive(const DisplayVirtualDesktop& desktop)
        {
            return hostedSyntheticDualMonitorEnabled()
                && desktop.mode == DisplayModeKind::Extend
                && desktop.activeMonitorCount() > 1;
        }

        static bool syntheticMirrorModeActive(const DisplayVirtualDesktop& desktop)
        {
            return hostedSyntheticDualMonitorEnabled()
                && desktop.mode == DisplayModeKind::Mirror
                && desktop.activeMonitorCount() > 1;
        }

        static void mapHostedInputPointToVirtual(
            int& x,
            int& y,
            const DisplayVirtualDesktop& desktop,
            const DisplayViewport& viewport)
        {
            x = viewport.virtualXFromLocal(x);
            y = viewport.virtualYFromLocal(y);
            if (syntheticExtendModeActive(desktop)) {
                // A hosted window is still one monitor-sized viewport, but a
                // test harness or a future output can provide virtual-space
                // input. Keep it inside the complete synthetic desktop before
                // hit testing, taskbar handling, or dragging.
                desktop.clampPointToBounds(x, y);
            }
        }

        static DisplayRect primaryTaskbarDisplayRect(const DisplayVirtualDesktop& desktop)
        {
            const DisplayMonitorDescriptor* primary = desktop.primaryMonitor();
            if (!primary) {
                return taskbarDisplayRectForBounds(desktop.width(), desktop.height());
            }

            const DisplayRect taskbarLocal = taskbarDisplayRectForBounds(primary->width, primary->height);
            return offsetDisplayRect(taskbarLocal, primary->virtualX, primary->virtualY);
        }

        static DisplayRect taskbarReservationDisplayRect(const DisplayVirtualDesktop& desktop)
        {
            if (g_taskbarAutoHide) return DisplayRect{};
            return primaryTaskbarDisplayRect(desktop);
        }

        static TaskbarRect hostedTaskbarAutoHideRect(
            const DisplayVirtualDesktop& desktop, const DisplayViewport& viewport)
        {
            if (syntheticExtendModeActive(desktop)) {
                const DisplayRect displayTaskbar = primaryTaskbarDisplayRect(desktop);
                return TaskbarRect{displayTaskbar.left, displayTaskbar.top,
                    displayTaskbar.right, displayTaskbar.bottom};
            }
            // The hosted taskbar is painted in the compositor client's viewport.
            // Use that same geometry for input hit-testing; the host window's
            // client area can be shorter than the persisted display mode because
            // of its native title bar and borders.
            return TaskbarGeometryForViewport(viewport.originX, viewport.originY,
                viewport.width, viewport.height, static_cast<TaskbarDock>(g_taskbarPosition),
                g_taskbarSizeMode);
        }

        bool Compositor::updateHostedTaskbarAutoHide(
            int mx, int my, const DisplayVirtualDesktop& desktop, const DisplayViewport& viewport)
        {
            const TaskbarRect taskbar = hostedTaskbarAutoHideRect(desktop, viewport);
            const bool popupActive = g_taskbarMenuVisible || g_startMenuVisible ||
                g_taskbarSettingsVisible || RightClickMenu::IsVisible() ||
                !g_taskbarPreviewAppId.empty() || g_taskbarPreviewWindowId != 0 || g_modalWindow != 0;
            return AdvanceTaskbarAutoHideForPointer(g_taskbarAutoHideController,
                g_taskbarAutoHide, taskbar, static_cast<TaskbarDock>(g_taskbarPosition),
                g_taskbarPointerKnown, mx, my, popupActive, nowMs());
        }

        static DisplayRect desktopBoundsRect(const DisplayVirtualDesktop& desktop)
        {
            return DisplayRect{ desktop.left, desktop.top, desktop.right, desktop.bottom };
        }

        static DisplayRect clampRectToBounds(const DisplayRect& rect, const DisplayRect& bounds)
        {
            if (!bounds.isValid()) {
                return rect;
            }
            if (!rect.isValid()) {
                return bounds;
            }

            DisplayRect clamped = rect;
            const int width = std::min(rect.width(), bounds.width());
            const int height = std::min(rect.height(), bounds.height());
            const int maxLeft = std::max(bounds.left, bounds.right - width);
            const int maxTop = std::max(bounds.top, bounds.bottom - height);
            clamped.left = std::clamp(rect.left, bounds.left, maxLeft);
            clamped.top = std::clamp(rect.top, bounds.top, maxTop);
            clamped.right = clamped.left + width;
            clamped.bottom = clamped.top + height;
            return clamped;
        }

        static DisplayRect clampRectToPrimaryWorkArea(const DisplayVirtualDesktop& desktop, const DisplayRect& rect)
        {
            const DisplayMonitorDescriptor* primary = desktop.primaryMonitor();
            if (!primary) {
                return clampRectToBounds(rect, desktopBoundsRect(desktop));
            }

            const bool syntheticExtend = syntheticExtendModeActive(desktop);
            const DisplayRect taskbarRect = taskbarReservationDisplayRect(desktop);
            const DisplayRect workArea = desktop.primaryMonitorWorkArea(taskbarRect, syntheticExtend, true);
            return clampRectToBounds(rect, workArea);
        }

        static DisplayRect monitorWorkAreaForWindow(
            const DisplayVirtualDesktop& desktop,
            const DisplayViewport& viewport,
            const DisplayRect& windowRect);

        static DisplayRect sanitizeWindowRestoreRect(
            const DisplayVirtualDesktop& desktop,
            const DisplayRect& rect)
        {
            if (!syntheticExtendModeActive(desktop)) {
                return rect;
            }

            if (!rect.isValid()) {
                return clampRectToPrimaryWorkArea(desktop, rect);
            }

            const DisplayRect bounds = desktopBoundsRect(desktop);
            if (displayRectIntersectionArea(rect, bounds) == 0) {
                return clampRectToPrimaryWorkArea(desktop, rect);
            }
            return clampRectToBounds(rect, bounds);
        }

        template <typename WindowRecord>
        static void applyLoadedWindowGeometry(
            WinInfo& wi,
            const WindowRecord& saved,
            const DisplayVirtualDesktop& desktop,
            const DisplayViewport& viewport)
        {
            const bool hasRestoreRect = saved.restoreW > 0 && saved.restoreH > 0;
            const int currentW = std::max(1, saved.w);
            const int currentH = std::max(1, saved.h);
            const int restoreW = hasRestoreRect ? saved.restoreW : currentW;
            const int restoreH = hasRestoreRect ? saved.restoreH : currentH;
            const DisplayRect savedRect{ saved.x, saved.y, saved.x + currentW, saved.y + currentH };
            const DisplayRect savedRestoreRect{
                hasRestoreRect ? saved.restoreX : saved.x,
                hasRestoreRect ? saved.restoreY : saved.y,
                (hasRestoreRect ? saved.restoreX : saved.x) + restoreW,
                (hasRestoreRect ? saved.restoreY : saved.y) + restoreH
            };
            const DisplayRect geometryRect = sanitizeWindowRestoreRect(desktop, savedRect);
            const DisplayRect restoreRect = sanitizeWindowRestoreRect(desktop, savedRestoreRect.isValid() ? savedRestoreRect : savedRect);

            wi.prevX = restoreRect.left;
            wi.prevY = restoreRect.top;
            wi.prevW = restoreRect.width();
            wi.prevH = restoreRect.height();
            wi.x = geometryRect.left;
            wi.y = geometryRect.top;
            wi.w = geometryRect.width();
            wi.h = geometryRect.height();

            if (wi.maximized) {
                const DisplayRect work = monitorWorkAreaForWindow(desktop, viewport, restoreRect);
                wi.x = work.left;
                wi.y = work.top;
                wi.w = work.width();
                wi.h = work.height();
            }
        }

        static bool hostedPrimaryTaskbarVisibleInViewport(const DisplayVirtualDesktop& desktop, const DisplayViewport& viewport)
        {
            if (syntheticMirrorModeActive(desktop)) {
                return true;
            }
            if (!syntheticExtendModeActive(desktop)) {
                return true;
            }

            // Primary-only taskbar stays rendered on viewport 1 until per-monitor taskbars
            // are implemented.
            const DisplayMonitorDescriptor* active = desktop.activeViewportMonitor(viewport);
            const DisplayMonitorDescriptor* primary = desktop.primaryMonitor();
            if (!active || !primary) {
                return true;
            }
            return active->id == primary->id;
        }

        static WorkRect taskbarWorkRectForViewport(
            const DisplayVirtualDesktop& desktop,
            const DisplayViewport& viewport,
            int fallbackWidth,
            int fallbackHeight)
        {
            if (syntheticExtendModeActive(desktop)) {
                const DisplayRect taskbarRect = primaryTaskbarDisplayRect(desktop);
                return displayRectToWorkRect(taskbarRect);
            }
            return taskbarRectForBounds(fallbackWidth, fallbackHeight);
        }

        static DisplayRect monitorWorkAreaForWindow(
            const DisplayVirtualDesktop& desktop,
            const DisplayViewport& viewport,
            const DisplayRect& windowRect)
        {
            const DisplayMonitorDescriptor* monitor = desktop.findMonitorByVirtualRectLargestIntersection(windowRect);
            if (!monitor) {
                monitor = desktop.activeViewportMonitor(viewport);
            }
            if (!monitor) {
                monitor = desktop.primaryMonitor();
            }
            if (!monitor) {
                return DisplayRect{ desktop.left, desktop.top, desktop.right, desktop.bottom };
            }

            const bool syntheticExtend = syntheticExtendModeActive(desktop);
            const DisplayRect taskbarRect = taskbarReservationDisplayRect(desktop);
            return desktop.monitorWorkArea(*monitor, taskbarRect, syntheticExtend, true);
        }

        static DisplayRect monitorWorkAreaForPoint(
            const DisplayVirtualDesktop& desktop,
            const DisplayViewport& viewport,
            int x,
            int y)
        {
            const DisplayMonitorDescriptor* monitor = desktop.findMonitorByVirtualPoint(x, y);
            if (!monitor) {
                monitor = desktop.activeViewportMonitor(viewport);
            }
            if (!monitor) {
                monitor = desktop.primaryMonitor();
            }
            if (!monitor) {
                return DisplayRect{ desktop.left, desktop.top, desktop.right, desktop.bottom };
            }

            const bool syntheticExtend = syntheticExtendModeActive(desktop);
            const DisplayRect taskbarRect = taskbarReservationDisplayRect(desktop);
            return desktop.monitorWorkArea(*monitor, taskbarRect, syntheticExtend, true);
        }

        // Static member definitions
        std::atomic<uint64_t> Compositor::s_nextWinId{ 1000 };
        std::unordered_map<uint64_t, WinInfo> Compositor::g_windows; std::vector<uint64_t> Compositor::g_z; std::mutex Compositor::g_lock; uint64_t Compositor::g_focus = 0;
        std::unordered_map<uint64_t, Compositor::PendingFrameSync> Compositor::g_pendingFrameSync;
        uint64_t Compositor::g_modalWindow = 0;
        bool Compositor::g_dragActive = false; int Compositor::g_dragOffX = 0; int Compositor::g_dragOffY = 0; uint64_t Compositor::g_dragWin = 0; int Compositor::g_dragStartX = 0; int Compositor::g_dragStartY = 0;
        bool Compositor::g_dragPending = false; uint64_t Compositor::g_dragPendingWin = 0;
        int Compositor::g_pointerHeldMask = 0;
        int Compositor::g_virtualMouseX = 0; int Compositor::g_virtualMouseY = 0;
        bool Compositor::g_resizeActive = false; int Compositor::g_resizeStartW = 0; int Compositor::g_resizeStartH = 0; int Compositor::g_resizeStartMX = 0; int Compositor::g_resizeStartMY = 0; uint64_t Compositor::g_resizeWin = 0;
        bool Compositor::g_resizePreviewActive = false; int Compositor::g_resizePreviewW = 0; int Compositor::g_resizePreviewH = 0;
        bool Compositor::g_snapPreviewActive = false;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        RECT Compositor::g_snapPreviewRect{ 0,0,0,0 };
        HWND Compositor::g_hwnd = nullptr;
        HBITMAP Compositor::g_startBtnBmp = nullptr;
        HBITMAP Compositor::g_wallpaperBmp = nullptr;
        int Compositor::g_wallpaperW = 0;
        int Compositor::g_wallpaperH = 0;
        bool Compositor::g_startMenuVisible = false;
        RECT Compositor::g_startMenuRect{ 0,0,0,0 };
#else
        Compositor::SnapRect Compositor::g_snapPreviewRect{ 0,0,0,0 };
        bool Compositor::g_needsRedraw = true;
#endif
        std::string Compositor::g_wallpaperPath = "";
        std::string Compositor::g_wallpaperId = "";
        std::string Compositor::g_backgroundScaleMode = "fill";
        ImagePtr Compositor::g_wallpaperImage = nullptr;
        uint32_t Compositor::g_gradientTopColor = 0xFF142850;
        uint32_t Compositor::g_gradientBottomColor = 0xFF0F121C;
        uint32_t Compositor::g_gradientAccentColor = 0xFF192337;
        bool Compositor::g_showDesktopActive = false; std::vector<uint64_t> Compositor::g_showDesktopMinimized; TitleBarDoubleClickTracker Compositor::g_titleBarDoubleClick;
        bool Compositor::g_altTabOverlayActive = false; uint64_t Compositor::g_altTabOverlayTicks = 0; int Compositor::g_altTabCycleIndex = 0;
        bool Compositor::g_taskbarCycleActive = false; int Compositor::g_taskbarCycleIndex = 0; bool Compositor::g_keyboardMoveActive = false; bool Compositor::g_keyboardSizeActive = false; int Compositor::g_kbOrigX = 0; int Compositor::g_kbOrigY = 0; int Compositor::g_kbOrigW = 0; int Compositor::g_kbOrigH = 0;

        DesktopConfigData Compositor::g_cfg{}; std::vector<DesktopItem> Compositor::g_items; uint64_t Compositor::g_lastItemClickTicks = 0; int Compositor::g_lastItemIndex = -1;
        AppModelDemoWindowState Compositor::g_appModelDemo{};
        Compositor::DesktopRenameState Compositor::g_desktopRename{};
        std::set<int> Compositor::g_selectedDesktopIconIndices; int Compositor::g_lastSelectedDesktopIconIndex = -1;
        bool Compositor::g_iconDragActive = false; int Compositor::g_iconDragIndex = -1; int Compositor::g_iconDragOffX = 0; int Compositor::g_iconDragOffY = 0; int Compositor::g_iconDragStartX = 0; int Compositor::g_iconDragStartY = 0; bool Compositor::g_iconDragPending = false;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        bool Compositor::g_iconSelectionDragPending = false; bool Compositor::g_iconSelectionDragActive = false; int Compositor::g_iconSelectionStartX = 0; int Compositor::g_iconSelectionStartY = 0; int Compositor::g_iconSelectionCurrentX = 0; int Compositor::g_iconSelectionCurrentY = 0; bool Compositor::g_iconSelectionAdditive = false;
#endif

        // Start menu keyboard/selection state
        int Compositor::g_startMenuSel = 0; int Compositor::g_startMenuScroll = 0;
        bool Compositor::g_startMenuAllProgs = false; // "All Programs" view toggle
        std::vector<std::string> Compositor::g_startMenuAllProgsSorted; // Alphabetically sorted app list
        std::vector<std::string> Compositor::g_startMenuAllProgsTargetIds; // Stable App Model ids parallel to labels
        std::vector<std::string> Compositor::g_startMenuPinnedRecent; // Start menu app pins/recent, independent of desktop files.
        std::vector<std::string> Compositor::g_startMenuPinnedRecentTargetIds; // Stable App Model ids parallel to labels
        bool Compositor::g_taskbarMenuVisible = false;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        RECT Compositor::g_taskbarMenuRect{ 0,0,0,0 };
#else
        Compositor::SnapRect Compositor::g_taskbarMenuRect{ 0,0,0,0 };
#endif
        int Compositor::g_taskbarMenuSel = 0;

        // Video backend (GDI on Windows, kernel FB on bare-metal)
        VideoBackend* Compositor::g_videoBackend = nullptr;
        std::string Compositor::g_hostedDesktopDirectoryPath = DesktopFolderResolver::VirtualPath();
        std::vector<std::string> Compositor::g_hostedDesktopBackHistory{};

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static HDC s_hostedPaintDc = nullptr;
        static HBITMAP s_hostedPaintBitmap = nullptr;
        static HGDIOBJ s_hostedPaintOldBitmap = nullptr;
        static uint32_t* s_hostedPaintPixels = nullptr;
        static int s_hostedPaintWidth = 0;
        static int s_hostedPaintHeight = 0;

        static void releaseHostedPaintSurface() {
            if (s_hostedPaintDc) {
                if (s_hostedPaintOldBitmap) {
                    SelectObject(s_hostedPaintDc, s_hostedPaintOldBitmap);
                    s_hostedPaintOldBitmap = nullptr;
                }
                if (s_hostedPaintBitmap) {
                    DeleteObject(s_hostedPaintBitmap);
                    s_hostedPaintBitmap = nullptr;
                }
                DeleteDC(s_hostedPaintDc);
                s_hostedPaintDc = nullptr;
            }
            s_hostedPaintPixels = nullptr;
            s_hostedPaintWidth = 0;
            s_hostedPaintHeight = 0;
        }

        static bool ensureHostedPaintSurface(HDC referenceDc, int width, int height) {
            if (width <= 0 || height <= 0 || !referenceDc) return false;
            if (s_hostedPaintDc && s_hostedPaintBitmap && s_hostedPaintPixels &&
                s_hostedPaintWidth == width && s_hostedPaintHeight == height) {
                return true;
            }

            if (!s_hostedPaintDc) {
                s_hostedPaintDc = CreateCompatibleDC(referenceDc);
                if (!s_hostedPaintDc) {
                    Logger::write(LogLevel::Error, "Hosted compositor: CreateCompatibleDC failed");
                    return false;
                }
            }

            if (s_hostedPaintBitmap) {
                if (s_hostedPaintOldBitmap) {
                    SelectObject(s_hostedPaintDc, s_hostedPaintOldBitmap);
                }
                DeleteObject(s_hostedPaintBitmap);
                s_hostedPaintBitmap = nullptr;
                s_hostedPaintOldBitmap = nullptr;
                s_hostedPaintPixels = nullptr;
            }

            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = width;
            bmi.bmiHeader.biHeight = -height;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            void* bits = nullptr;
            HBITMAP bitmap = CreateDIBSection(s_hostedPaintDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!bitmap || !bits) {
                Logger::write(LogLevel::Error, "Hosted compositor: CreateDIBSection failed");
                if (bitmap) DeleteObject(bitmap);
                return false;
            }

            HGDIOBJ oldBitmap = SelectObject(s_hostedPaintDc, bitmap);
            if (!oldBitmap) {
                DeleteObject(bitmap);
                return false;
            }

            s_hostedPaintBitmap = bitmap;
            s_hostedPaintOldBitmap = oldBitmap;
            s_hostedPaintPixels = static_cast<uint32_t*>(bits);
            s_hostedPaintWidth = width;
            s_hostedPaintHeight = height;
            return true;
        }
#endif

        void Compositor::initVideoBackend( ) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            // On Windows host, use GDI backend (current rendering path).
            // The GDI backend is created but the compositor still paints
            // through GDI calls directly.  This is the first step towards
            // migrating to a pixel-buffer renderer.
            static GdiVideoBackend s_gdiBackend;
            const int surfaceW = hostedSurfaceWidth();
            const int surfaceH = hostedSurfaceHeight();
            if (s_gdiBackend.init(surfaceW, surfaceH)) {
                g_videoBackend = &s_gdiBackend;
                Logger::write(LogLevel::Info, std::string("VideoBackend: GDI backend active size=") + std::to_string(surfaceW) + "x" + std::to_string(surfaceH));
            }
#else
            // On bare-metal, use kernel framebuffer backend
            static KernelFbVideoBackend s_kfbBackend;
            if (s_kfbBackend.init(1024, 768)) {
                g_videoBackend = &s_kfbBackend;
            }
#endif
        }

        void Compositor::feedVncFromBackend( ) {
            if (!vnc::VncServer::IsRunning( )) return;
            if (!g_videoBackend) return;
            uint32_t* pixels = g_videoBackend->getPixels( );
            if (!pixels) return;
            int w = g_videoBackend->getWidth( );
            int h = g_videoBackend->getHeight( );
            int stride = g_videoBackend->getPitch( );
            vnc::VncServer::UpdateFramebuffer(
                reinterpret_cast<const uint8_t*>(pixels), w, h, stride);
        }

        static uint64_t nowMs( ) { return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now( ).time_since_epoch( )).count( ); }

        static bool hostedFrameDiagnosticsEnabled( ) {
            static const bool enabled = [] ( ) {
                const char* value = std::getenv("GXOS_PACMAN_FRAME_DIAGNOSTICS");
                if (!value || !*value) return false;
                std::string lower;
                lower.reserve(std::strlen(value));
                for (const char* p = value; *p; ++p) {
                    lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
                }
                return !(lower == "0" || lower == "false" || lower == "off" || lower == "no");
            }( );
            return enabled;
        }

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        namespace {
            constexpr UINT_PTR kHostedFreezeDiagTimerId = 0x47585031u;
            constexpr UINT_PTR kHostedUiRefreshTimerId = 0x47585032u;
            constexpr UINT kHostedUiRefreshIntervalMs = 1000u;
            constexpr uint64_t kHostedFreezeDiagHeartbeatMs = 5000;
            constexpr uint64_t kHostedFreezeDiagLongOpMs = 250;

            struct HostedFreezeDiagnosticsState {
                bool enabled{ false };
                bool timerInstalled{ false };
                uint64_t pumpCount{ 0 };
                uint64_t messageCount{ 0 };
                uint64_t repaintRequestCount{ 0 };
                uint64_t paintCount{ 0 };
                uint64_t timerCount{ 0 };
                uint64_t lastPumpMs{ 0 };
                uint64_t lastMessageMs{ 0 };
                uint64_t lastRepaintRequestMs{ 0 };
                uint64_t lastPaintBeginMs{ 0 };
                uint64_t lastPaintEndMs{ 0 };
                uint64_t lastTimerMs{ 0 };
                uint64_t lastPaintDurationMs{ 0 };
                uint64_t maxPaintDurationMs{ 0 };
                uint64_t lastVncDurationMs{ 0 };
                uint64_t maxVncDurationMs{ 0 };
                uint64_t lastMessageDurationMs{ 0 };
                uint64_t maxMessageDurationMs{ 0 };
                uint64_t lastHeartbeatLogMs{ 0 };
                uint32_t lastMessageType{ 0 };
            };

            static HostedFreezeDiagnosticsState g_hostedFreezeDiag;

            static bool hostedFreezeDiagnosticsEnabled( ) {
                static const bool enabled = [] ( ) {
                    const char* value = std::getenv("GXOS_COMPOSITOR_FREEZE_DIAGNOSTICS");
                    if (!value || !*value) return false;
                    std::string lower;
                    lower.reserve(std::strlen(value));
                    for (const char* p = value; *p; ++p) {
                        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
                    }
                    return !(lower == "0" || lower == "false" || lower == "off" || lower == "no");
                }( );
                return enabled;
            }

            static std::string hostedFreezeDiagnosticsResourceCounts( ) {
                DWORD gdiObjects = GetGuiResources(GetCurrentProcess( ), GR_GDIOBJECTS);
                DWORD userObjects = GetGuiResources(GetCurrentProcess( ), GR_USEROBJECTS);
                return std::string("gdiObjects=") + std::to_string(gdiObjects) +
                    " userObjects=" + std::to_string(userObjects);
            }

            static std::string hostedFreezeDiagnosticsCompactSummary( ) {
                if (!g_hostedFreezeDiag.enabled) return "";
                const uint64_t now = nowMs( );
                std::ostringstream oss;
                oss << "diag="
                    << "pumps=" << g_hostedFreezeDiag.pumpCount
                    << ",messages=" << g_hostedFreezeDiag.messageCount
                    << ",paints=" << g_hostedFreezeDiag.paintCount
                    << ",timers=" << g_hostedFreezeDiag.timerCount
                    << ",repaints=" << g_hostedFreezeDiag.repaintRequestCount
                    << ",lastPumpAgeMs=" << (g_hostedFreezeDiag.lastPumpMs ? (now - g_hostedFreezeDiag.lastPumpMs) : 0)
                    << ",lastMessageAgeMs=" << (g_hostedFreezeDiag.lastMessageMs ? (now - g_hostedFreezeDiag.lastMessageMs) : 0)
                    << ",lastRepaintAgeMs=" << (g_hostedFreezeDiag.lastRepaintRequestMs ? (now - g_hostedFreezeDiag.lastRepaintRequestMs) : 0)
                    << ",lastPaintAgeMs=" << (g_hostedFreezeDiag.lastPaintEndMs ? (now - g_hostedFreezeDiag.lastPaintEndMs) : 0)
                    << ",lastTimerAgeMs=" << (g_hostedFreezeDiag.lastTimerMs ? (now - g_hostedFreezeDiag.lastTimerMs) : 0)
                    << ",lastPaintDurationMs=" << g_hostedFreezeDiag.lastPaintDurationMs
                    << ",lastVncDurationMs=" << g_hostedFreezeDiag.lastVncDurationMs
                    << ",lastMessageDurationMs=" << g_hostedFreezeDiag.lastMessageDurationMs
                    << ",lastMessageType=" << g_hostedFreezeDiag.lastMessageType
                    << ",vncClients=" << (vnc::VncServer::IsRunning( ) ? vnc::VncServer::GetClientCount( ) : 0)
                    << "," << hostedFreezeDiagnosticsResourceCounts( );
                return oss.str( );
            }

            static void hostedFreezeDiagnosticsLogHeartbeat(const char* reason, bool force = false) {
                if (!g_hostedFreezeDiag.enabled) return;
                const uint64_t now = nowMs( );
                if (!force && g_hostedFreezeDiag.lastHeartbeatLogMs != 0 &&
                    (now - g_hostedFreezeDiag.lastHeartbeatLogMs) < kHostedFreezeDiagHeartbeatMs) {
                    return;
                }

                g_hostedFreezeDiag.lastHeartbeatLogMs = now;
                std::ostringstream oss;
                oss << "Hosted freeze diag: reason=" << reason
                    << " pumps=" << g_hostedFreezeDiag.pumpCount
                    << " messages=" << g_hostedFreezeDiag.messageCount
                    << " paints=" << g_hostedFreezeDiag.paintCount
                    << " timers=" << g_hostedFreezeDiag.timerCount
                    << " repaints=" << g_hostedFreezeDiag.repaintRequestCount
                    << " lastPumpAgeMs=" << (g_hostedFreezeDiag.lastPumpMs ? (now - g_hostedFreezeDiag.lastPumpMs) : 0)
                    << " lastMessageAgeMs=" << (g_hostedFreezeDiag.lastMessageMs ? (now - g_hostedFreezeDiag.lastMessageMs) : 0)
                    << " lastRepaintAgeMs=" << (g_hostedFreezeDiag.lastRepaintRequestMs ? (now - g_hostedFreezeDiag.lastRepaintRequestMs) : 0)
                    << " lastPaintAgeMs=" << (g_hostedFreezeDiag.lastPaintEndMs ? (now - g_hostedFreezeDiag.lastPaintEndMs) : 0)
                    << " lastTimerAgeMs=" << (g_hostedFreezeDiag.lastTimerMs ? (now - g_hostedFreezeDiag.lastTimerMs) : 0)
                    << " lastPaintDurationMs=" << g_hostedFreezeDiag.lastPaintDurationMs
                    << " maxPaintDurationMs=" << g_hostedFreezeDiag.maxPaintDurationMs
                    << " lastVncDurationMs=" << g_hostedFreezeDiag.lastVncDurationMs
                    << " maxVncDurationMs=" << g_hostedFreezeDiag.maxVncDurationMs
                    << " lastMessageDurationMs=" << g_hostedFreezeDiag.lastMessageDurationMs
                    << " maxMessageDurationMs=" << g_hostedFreezeDiag.maxMessageDurationMs
                    << " lastMessageType=" << g_hostedFreezeDiag.lastMessageType
                    << " vncClients=" << (vnc::VncServer::IsRunning( ) ? vnc::VncServer::GetClientCount( ) : 0)
                    << " " << hostedFreezeDiagnosticsResourceCounts( );
                Logger::write(LogLevel::Info, oss.str( ));
            }

            static void hostedFreezeDiagnosticsOnRequestRepaint( ) {
                if (!g_hostedFreezeDiag.enabled) return;
                ++g_hostedFreezeDiag.repaintRequestCount;
                g_hostedFreezeDiag.lastRepaintRequestMs = nowMs( );
            }

            static void hostedFreezeDiagnosticsOnPump( ) {
                if (!g_hostedFreezeDiag.enabled) return;
                ++g_hostedFreezeDiag.pumpCount;
                g_hostedFreezeDiag.lastPumpMs = nowMs( );
            }

            static void hostedFreezeDiagnosticsOnTimer( ) {
                if (!g_hostedFreezeDiag.enabled) return;
                ++g_hostedFreezeDiag.timerCount;
                g_hostedFreezeDiag.lastTimerMs = nowMs( );
                hostedFreezeDiagnosticsLogHeartbeat("WM_TIMER");
            }

            static void hostedFreezeDiagnosticsOnMessageBegin(uint32_t type) {
                if (!g_hostedFreezeDiag.enabled) return;
                ++g_hostedFreezeDiag.messageCount;
                g_hostedFreezeDiag.lastMessageMs = nowMs( );
                g_hostedFreezeDiag.lastMessageType = type;
            }

            static void hostedFreezeDiagnosticsOnMessageEnd(uint64_t durationMs) {
                if (!g_hostedFreezeDiag.enabled) return;
                g_hostedFreezeDiag.lastMessageDurationMs = durationMs;
                if (durationMs > g_hostedFreezeDiag.maxMessageDurationMs) g_hostedFreezeDiag.maxMessageDurationMs = durationMs;
                if (durationMs >= kHostedFreezeDiagLongOpMs) {
                    std::ostringstream oss;
                    oss << "Hosted freeze diag: slow IPC handler durationMs=" << durationMs
                        << " messageType=" << g_hostedFreezeDiag.lastMessageType
                        << " pumps=" << g_hostedFreezeDiag.pumpCount
                        << " paints=" << g_hostedFreezeDiag.paintCount
                        << " repaints=" << g_hostedFreezeDiag.repaintRequestCount
                        << " " << hostedFreezeDiagnosticsResourceCounts( );
                    Logger::write(LogLevel::Warn, oss.str( ));
                }
                hostedFreezeDiagnosticsLogHeartbeat("message");
            }

            static void hostedFreezeDiagnosticsOnPaintBegin( ) {
                if (!g_hostedFreezeDiag.enabled) return;
                ++g_hostedFreezeDiag.paintCount;
                g_hostedFreezeDiag.lastPaintBeginMs = nowMs( );
            }

            static void hostedFreezeDiagnosticsOnPaintEnd(uint64_t durationMs, uint64_t vncDurationMs) {
                if (!g_hostedFreezeDiag.enabled) return;
                const uint64_t endMs = nowMs( );
                g_hostedFreezeDiag.lastPaintEndMs = endMs;
                g_hostedFreezeDiag.lastPaintDurationMs = durationMs;
                g_hostedFreezeDiag.lastVncDurationMs = vncDurationMs;
                if (durationMs > g_hostedFreezeDiag.maxPaintDurationMs) g_hostedFreezeDiag.maxPaintDurationMs = durationMs;
                if (vncDurationMs > g_hostedFreezeDiag.maxVncDurationMs) g_hostedFreezeDiag.maxVncDurationMs = vncDurationMs;

                if (durationMs >= kHostedFreezeDiagLongOpMs || vncDurationMs >= kHostedFreezeDiagLongOpMs) {
                    std::ostringstream oss;
                    oss << "Hosted freeze diag: slow WM_PAINT durationMs=" << durationMs
                        << " vncDurationMs=" << vncDurationMs
                        << " paints=" << g_hostedFreezeDiag.paintCount
                        << " repaints=" << g_hostedFreezeDiag.repaintRequestCount
                        << " pumps=" << g_hostedFreezeDiag.pumpCount
                        << " " << hostedFreezeDiagnosticsResourceCounts( );
                    Logger::write(LogLevel::Warn, oss.str( ));
                }

                hostedFreezeDiagnosticsLogHeartbeat("WM_PAINT");
            }

        }
#endif

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static bool hostedInputDiagnosticsEnabled( ) {
            static const bool enabled = [] ( ) {
                const char* value = std::getenv("GXOS_HOSTED_TITLE_INPUT_DIAGNOSTICS");
                if (!value || !*value) value = std::getenv("GXOS_HOSTED_INPUT_DIAGNOSTICS");
                if (!value || !*value) return false;
                std::string lower;
                lower.reserve(std::strlen(value));
                for (const char* p = value; *p; ++p) {
                    lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
                }
                return !(lower == "0" || lower == "false" || lower == "off" || lower == "no");
            }( );
            return enabled;
        }

        static void hostedInputDiagnostic(const std::string& message) {
            if (hostedInputDiagnosticsEnabled( )) Logger::write(LogLevel::Info, "Hosted title input diag: " + message);
        }

        static void hostedInputKeyDiagnostic(const std::string& message) {
            if (!hostedInputDiagnosticsEnabled( )) return;
            static uint32_t count = 0;
            if (count >= 128) return;
            ++count;
            Logger::write(LogLevel::Info, "Hosted key trace #" + std::to_string(count) +
                " monoMs=" + std::to_string(nowMs( )) + ": " + message);
        }

        static std::string hostedInputHandle(HWND hwnd) {
            std::ostringstream oss;
            oss << "0x" << std::hex << reinterpret_cast<uintptr_t>(hwnd) << std::dec;
            return oss.str( );
        }

        static std::string hostedInputWindowContext(HWND hwnd) {
            DWORD processId = 0;
            const DWORD owningThreadId = hwnd ? GetWindowThreadProcessId(hwnd, &processId) : 0;
            std::ostringstream oss;
            oss << "hwnd=" << hostedInputHandle(hwnd)
                << " currentTid=" << GetCurrentThreadId( )
                << " capture=" << hostedInputHandle(GetCapture( ))
                << " owningPid=" << processId
                << " owningTid=" << owningThreadId;
            return oss.str( );
        }
#endif

        static bool isOneWayPaintCompletion(MsgType type, uint64_t dstPid) {
            if (dstPid == 0) return false;
            switch (type) {
            case MsgType::MT_DrawText:
            case MsgType::MT_DrawRect:
            case MsgType::MT_DrawImage:
            case MsgType::MT_DrawTextAt:
            case MsgType::MT_DrawTextAtColor:
            case MsgType::MT_DrawTextAtStyled:
            case MsgType::MT_DrawImageAnimated:
            case MsgType::MT_SetTitle:
                return true;
            default:
                return false;
            }
        }

        static void publishOut(MsgType type, const std::string& payload, uint64_t dstPid = 0) {
            // Draw commands replace retained compositor state and are complete
            // once that state has been updated. Their directed acknowledgements
            // are not consumed by applications and can fill a synchronous
            // painter's mailbox before it returns to its receive loop. Keep
            // input, window-control, and lifecycle responses directed.
            if (isOneWayPaintCompletion(type, dstPid)) return;
            if (type == MsgType::MT_Create) {
                Logger::write(LogLevel::Info, std::string("publishOut MT_Create payload=") + payload + " dstPid=" + std::to_string(dstPid));
            }
            ipc::Message out; out.type = (uint32_t)type; out.dstPid = dstPid; out.data.assign(payload.begin( ), payload.end( ));
            const bool renderAck = type == MsgType::MT_DrawText || type == MsgType::MT_DrawTextAt ||
                type == MsgType::MT_DrawTextAtColor || type == MsgType::MT_DrawRect ||
                type == MsgType::MT_FramePresent || type == MsgType::MT_DrawImage ||
                type == MsgType::MT_DrawImageAnimated;
            if (renderAck) {
                // Rendering is fire-and-forget at the native host API. Do not
                // enqueue draw acknowledgments in either the bounded app
                // mailbox or the shared output channel; neither path is
                // consumed by the native app, and an expanded debugger tree
                // can otherwise fill the channel while starving input.
                return;
            }
            ipc::Bus::publish(kGuiChanOut, std::move(out), false);
        }

        struct BackgroundDrawRect {
            int x;
            int y;
            int w;
            int h;
        };

        static BackgroundDrawRect computeBackgroundDrawRect(const ImagePtr& image, int targetW, int targetH, BackgroundScaleMode mode)
        {
            if (!image || image->Width <= 0 || image->Height <= 0 || targetW <= 0 || targetH <= 0) {
                return { 0, 0, targetW, targetH };
            }
            if (mode == BackgroundScaleMode::Stretch) return { 0, 0, targetW, targetH };
            if (mode == BackgroundScaleMode::Center || mode == BackgroundScaleMode::Tile) {
                return { (targetW - image->Width) / 2, (targetH - image->Height) / 2, image->Width, image->Height };
            }

            const double sx = static_cast<double>(targetW) / static_cast<double>(image->Width);
            const double sy = static_cast<double>(targetH) / static_cast<double>(image->Height);
            const double scale = (mode == BackgroundScaleMode::Fit) ? std::min(sx, sy) : std::max(sx, sy);
            int drawW = std::max(1, static_cast<int>(image->Width * scale + 0.5));
            int drawH = std::max(1, static_cast<int>(image->Height * scale + 0.5));
            return { (targetW - drawW) / 2, (targetH - drawH) / 2, drawW, drawH };
        }

        static void drawBackgroundGradientToPixels(uint32_t* pixels, int fbW, int fbH, int pitch, uint32_t topColor, uint32_t bottomColor)
        {
            if (!pixels || fbW <= 0 || fbH <= 0 || pitch <= 0) return;
            const int stride = pitch / 4;
            uint8_t topR = static_cast<uint8_t>((topColor >> 16) & 0xFF);
            uint8_t topG = static_cast<uint8_t>((topColor >> 8) & 0xFF);
            uint8_t topB = static_cast<uint8_t>(topColor & 0xFF);
            uint8_t botR = static_cast<uint8_t>((bottomColor >> 16) & 0xFF);
            uint8_t botG = static_cast<uint8_t>((bottomColor >> 8) & 0xFF);
            uint8_t botB = static_cast<uint8_t>(bottomColor & 0xFF);
            for (int y = 0; y < fbH; ++y) {
                float t = static_cast<float>(y) / static_cast<float>(fbH > 1 ? fbH - 1 : 1);
                uint8_t r = static_cast<uint8_t>(topR + t * (botR - topR));
                uint8_t g = static_cast<uint8_t>(topG + t * (botG - topG));
                uint8_t b = static_cast<uint8_t>(topB + t * (botB - topB));
                uint32_t color = 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
                for (int x = 0; x < fbW; ++x) {
                    pixels[y * stride + x] = color;
                }
            }
        }

        static void drawBackgroundImageToPixels(uint32_t* pixels, int fbW, int fbH, int pitch, const ImagePtr& image, BackgroundScaleMode mode)
        {
            if (!image || !image->isValid()) return;
            if (mode == BackgroundScaleMode::Tile) {
                int stepW = std::max(1, image->Width);
                int stepH = std::max(1, image->Height);
                for (int y = 0; y < fbH; y += stepH) {
                    for (int x = 0; x < fbW; x += stepW) {
                        ImageRenderer::DrawImage(pixels, fbW, fbH, pitch, image, x, y);
                    }
                }
                return;
            }
            BackgroundDrawRect r = computeBackgroundDrawRect(image, fbW, fbH, mode);
            ImageRenderer::DrawImage(pixels, fbW, fbH, pitch, image, r.x, r.y, r.w, r.h);
        }

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static void drawBackgroundImageToHdc(HDC dc, RECT cr, const ImagePtr& image, BackgroundScaleMode mode)
        {
            if (!image || !image->isValid()) return;
            int w = cr.right - cr.left;
            int h = cr.bottom - cr.top;
            if (mode == BackgroundScaleMode::Tile) {
                int stepW = std::max(1, image->Width);
                int stepH = std::max(1, image->Height);
                for (int y = cr.top; y < cr.bottom; y += stepH) {
                    for (int x = cr.left; x < cr.right; x += stepW) {
                        ImageRenderer::DrawImage(dc, image, x, y);
                    }
                }
                return;
            }
            BackgroundDrawRect r = computeBackgroundDrawRect(image, w, h, mode);
            ImageRenderer::DrawImage(dc, image, cr.left + r.x, cr.top + r.y, r.w, r.h);
        }
#endif

        static bool hostedSciFiTheme(const DesktopTheme& theme) {
            return theme.id == DesktopThemeId::SciFi;
        }

        static uint32_t hostedDesktopTopColor(const DesktopTheme& theme) {
            return hostedSciFiTheme(theme) ? theme.desktopBackground : 0xFF142850u;
        }

        static uint32_t hostedDesktopBottomColor(const DesktopTheme& theme) {
            return hostedSciFiTheme(theme)
                ? WindowRenderer::BlendThemeColor(theme.desktopBackground, theme.windowBackground, 12)
                : 0xFF0F121Cu;
        }

        static uint32_t hostedDesktopAccentColor(const DesktopTheme& theme) {
            return hostedSciFiTheme(theme)
                ? WindowRenderer::BlendThemeColor(theme.desktopBackground, theme.accent, 10)
                : 0xFF192337u;
        }

        static uint32_t hostedTaskbarSurfaceColor(const DesktopTheme& theme) {
            return hostedSciFiTheme(theme)
                ? WindowRenderer::BlendThemeColor(theme.taskbarBackground, theme.windowBackground, 8)
                : theme.taskbarBackground;
        }

        static uint32_t hostedTaskbarHighlightColor(const DesktopTheme& theme) {
            return hostedSciFiTheme(theme)
                ? WindowRenderer::BlendThemeColor(theme.taskbarBorder, theme.accent, 52)
                : theme.taskbarBorder;
        }

        static uint32_t hostedTaskbarBorderColor(const DesktopTheme& theme) {
            return hostedSciFiTheme(theme)
                ? WindowRenderer::BlendThemeColor(theme.taskbarBorder, theme.windowBackground, 16)
                : theme.taskbarBorder;
        }

        static uint32_t hostedPanelSurfaceColor(const DesktopTheme& theme) {
            return hostedSciFiTheme(theme)
                ? WindowRenderer::BlendThemeColor(theme.taskbarBackground, theme.windowBackground, 12)
                : RGB(45, 45, 55);
        }

        static uint32_t hostedPanelBorderColor(const DesktopTheme& theme) {
            return hostedSciFiTheme(theme)
                ? WindowRenderer::BlendThemeColor(theme.taskbarBorder, theme.accent, 40)
                : RGB(255, 255, 255);
        }

        static uint32_t hostedTaskbarItemFillColor(const DesktopTheme& theme, bool focused, bool hover, bool minimized, bool tombstoned) {
            if (!hostedSciFiTheme(theme)) {
                return hover ? theme.accent : (focused ? theme.mutedAccent : (minimized ? 0xFF28303Bu : (tombstoned ? 0xFF533F2Cu : 0xFF373A46u)));
            }

            const uint32_t base = hostedTaskbarSurfaceColor(theme);
            const uint32_t idleColor = minimized
                ? WindowRenderer::BlendThemeColor(base, theme.windowBorder, 26)
                : (tombstoned
                    ? WindowRenderer::BlendThemeColor(base, theme.accent, 12)
                    : WindowRenderer::BlendThemeColor(base, theme.windowBorder, 14));
            const uint32_t activeColor = WindowRenderer::BlendThemeColor(base, theme.mutedAccent, 22);
            const uint32_t hoverColor = WindowRenderer::BlendThemeColor(base, theme.accent, 22);
            return hover ? hoverColor : (focused ? activeColor : idleColor);
        }

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        // TASKBAR-VISUAL1: keeps the existing idle/hover/focused colours and adds
        // a distinct focused-and-hovered tone plus a darker pressed tone.
        static uint32_t hostedTaskbarItemVisualFill(const DesktopTheme& theme, gxos::gui::TaskbarButtonVisual visual,
                                                    bool minimized, bool tombstoned) {
            using gxos::gui::TaskbarButtonVisual;
            const bool focused = gxos::gui::TaskbarVisualIsActive(visual);
            const bool hover = visual == TaskbarButtonVisual::Hover || visual == TaskbarButtonVisual::ActiveHover;
            uint32_t fill = hostedTaskbarItemFillColor(theme, focused, hover && !focused, minimized, tombstoned);
            if (focused && hover) fill = WindowRenderer::BlendThemeColor(fill, theme.accent, hostedSciFiTheme(theme) ? 18 : 30);
            if (gxos::gui::TaskbarVisualIsPressed(visual)) fill = WindowRenderer::BlendThemeColor(fill, 0xFF000000u, 24);
            return fill;
        }
#endif

        static uint32_t hostedTaskbarItemBorderColor(const DesktopTheme& theme, bool focused, bool hover) {
            if (!hostedSciFiTheme(theme)) {
                return theme.taskbarBorder;
            }

            return hover
                ? WindowRenderer::BlendThemeColor(theme.taskbarBorder, theme.mutedAccent, 30)
                : (focused
                    ? WindowRenderer::BlendThemeColor(theme.taskbarBorder, theme.accent, 35)
                    : theme.taskbarBorder);
        }

        static uint32_t hostedStartButtonFillColor(const DesktopTheme& theme, bool hover, bool open) {
            if (!hostedSciFiTheme(theme)) {
                return open ? theme.accent : theme.mutedAccent;
            }

            const uint32_t base = hostedTaskbarSurfaceColor(theme);
            if (open) {
                return WindowRenderer::BlendThemeColor(base, theme.accent, 26);
            }
            if (hover) {
                return WindowRenderer::BlendThemeColor(base, theme.mutedAccent, 22);
            }
            return WindowRenderer::BlendThemeColor(base, theme.windowBorder, 18);
        }

        static uint32_t hostedStartButtonBorderColor(const DesktopTheme& theme, bool hover, bool open) {
            if (!hostedSciFiTheme(theme)) {
                return RGB(255, 255, 255);
            }

            return open
                ? WindowRenderer::BlendThemeColor(theme.taskbarBorder, theme.accent, 42)
                : (hover
                    ? WindowRenderer::BlendThemeColor(theme.taskbarBorder, theme.mutedAccent, 34)
                    : theme.taskbarBorder);
        }

        static RECT hostedStartButtonRect(const DesktopTheme& theme, const RECT& tb) {
            const bool vertical = (tb.right - tb.left) < (tb.bottom - tb.top);
            const int thickness = vertical ? tb.right - tb.left : tb.bottom - tb.top;
            const int buttonSize = std::max(20, thickness - 8);
            if (vertical) {
                const int left = tb.left + (thickness - buttonSize) / 2;
                return RECT{left, tb.top + 4, left + buttonSize, tb.top + 4 + buttonSize};
            }
            return RECT{ tb.left + theme.taskbarPadding, tb.top + (thickness - buttonSize) / 2,
                tb.left + theme.taskbarPadding + buttonSize, tb.top + (thickness + buttonSize) / 2 };
        }

        static RECT hostedStartButtonRect(const DesktopTheme& theme, const WorkRect& tb) {
            const bool vertical = (tb.right - tb.left) < (tb.bottom - tb.top);
            const int thickness = vertical ? tb.right - tb.left : tb.bottom - tb.top;
            const int buttonSize = std::max(20, thickness - 8);
            if (vertical) {
                const int left = tb.left + (thickness - buttonSize) / 2;
                return RECT{left, tb.top + 4, left + buttonSize, tb.top + 4 + buttonSize};
            }
            return RECT{ tb.left + theme.taskbarPadding, tb.top + (thickness - buttonSize) / 2,
                tb.left + theme.taskbarPadding + buttonSize, tb.top + (thickness + buttonSize) / 2 };
        }

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        // ---- TASKBAR-VISUAL1 helpers ----

        static uint32_t hostedVisualNowMs() {
            return static_cast<uint32_t>(nowMs());
        }

        // Honors the Windows "Animation effects" setting (the OS reduced-motion
        // switch). GXOS_REDUCED_MOTION=1 forces reduced motion for testing.
        static bool hostedReducedMotionPreferred() {
            const char* forced = std::getenv("GXOS_REDUCED_MOTION");
            if (forced && forced[0] == '1') return true;
            BOOL animations = TRUE;
            if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0)) return animations == FALSE;
            return false;
        }

        // Hosted taskbar hit tests treat the Start rectangle as inclusive of its
        // right and bottom edges; keep the visual state consistent with clicks.
        static gxos::gui::TaskbarVisualRect hostedInclusiveVisualRect(const RECT& rect) {
            return {static_cast<int>(rect.left), static_cast<int>(rect.top),
                    static_cast<int>(rect.right) + 1, static_cast<int>(rect.bottom) + 1};
        }

        static uint32_t hostedStartButtonVisualFill(const DesktopTheme& theme, gxos::gui::TaskbarButtonVisual visual) {
            using gxos::gui::TaskbarButtonVisual;
            const bool open = gxos::gui::TaskbarVisualIsActive(visual);
            const bool hover = visual == TaskbarButtonVisual::Hover || visual == TaskbarButtonVisual::ActiveHover;
            uint32_t fill;
            if (hostedSciFiTheme(theme)) {
                fill = hostedStartButtonFillColor(theme, hover, open);
                if (open && hover) fill = WindowRenderer::BlendThemeColor(fill, theme.accent, 10);
            } else if (open) {
                fill = hover ? WindowRenderer::BlendThemeColor(theme.accent, 0xFFFFFFFFu, 10) : theme.accent;
            } else {
                fill = hover ? WindowRenderer::BlendThemeColor(theme.mutedAccent, theme.accent, 35) : theme.mutedAccent;
            }
            if (gxos::gui::TaskbarVisualIsPressed(visual)) fill = WindowRenderer::BlendThemeColor(fill, 0xFF000000u, 22);
            return fill;
        }

        // Draws the pinwheel of the guideXOS Start logo centred on its hub in
        // the (square) hosted Start button, over the button fill. The dot
        // matrix is omitted: it does not fit the square hosted button.
        static void drawHostedStartLogo(HDC dc, const RECT& button, uint32_t fill, uint32_t angleSteps, bool pressed) {
            const int bw = static_cast<int>(button.right - button.left);
            const int bh = static_cast<int>(button.bottom - button.top);
            if (bw < 8 || bh < 8) return;
            gxos::gui::StartLogoLayers logo;
            logo.argb = kStartBtnImg;
            logo.width = static_cast<int>(kStartBtnImgW);
            logo.height = static_cast<int>(kStartBtnImgH);
            logo.rotatingMask = kStartLogoRotatingMask;
            logo.hubXQ8 = kStartLogoHubXQ8;
            logo.hubYQ8 = kStartLogoHubYQ8;
            logo.quarterSineQ14 = kStartLogoQuarterSineQ14;
            // Place the hub on the button centre (pixel-centre coordinates, Q8).
            const int offsetX = (bw * 128 - 128 - kStartLogoHubXQ8 + 128) >> 8;
            const int offsetY = ((bh * 128 - 128 - kStartLogoHubYQ8 + 128) >> 8) + (pressed ? 1 : 0);
            std::vector<uint32_t> frame(static_cast<size_t>(bw) * static_cast<size_t>(bh), 0u);
            gxos::gui::ComposeStartLogoFrame(logo, angleSteps, false, frame.data(), bw, bh,
                offsetX, offsetY, 1, 1, bw - 1, bh - 1, pressed ? 216u : 256u);
            for (uint32_t& pixel : frame) pixel = gxos::gui::StartLogoBlendOverOpaque(pixel, fill & 0x00FFFFFFu);
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = bw;
            info.bmiHeader.biHeight = -bh; // top-down
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            SetDIBitsToDevice(dc, button.left, button.top, static_cast<DWORD>(bw), static_cast<DWORD>(bh),
                0, 0, 0, static_cast<UINT>(bh), frame.data(), &info, DIB_RGB_COLORS);
        }

        // Invalidates only the Start button for a spin frame. Returns false
        // when no painted Start button is known yet (caller repaints fully).
        static bool invalidateHostedStartButton() {
            if (g_startButtonPaintHwnd && IsWindow(g_startButtonPaintHwnd) &&
                g_startButtonClientRect.right > g_startButtonClientRect.left) {
                return InvalidateRect(g_startButtonPaintHwnd, &g_startButtonClientRect, FALSE) != FALSE;
            }
            return false;
        }
#endif

        static const bool kEnableStartMenuIcons = true;
        static const int kStartMenuIconSize = 16;
        static const int kStartMenuRowH = 22;
        static const int kStartMenuRowGap = 4;
        static std::string s_lastLaunchAction;
        static uint64_t s_lastLaunchTicks = 0;

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
#if defined(GXOS_SYSTEM_FONT_DEMO)
        static void drawSystemFontDemo(HDC dc, RECT cr)
        {
            const int panelX = 16;
            const int panelY = 16;
            const int panelW = cr.right > 520 ? 520 : (cr.right - 24);
            const int panelH = 108;
            if (panelW <= 0 || panelH <= 0) return;

            RECT panel{ panelX, panelY, panelX + panelW, panelY + panelH };
            HBRUSH panelBrush = CreateSolidBrush(RGB(22, 26, 36));
            FillRect(dc, &panel, panelBrush);
            DeleteObject(panelBrush);
            FrameRect(dc, &panel, (HBRUSH)GetStockObject(WHITE_BRUSH));

            static const char* kLine1 = "Roboto 12 regular: The quick brown fox jumps over lazy glyphs: g j p q y";
            static const char* kLine2 = "Roboto 12 bold: The quick brown fox jumps over lazy glyphs: g j p q y";
            static const char* kLine3 = "Roboto 12 italic: The quick brown fox jumps over lazy glyphs: g j p q y";
            static const char* kLine4 = "Roboto 9 regular: The quick brown fox jumps over lazy glyphs: g j p q y";

            SystemFont::DrawText(dc, panelX + 10, panelY + 10, kLine1, -1, RGB(236, 240, 248), FontRole::Default);
            SystemFont::DrawText(dc, panelX + 10, panelY + 34, kLine2, -1, RGB(255, 224, 170), FontRole::Title);
            SystemFont::DrawText(dc, panelX + 10, panelY + 58, kLine3, -1, RGB(196, 220, 255), FontRole::Emphasis);
            SystemFont::DrawText(dc, panelX + 10, panelY + 82, kLine4, -1, RGB(210, 214, 222), FontRole::Small);
        }
#endif

        static int measureUiText(const char* text, int len = -1, FontRole role = FontRole::Default)
        {
            return SystemFont::MeasureWidth(role, text, len);
        }

        static int uiTextHeight(FontRole role = FontRole::Default)
        {
            return SystemFont::MeasureHeight(role);
        }

        static int centeredUiTextY(int top, int height, FontRole role = FontRole::Default)
        {
            int lineH = uiTextHeight(role);
            return top + (height > lineH ? (height - lineH) / 2 : 0);
        }

        static void drawUiText(HDC dc, int x, int y, const char* text, int len, COLORREF color, FontRole role = FontRole::Default)
        {
            SystemFont::DrawText(dc, x, y, text, len, color, role);
        }

        static void drawUiText(HDC dc, int x, int y, const std::string& text, COLORREF color, FontRole role = FontRole::Default)
        {
            drawUiText(dc, x, y, text.c_str(), static_cast<int>(text.size()), color, role);
        }

        static void drawStyledText(HDC dc, int x, int y, const DrawTextItem& item)
        {
            const COLORREF color = item.hasColor ? RGB(item.r, item.g, item.b) : RGB(220, 220, 220);
            if (item.fontFamily == 1) {
                BitmapFont::DrawString(dc, x, y, item.text.c_str(), static_cast<int>(item.text.size()), color);
                return;
            }
            const FontWeight weight = item.fontWeight != 0 ? FontWeight::Bold : FontWeight::Regular;
            const FontSlant slant = item.fontSlant != 0 ? FontSlant::Italic : FontSlant::Normal;
            const int fontSize = std::max(1, std::min(72, static_cast<int>(item.fontSize)));
            const BitmapFontFace* face = SystemFont::GetFaceForPixelSize(fontSize, weight, slant);
            SystemFont::DrawTextScaled(dc, x, y, item.text.c_str(), static_cast<int>(item.text.size()), color,
                face, SystemFont::ScalePercentForPixelSize(fontSize));
        }

        static std::vector<std::string> wrapUiTextToWidth(const std::string& text, int maxWidth, FontRole role, size_t maxLines = 3)
        {
            std::vector<std::string> lines;
            if (text.empty() || maxWidth <= 0 || maxLines == 0) return lines;

            size_t pos = 0;
            while (pos < text.size() && lines.size() < maxLines) {
                while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
                if (pos >= text.size()) break;

                std::string line;
                while (pos < text.size()) {
                    size_t wordStart = pos;
                    while (pos < text.size() && !std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
                    std::string word = text.substr(wordStart, pos - wordStart);
                    std::string candidate = line.empty() ? word : line + " " + word;
                    if (measureUiText(candidate.c_str(), static_cast<int>(candidate.size()), role) <= maxWidth) {
                        line = candidate;
                    } else {
                        if (line.empty()) {
                            std::string piece;
                            for (char ch : word) {
                                std::string next = piece + ch;
                                if (!piece.empty() && measureUiText(next.c_str(), static_cast<int>(next.size()), role) > maxWidth) {
                                    lines.push_back(piece);
                                    piece.clear();
                                    if (lines.size() >= maxLines) return lines;
                                }
                                piece.push_back(ch);
                            }
                            line = piece;
                        } else {
                            pos = wordStart;
                        }
                        break;
                    }
                    while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
                    if (pos >= text.size()) break;
                }
                if (!line.empty()) lines.push_back(line);
            }

            return lines;
        }

        static int wrappedUiTextHeight(const std::vector<std::string>& lines, FontRole role)
        {
            if (lines.empty()) return 0;
            return static_cast<int>(lines.size()) * uiTextHeight(role);
        }
#endif

        static bool isAppModelDemoAppLabel(const std::string& label) {
            return label == "App Model Demo" ||
                label == "AppModel" ||
                label == "Native App Debug Viewer" ||
                label == "Hello World" ||
                label == "Resource Viewer" ||
                label == "HelloWorld ELF" ||
                label == "Future GXApp Package";
        }

        static void logCompositorList(const char* label, const std::vector<std::string>& items) {
            Logger::write(LogLevel::Info, std::string("Compositor ") + label + " count=" + std::to_string(items.size()));
            for (const auto& item : items) {
                Logger::write(LogLevel::Info, std::string("  ") + label + ": " + item);
            }
        }

        static bool hasListItem(const std::vector<std::string>& items, const std::string& value) {
            return std::find(items.begin(), items.end(), value) != items.end();
        }

        static bool namesEquivalent(const std::string& a, const std::string& b) {
            if (a == b) return true;
            return (a == "AppModel" && b == "App Model Demo") || (a == "App Model Demo" && b == "AppModel");
        }

        static bool hasEquivalentListItem(const std::vector<std::string>& items, const std::string& value) {
            for (const auto& item : items) {
                if (namesEquivalent(item, value)) return true;
            }
            return false;
        }

        static bool startsWithText(const std::string& value, const char* prefix) {
            if (!prefix) return false;
            size_t prefixLen = std::strlen(prefix);
            return value.size() >= prefixLen && value.compare(0, prefixLen, prefix) == 0;
        }

        static std::string desktopLayoutKey(const DesktopItem& item) {
            if (item.kind == DesktopItemKind::SystemObject) return item.action;
            if (item.kind == DesktopItemKind::FilesystemEntry) return std::string(item.isDirectory ? "desktop-folder:" : "desktop-file:") + item.path;
            if (item.kind == DesktopItemKind::Shortcut && item.shortcutType == "App" && !item.targetAppId.empty()) return std::string("shortcut:app:") + item.targetAppId;
            if (item.kind == DesktopItemKind::Shortcut && (item.shortcutType == "File" || item.shortcutType == "Folder") && !item.path.empty()) return std::string("shortcut:") + (item.shortcutType == "Folder" ? "folder:" : "file:") + item.path;
            return item.action;
        }

        static std::string appShortcutLayoutKey(const std::string& appId) {
            return std::string("shortcut:app:") + appId;
        }

        static std::string filesystemShortcutLayoutKey(const std::string& shortcutType, const std::string& targetPath) {
            return std::string("shortcut:") + (shortcutType == "Folder" ? "folder:" : "file:") + targetPath;
        }

        static bool desktopFolderRenameable(const DesktopItem& item) {
            return item.kind == DesktopItemKind::FilesystemEntry && item.isDirectory && !item.path.empty();
        }

        static size_t desktopFolderRenameMaxLength() {
            return 127;
        }

        static bool isDesktopFolderRootPath(const std::string& path);

        struct DesktopGridMetrics {
            int margin{20};
            int iconW{56};
            int iconH{56};
            int cellW{84};
            int cellH{94};
            int labelMaxLines{3};
            int workX{0};
            int workY{0};
            int workW{1024};
            int workH{728};
        };

        struct DesktopCellRect {
            int left;
            int top;
            int right;
            int bottom;
        };

        static DesktopGridMetrics desktopGridMetrics() {
            DesktopGridMetrics metrics;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            const bool syntheticExtendDesktop = hostedSyntheticDualMonitorEnabled();
            if (Compositor::hostedDesktopUsesCompactIconLayout()) {
                metrics.iconW = 40;
                metrics.iconH = 40;
                metrics.cellW = 72;
                metrics.cellH = 82;
                metrics.labelMaxLines = 2;
            }
            if (syntheticExtendDesktop) {
                // Synthetic extend keeps desktop icons in virtual desktop coordinates so they
                // render and hit-test consistently from either viewport.
                metrics.workX = 0;
                metrics.workY = 0;
                metrics.workW = 3840;
                metrics.workH = 1080;
            } else {
                RECT cr{0, 0, 1024, 768};
                if (Compositor::g_hwnd) GetClientRect(Compositor::g_hwnd, &cr);
                WorkRect work = desktopWorkAreaForBounds(static_cast<int>(cr.right - cr.left), static_cast<int>(cr.bottom - cr.top));
                metrics.workX = work.left;
                metrics.workY = work.top;
                metrics.workW = std::max(1, work.right - work.left);
                metrics.workH = std::max(1, work.bottom - work.top);
            }
#else
            if (Compositor::g_videoBackend) {
                WorkRect work = desktopWorkAreaForBounds(Compositor::g_videoBackend->getWidth(), Compositor::g_videoBackend->getHeight());
                metrics.workX = work.left;
                metrics.workY = work.top;
                metrics.workW = std::max(1, work.right - work.left);
                metrics.workH = std::max(1, work.bottom - work.top);
            }
#endif
            return metrics;
        }

        static DesktopCellRect desktopCellRect(int x, int y, const DesktopGridMetrics& metrics) {
            return { x, y, x + metrics.cellW, y + metrics.cellH };
        }

        static int desktopIconTopPadding(const DesktopGridMetrics& metrics) {
            return metrics.iconH <= 40 ? 4 : 6;
        }

        static int desktopIconLabelPadding(const DesktopGridMetrics& metrics) {
            return metrics.iconH <= 40 ? 4 : 5;
        }

        static int desktopIconCellHeightForItem(const DesktopItem& item, const DesktopGridMetrics& metrics) {
            const int labelMaxW = std::max(1, metrics.cellW - 8);
            const auto labelLines = wrapUiTextToWidth(item.label, labelMaxW, FontRole::Small, static_cast<size_t>(std::max(1, metrics.labelMaxLines)));
            const int labelH = std::max(uiTextHeight(FontRole::Small), wrappedUiTextHeight(labelLines, FontRole::Small));
            return desktopIconTopPadding(metrics) + metrics.iconH + desktopIconLabelPadding(metrics) + labelH;
        }

        static bool desktopRectsOverlap(const DesktopCellRect& a, const DesktopCellRect& b) {
            return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
        }

        static bool findNextAvailableDesktopIconPosition(const std::vector<DesktopItem>& items, const std::string& ignoreKey, int& outX, int& outY) {
            const DesktopGridMetrics metrics = desktopGridMetrics();
            std::vector<DesktopCellRect> occupied;
            for (const auto& item : items) {
                if (item.ix < 0 || item.iy < 0) continue;
                if (!ignoreKey.empty() && desktopLayoutKey(item) == ignoreKey) continue;
                occupied.push_back(desktopCellRect(item.ix, item.iy, metrics));
            }

            const int columns = std::max(1, (metrics.workW - metrics.margin) / metrics.cellW);
            const int rows = std::max(1, (metrics.workH - metrics.margin) / metrics.cellH);
            Logger::write(LogLevel::Info, "Desktop icon slot allocation: occupied=" + std::to_string(occupied.size()) +
                " columns=" + std::to_string(columns) + " rows=" + std::to_string(rows));

            for (int row = 0; row < rows; ++row) {
                for (int col = 0; col < columns; ++col) {
                    int x = metrics.workX + metrics.margin + col * metrics.cellW;
                    int y = metrics.workY + metrics.margin + row * metrics.cellH;
                    DesktopCellRect candidate = desktopCellRect(x, y, metrics);
                    bool collides = false;
                    for (const auto& rect : occupied) {
                        if (desktopRectsOverlap(candidate, rect)) {
                            collides = true;
                            break;
                        }
                    }
                    if (!collides) {
                        outX = x;
                        outY = y;
                        Logger::write(LogLevel::Info, "Desktop icon slot selected: x=" + std::to_string(outX) + " y=" + std::to_string(outY));
                        return true;
                    }
                }
            }

            outX = metrics.workX + metrics.margin;
            outY = metrics.workY + metrics.margin;
            Logger::write(LogLevel::Warn, "Desktop icon slot allocation fallback: no free grid slot");
            return false;
        }

        static bool clampDesktopIconPosition(int& x, int& y) {
            const DesktopGridMetrics metrics = desktopGridMetrics();
            int minX = metrics.workX + metrics.margin;
            int minY = metrics.workY + metrics.margin;
            int maxX = metrics.workX + metrics.workW - metrics.cellW;
            int maxY = metrics.workY + metrics.workH - metrics.cellH;
            if (maxX < minX) maxX = metrics.workX;
            if (maxY < minY) maxY = metrics.workY;
            int oldX = x;
            int oldY = y;
            x = std::max(minX, std::min(x, maxX));
            y = std::max(minY, std::min(y, maxY));
            return x != oldX || y != oldY;
        }

        static void upsertDesktopIconPosition(std::vector<DesktopIconPos>& positions, const std::string& key, int x, int y) {
            for (auto& pos : positions) {
                if (pos.name == key) {
                    pos.x = x;
                    pos.y = y;
                    return;
                }
            }
            DesktopIconPos pos;
            pos.name = key;
            pos.x = x;
            pos.y = y;
            positions.push_back(pos);
        }

        static void arrangeDesktopIconsInGrid(std::vector<DesktopItem>& items) {
            for (auto& item : items) {
                item.ix = -1;
                item.iy = -1;
            }
            for (auto& item : items) {
                int x = 20;
                int y = 20;
                findNextAvailableDesktopIconPosition(items, desktopLayoutKey(item), x, y);
                item.ix = x;
                item.iy = y;
            }
        }

        static const RegisteredDesktopApp* findDesktopAppByNameOrId(const std::string& value) {
            const apps::LaunchTarget resolved = DesktopService::ResolveLaunchTarget(value);
            if (!resolved.appId.empty()) {
                for (const auto& app : DesktopService::GetRegisteredApps()) {
                    if (app.id == resolved.appId) return &app;
                }
            }
            for (const auto& app : DesktopService::GetRegisteredApps()) {
                if (app.id == value) return &app;
            }
            return nullptr;
        }

        static DesktopItem makeSystemDesktopItem(DesktopSystemObjectKind kind, const char* label, const char* action, const char* iconName) {
            DesktopItem item;
            item.kind = DesktopItemKind::SystemObject;
            item.systemObject = kind;
            item.label = label;
            item.action = action;
            item.iconName = iconName;
            item.removable = false;
            item.pinned = true;
            Logger::write(LogLevel::Info, std::string("Desktop system icon created: ") + item.action + " label=" + item.label + " icon=" + item.iconName);
            return item;
        }

        static std::string desktopEntryIconName(const DesktopFolderEntry& entry) {
            apps::ExplorerFileEntry explorerEntry;
            explorerEntry.name = entry.name;
            explorerEntry.fullPath = entry.virtualPath;
            explorerEntry.kind = entry.isDirectory ? apps::ExplorerEntryKind::Directory : apps::ExplorerEntryKind::File;
            explorerEntry.size = entry.size;
            return apps::FileIconProvider::logicalIconNameForEntry(explorerEntry);
        }

        static DesktopItem makeFilesystemDesktopItem(const DesktopFolderEntry& entry) {
            DesktopItem item;
            item.kind = DesktopItemKind::FilesystemEntry;
            item.label = entry.name;
            item.path = entry.virtualPath;
            item.action = std::string(entry.isDirectory ? "desktop-folder:" : "desktop-file:") + entry.virtualPath;
            item.iconName = desktopEntryIconName(entry);
            item.isDirectory = entry.isDirectory;
            item.removable = true;
            Logger::write(LogLevel::Info, std::string("Desktop filesystem icon created: ") + item.action + " icon=" + item.iconName);
            return item;
        }

        static bool appendSystemDesktopItemIfEnabled(std::vector<DesktopItem>& items, std::vector<std::string>& seenLayoutKeys, bool enabled, DesktopSystemObjectKind kind, const char* label, const char* action, const char* iconName) {
            Logger::write(LogLevel::Info, std::string("Desktop system icon visibility: ") + action + " enabled=" + (enabled ? "true" : "false"));
            if (!enabled) {
                Logger::write(LogLevel::Info, std::string("Desktop system icon skipped by setting: ") + action);
                return false;
            }
            DesktopItem item = makeSystemDesktopItem(kind, label, action, iconName);
            const std::string layoutKey = desktopLayoutKey(item);
            if (hasListItem(seenLayoutKeys, layoutKey)) {
                Logger::write(LogLevel::Info, std::string("Desktop system icon skipped duplicate layout key: ") + layoutKey);
                return false;
            }
            seenLayoutKeys.push_back(layoutKey);
            items.push_back(item);
            return true;
        }

        static std::string hostedRecentProgramDisplayName(const std::string& value) {
            if (value.empty()) return std::string();
            if (const apps::BuiltInAppMetadata* metadata = apps::FindBuiltInAppMetadataByIdentity(value.c_str())) {
                if (metadata->displayName && metadata->displayName[0]) return metadata->displayName;
            }
            if (const apps::BuiltInAppMetadata* metadata = apps::FindBuiltInAppMetadataByKnownAlias(value.c_str())) {
                if (metadata->displayName && metadata->displayName[0]) return metadata->displayName;
            }
            const RegisteredDesktopApp* app = findDesktopAppByNameOrId(value);
            if (app && !app->displayName.empty()) return app->displayName;
            return std::string();
        }

        static void refreshStartMenuPinnedRecentFromConfig(const DesktopConfigData& cfg, std::vector<std::string>& items) {
            items.clear();
            for (size_t i = 0; i < cfg.recent.size(); ++i) {
                const std::string& recent = cfg.recent[i];
                const std::string appId = i < cfg.recentAppIds.size() ? cfg.recentAppIds[i] : std::string();
                const apps::LaunchTarget target = DesktopService::ResolveLaunchTarget(appId.empty() ? recent : appId);
                const std::string displayName = target.type == apps::LaunchTargetType::Unknown || target.diagnosticStatus == "ambiguous"
                    ? std::string()
                    : (!target.displayName.empty() ? target.displayName : hostedRecentProgramDisplayName(recent));
                if (displayName.empty()) {
                    Logger::write(LogLevel::Info, "Compositor start menu skipped missing recent program: " + recent + (appId.empty() ? std::string() : " appId=" + appId));
                    continue;
                }
                if (!hasEquivalentListItem(items, displayName)) items.push_back(displayName);
            }
            if (items.size() > 10) items.resize(10);
            logCompositorList("start menu recent", items);
        }

        static void refreshStartMenuPinnedRecentTargetIds(const std::vector<std::string>& labels, std::vector<std::string>& ids) {
            ids.clear();
            ids.reserve(labels.size());
            for (const std::string& label : labels) {
                std::string storedAppId;
                for (const PinnedItem& item : DesktopService::GetPinned()) {
                    if (item.name == label && !item.appId.empty()) { storedAppId = item.appId; break; }
                }
                if (storedAppId.empty()) {
                    for (const RecentProgramEntry& entry : DesktopService::GetRecentPrograms()) {
                        if (entry.name == label && !entry.appId.empty()) { storedAppId = entry.appId; break; }
                    }
                }
                if (!storedAppId.empty()) {
                    // Keep the original identity even if that registration has
                    // disappeared since it was persisted. Dispatch by the stale
                    // ID will fail closed instead of rebinding the label.
                    ids.push_back(storedAppId);
                    continue;
                }
                const apps::LaunchTarget target = DesktopService::ResolveLaunchTarget(label);
                ids.push_back(target.type == apps::LaunchTargetType::Unknown || target.diagnosticStatus == "ambiguous"
                    ? std::string() : target.appId);
            }
        }

        static void synchronizeStoredAppIds(DesktopConfigData& cfg) {
            const auto appIdForLabel = [](const std::string& label) {
                for (const PinnedItem& item : DesktopService::GetPinned()) {
                    if (item.name == label) return item.appId;
                }
                for (const RecentProgramEntry& entry : DesktopService::GetRecentPrograms()) {
                    if (entry.name == label) return entry.appId;
                }
                const apps::LaunchTarget target = DesktopService::ResolveLaunchTarget(label);
                return target.type == apps::LaunchTargetType::Unknown || target.diagnosticStatus == "ambiguous"
                    ? std::string() : target.appId;
            };

            std::vector<std::string> pinnedIds;
            pinnedIds.reserve(cfg.pinned.size());
            for (size_t i = 0; i < cfg.pinned.size(); ++i) {
                const std::string existingId = i < cfg.pinnedAppIds.size() ? cfg.pinnedAppIds[i] : std::string();
                pinnedIds.push_back(existingId.empty() ? appIdForLabel(cfg.pinned[i]) : existingId);
            }
            cfg.pinnedAppIds = std::move(pinnedIds);

            std::vector<std::string> recentIds;
            recentIds.reserve(cfg.recent.size());
            for (size_t i = 0; i < cfg.recent.size(); ++i) {
                const std::string existingId = i < cfg.recentAppIds.size() ? cfg.recentAppIds[i] : std::string();
                recentIds.push_back(existingId.empty() ? appIdForLabel(cfg.recent[i]) : existingId);
            }
            cfg.recentAppIds = std::move(recentIds);
        }

        static std::string startMenuActionAt(const std::vector<std::string>& labels, const std::vector<std::string>& targetIds, int index) {
            if (index < 0 || index >= static_cast<int>(labels.size())) return std::string();
            if (index < static_cast<int>(targetIds.size()) && !targetIds[index].empty()) return targetIds[index];
            return labels[index];
        }

        static std::string startMenuCanonicalAppIdAt(const std::vector<std::string>& labels,
                                                     const std::vector<std::string>& targetIds,
                                                     int index) {
            if (index < 0 || index >= static_cast<int>(labels.size()) ||
                index >= static_cast<int>(targetIds.size())) return std::string();
            return targetIds[index];
        }

        static const char* kHostedTrashPath = "/Trash";
        static const char* kHostedTrashInfoSuffix = ".trashinfo";

        static bool endsWithText(const std::string& value, const char* suffix) {
            if (!suffix) return false;
            size_t suffixLen = std::strlen(suffix);
            return value.size() >= suffixLen && value.compare(value.size() - suffixLen, suffixLen, suffix) == 0;
        }

        static std::string normalizeHostedVirtualPath(const std::string& path) {
            std::string normalized = path.empty() ? "/" : path;
            std::replace(normalized.begin(), normalized.end(), '\\', '/');
            std::filesystem::path virtualPath(normalized);
            if (virtualPath.is_relative()) virtualPath = std::filesystem::path("/") / virtualPath;
            std::string out = virtualPath.lexically_normal().generic_string();
            if (out.empty()) out = "/";
            if (out.front() != '/') out.insert(out.begin(), '/');
            return out;
        }

        static bool isDesktopFolderPath(const std::string& path) {
            const std::string normalized = normalizeHostedVirtualPath(path);
            return normalized == "/Desktop" || startsWithText(normalized, "/Desktop/");
        }

        static bool isDesktopFolderRootPath(const std::string& path) {
            return normalizeHostedVirtualPath(path) == normalizeHostedVirtualPath(DesktopFolderResolver::VirtualPath());
        }

        static std::string hostedDesktopRootPath() {
            return normalizeHostedVirtualPath(DesktopFolderResolver::VirtualPath());
        }

        static bool hostedDesktopIsWithinLiveRoot(const std::string& path) {
            const std::string normalized = normalizeHostedVirtualPath(path);
            const std::string root = hostedDesktopRootPath();
            const std::string rootPrefix = root + "/";
            return normalized == root || startsWithText(normalized, rootPrefix.c_str());
        }

        static std::string basenameForVirtualPath(const std::string& path) {
            const std::string normalized = normalizeHostedVirtualPath(path);
            if (normalized == "/") return "Root";
            size_t slash = normalized.find_last_of('/');
            if (slash == std::string::npos || slash + 1 >= normalized.size()) return normalized;
            return normalized.substr(slash + 1);
        }

        static std::filesystem::path hostedRootPath() {
            return std::filesystem::current_path();
        }

        static std::filesystem::path hostedPathForVirtual(const std::string& path) {
            std::string normalized = normalizeHostedVirtualPath(path);
            if (normalized == "/") return hostedRootPath();
            return hostedRootPath() / std::filesystem::path(normalized.substr(1));
        }

        static size_t hostedTrashItemCount() {
            std::error_code error;
            std::filesystem::path trashPath = hostedPathForVirtual(kHostedTrashPath);
            if (!std::filesystem::exists(trashPath, error) || error) return 0;
            size_t count = 0;
            for (const auto& entry : std::filesystem::directory_iterator(trashPath, error)) {
                if (error) break;
                std::string name = entry.path().filename().generic_string();
                if (endsWithText(name, kHostedTrashInfoSuffix)) continue;
                ++count;
            }
            return count;
        }

        static std::string hostedTrashIconLogicalName() {
            return hostedTrashItemCount() > 0 ? "trash.full" : "trash.empty";
        }

        static void mergeVisibleAppEntry(std::vector<std::string>& target, const std::string& value, const char* sourceLabel, bool visiblePreferred) {
            if (value.empty()) {
                Logger::write(LogLevel::Info, std::string("Compositor skip empty visible entry from ") + sourceLabel);
                return;
            }
            if (hasEquivalentListItem(target, value)) {
                Logger::write(LogLevel::Info, std::string("Compositor skip already present from ") + sourceLabel + ": " + value);
                return;
            }
            target.push_back(value);
            Logger::write(LogLevel::Info, std::string("Compositor include ") + (visiblePreferred ? "desktop/start " : "list ") + "entry from " + sourceLabel + ": " + value);
        }

        static const apps::BuiltInAppMetadata* hostedBuiltInMetadataForIdentity(const std::string& identity) {
            const apps::BuiltInAppMetadata* metadata = apps::FindBuiltInAppMetadataByIdentity(identity.c_str());
            if (!metadata || !apps::IsBuiltInAppAvailableInHosted(*metadata)) return nullptr;
            return metadata;
        }

        static const apps::BuiltInAppMetadata* hostedBuiltInMetadataForRegisteredApp(const RegisteredDesktopApp* app) {
            if (!app) return nullptr;
            const apps::BuiltInAppMetadata* metadata = hostedBuiltInMetadataForIdentity(app->id);
            if (metadata) return metadata;
            metadata = hostedBuiltInMetadataForIdentity(app->displayName);
            if (metadata) return metadata;
            return hostedBuiltInMetadataForIdentity(app->launchName);
        }

        static const apps::BuiltInAppMetadata* hostedBuiltInMetadataForLabel(const std::string& label) {
            // Shared built-in metadata is display/identity-only here; launch still
            // goes through DesktopService and the existing dispatch branches.
            const RegisteredDesktopApp* app = findDesktopAppByNameOrId(label);
            const apps::BuiltInAppMetadata* metadata = hostedBuiltInMetadataForRegisteredApp(app);
            if (metadata) return metadata;
            return hostedBuiltInMetadataForIdentity(label);
        }

        static std::string hostedBuiltInIconKeyForLabel(const std::string& label) {
            const apps::BuiltInAppMetadata* metadata = hostedBuiltInMetadataForLabel(label);
            if (metadata && metadata->iconKey) return metadata->iconKey;
            return std::string();
        }

        static std::string startMenuLogicalIconName(const std::string& label) {
            if (label == "Trash") return hostedTrashIconLogicalName();
            const RegisteredDesktopApp* registeredApp = findDesktopAppByNameOrId(label);
            if (registeredApp && !registeredApp->icon.empty()) return registeredApp->icon;
            const std::string builtInIcon = hostedBuiltInIconKeyForLabel(label);
            if (!builtInIcon.empty()) return builtInIcon;
            if (label == "Files" || label == "File Explorer" || label == "FileManager" || label == "File Manager") return "app.files";
            if (label == "Computer" || label == "This System" || label == "Computer Files" || label == "ComputerFiles") return "place.computer";
            if (label == "Documents" || label == "Recent Docs") return "place.documents";
            if (label == "Pictures") return "place.pictures";
            if (label == "Music") return "place.music";
            if (label == "Network") return "place.network";
            if (label == "Task Manager") return "app.taskmanager";
            if (label == "Control Panel" || label == "System Settings") return "app.controlpanel";
            if (label == "Display Options" || label == "Display Settings" || label == "Desktop Background" || label == "Wallpaper" || label == "Settings") return "app.settings";
            if (isAppModelDemoAppLabel(label)) return "app.generic";
            return "app.generic";
        }

        static COLORREF startMenuFallbackIconColor(const std::string& label) {
            const apps::BuiltInAppMetadata* metadata = hostedBuiltInMetadataForLabel(label);
            if (metadata && metadata->kernelIconColor != 0) {
                return RGB((metadata->kernelIconColor >> 16) & 0xFF, (metadata->kernelIconColor >> 8) & 0xFF, metadata->kernelIconColor & 0xFF);
            }
            if (label == "Calculator" || label == "Clock") return RGB(70, 140, 200);
            if (label == "Notepad" || label == "Console") return RGB(120, 180, 80);
            if (label == "Trash") return RGB(150, 150, 160);
            if (label == "Paint") return RGB(200, 120, 60);
            if (label == "ImageViewer" || label == "Image Viewer") return RGB(200, 120, 60);
            if (label == "guideXOS Navigator") return RGB(70, 120, 190);
            if (label == "TaskManager" || label == "Task Manager") return RGB(180, 70, 70);
            if (label == "DiskManager" || label == "ControlPanel" || label == "Control Panel" || label == "Settings") return RGB(140, 90, 180);
            if (isAppModelDemoAppLabel(label)) return RGB(85, 135, 210);
            if (label == "Files" || label == "File Explorer" || label == "FileExplorer" || label == "Computer" || label == "Computer Files" || label == "ComputerFiles" || label == "Documents" || label == "Recent Docs") return RGB(200, 180, 60);
            if (label == "Network") return RGB(80, 150, 180);
            return RGB(90, 100, 120);
        }

        static uint32_t startMenuFallbackIconColor32(const std::string& label) {
            COLORREF color = startMenuFallbackIconColor(label);
            return (static_cast<uint32_t>(GetRValue(color)) << 16) |
                (static_cast<uint32_t>(GetGValue(color)) << 8) |
                static_cast<uint32_t>(GetBValue(color));
        }

        static void drawStartMenuFallbackIcon(HDC dc, const RECT& iconRect, const std::string& label) {
            HBRUSH iconBrush = CreateSolidBrush(startMenuFallbackIconColor(label));
            FillRect(dc, &iconRect, iconBrush);
            DeleteObject(iconBrush);
            FrameRect(dc, &iconRect, (HBRUSH)GetStockObject(WHITE_BRUSH));
        }

        static bool drawStartMenuIcon(HDC dc, const RECT& rowRect, const std::string& label, int& textX) {
            RECT iconRect{ rowRect.left + 4, rowRect.top + ((rowRect.bottom - rowRect.top) - kStartMenuIconSize) / 2,
                rowRect.left + 4 + kStartMenuIconSize, rowRect.top + ((rowRect.bottom - rowRect.top) - kStartMenuIconSize) / 2 + kStartMenuIconSize };
            textX = iconRect.right + 6;

            if (!kEnableStartMenuIcons) {
                drawStartMenuFallbackIcon(dc, iconRect, label);
                return false;
            }

            ImagePtr icon;
            try {
                icon = IconThemeManager::Instance().LoadIcon(startMenuLogicalIconName(label), kStartMenuIconSize);
            }
            catch (...) {
                icon.reset();
            }

            if (!icon || !icon->isValid()) {
                drawStartMenuFallbackIcon(dc, iconRect, label);
                return false;
            }

            ImageRenderer::DrawImage(dc, icon, iconRect.left, iconRect.top, kStartMenuIconSize, kStartMenuIconSize);
            return true;
        }

        struct StartMenuRightColumnShortcut {
            const char* label;
            const char* action;
        };

        static const std::array<StartMenuRightColumnShortcut, 7> kStartMenuRightColumnShortcuts = {{
            { "Computer", "Computer" },
            { "Documents", "Documents" },
            { "Pictures", "Pictures" },
            { "Music", "Music" },
            { "Network", "Network" },
            { "Control Panel", "Control Panel" },
            { "Settings", "Settings" }
        }};

        static void logStartMenuLaunchTargetShadowDiagnostic(const std::string& originalLegacyDispatch);

        bool Compositor::handleStartMenuLeftClick(int mx, int my) {
            if (!Compositor::g_startMenuVisible) return false;

            const int leftColW = 260;
            const int rowH = kStartMenuRowH;
            const int btnY = Compositor::g_startMenuRect.bottom - 30;

            if (mx < Compositor::g_startMenuRect.left || mx > Compositor::g_startMenuRect.right || my < Compositor::g_startMenuRect.top || my > Compositor::g_startMenuRect.bottom) {
                Compositor::g_startMenuVisible = false;
                Compositor::requestRepaint();
                return false;
            }

            RECT allProgBtn{ Compositor::g_startMenuRect.left + 6, btnY, Compositor::g_startMenuRect.left + leftColW - 6, btnY + 24 };
            if (mx >= allProgBtn.left && mx <= allProgBtn.right && my >= allProgBtn.top && my <= allProgBtn.bottom) {
                Compositor::g_startMenuAllProgs = !Compositor::g_startMenuAllProgs;
                Compositor::g_startMenuSel = 0;
                Compositor::g_startMenuScroll = 0;
                Compositor::requestRepaint();
                return true;
            }

            const int shutdownBtnW = 80;
            const int shutdownBtnH = 24;
            RECT shutdownBtn{ Compositor::g_startMenuRect.right - shutdownBtnW - 30, btnY, Compositor::g_startMenuRect.right - 30, btnY + shutdownBtnH };
            if (mx >= shutdownBtn.left && mx <= shutdownBtn.right && my >= shutdownBtn.top && my <= shutdownBtn.bottom) {
                std::cout << "[Compositor] Shutdown button clicked!" << std::endl;
                Logger::write(LogLevel::Info, "Shutdown requested from Start Menu");
                apps::ShutdownDialog::Launch();
                Compositor::g_startMenuVisible = false;
                Compositor::requestRepaint();
                return true;
            }

            int rcX = Compositor::g_startMenuRect.left + leftColW + 4;
            int rcY = Compositor::g_startMenuRect.top + 6;
            for (const auto& shortcut : kStartMenuRightColumnShortcuts) {
                RECT rc{ rcX, rcY, Compositor::g_startMenuRect.right - 6, rcY + rowH };
                if (mx >= rc.left && mx <= rc.right && my >= rc.top && my <= rc.bottom) {
                    logStartMenuLaunchTargetShadowDiagnostic(shortcut.action);
                    Compositor::launchAction(shortcut.action);
                    Compositor::g_startMenuVisible = false;
                    Compositor::requestRepaint();
                    return true;
                }
                rcY += rowH + kStartMenuRowGap;
            }

            int listTop = Compositor::g_startMenuRect.top + 4;
            int listBottom = btnY - 4;
            if (mx >= Compositor::g_startMenuRect.left && mx <= Compositor::g_startMenuRect.left + leftColW && my >= listTop && my <= listBottom) {
                int idx = (my - listTop) / rowH + Compositor::g_startMenuScroll;
                int itemCount = Compositor::g_startMenuAllProgs ? (int)Compositor::g_startMenuAllProgsSorted.size() : (int)Compositor::g_startMenuPinnedRecent.size();
                if (idx >= 0 && idx < itemCount) {
                    uint64_t now = nowMs();
                    if (Compositor::g_lastItemIndex == idx && (now - Compositor::g_lastItemClickTicks) < 450) {
                        std::string action = Compositor::g_startMenuAllProgs
                            ? startMenuActionAt(Compositor::g_startMenuAllProgsSorted, Compositor::g_startMenuAllProgsTargetIds, idx)
                            : startMenuActionAt(Compositor::g_startMenuPinnedRecent, Compositor::g_startMenuPinnedRecentTargetIds, idx);
                        logStartMenuLaunchTargetShadowDiagnostic(action);
                        Compositor::launchAction(action);
                        Compositor::g_startMenuVisible = false;
                    } else {
                        Compositor::g_lastItemIndex = idx;
                        Compositor::g_lastItemClickTicks = now;
                        Compositor::g_startMenuSel = idx;
                    }
                    Compositor::requestRepaint();
                    return true;
                }
            }

            Compositor::g_startMenuVisible = false;
            Compositor::requestRepaint();
            return false;
        }

        static bool drawDesktopThemedIcon(HDC dc, const RECT& iconRect, const DesktopItem& item) {
            try {
                const std::string logicalIcon = item.iconName.empty() ? startMenuLogicalIconName(item.label) : item.iconName;
                ImagePtr icon = IconThemeManager::Instance().LoadIcon(logicalIcon, iconRect.right - iconRect.left);
                if (!icon || !icon->isValid()) return false;
                ImageRenderer::DrawImage(dc, icon, iconRect.left, iconRect.top, iconRect.right - iconRect.left, iconRect.bottom - iconRect.top);
                return true;
            }
            catch (...) {
                return false;
            }
        }

        static const apps::BuiltInAppMetadata* hostedBuiltInMetadataForShortcut(const DesktopShortcutRec& shortcut, const RegisteredDesktopApp* app) {
            const apps::BuiltInAppMetadata* metadata = hostedBuiltInMetadataForRegisteredApp(app);
            if (metadata) return metadata;
            metadata = hostedBuiltInMetadataForIdentity(shortcut.targetAppId);
            if (metadata) return metadata;
            return hostedBuiltInMetadataForIdentity(shortcut.label);
        }

        static DesktopItem makeAppShortcutDesktopItem(const DesktopShortcutRec& shortcut) {
            DesktopItem item;
            item.kind = DesktopItemKind::Shortcut;
            item.shortcutType = shortcut.shortcutType.empty() ? "App" : shortcut.shortcutType;
            item.targetAppId = shortcut.targetAppId;
            item.action = appShortcutLayoutKey(shortcut.targetAppId);
            const RegisteredDesktopApp* app = findDesktopAppByNameOrId(shortcut.targetAppId);
            const apps::BuiltInAppMetadata* metadata = hostedBuiltInMetadataForShortcut(shortcut, app);
            item.label = app && !app->displayName.empty() ? app->displayName : shortcut.label;
            if (item.label.empty() && metadata && metadata->displayName) item.label = metadata->displayName;
            if (item.label.empty()) item.label = shortcut.targetAppId;
            item.iconName = app && !app->icon.empty() ? app->icon : shortcut.iconName;
            if (item.iconName.empty() && metadata && metadata->iconKey) item.iconName = metadata->iconKey;
            if (item.iconName.empty()) item.iconName = startMenuLogicalIconName(item.label);
            item.removable = true;
            item.pinned = true;
            Logger::write(LogLevel::Info, std::string("Desktop shortcut loaded: type=") + item.shortcutType +
                " targetAppId=" + item.targetAppId + " label=" + item.label + " icon=" + item.iconName);
            return item;
        }

        static DesktopItem makeFilesystemShortcutDesktopItem(const DesktopShortcutRec& shortcut) {
            DesktopItem item;
            item.kind = DesktopItemKind::Shortcut;
            item.shortcutType = shortcut.shortcutType == "Folder" ? "Folder" : "File";
            item.path = normalizeHostedVirtualPath(shortcut.targetPath);
            item.isDirectory = item.shortcutType == "Folder";
            item.action = filesystemShortcutLayoutKey(item.shortcutType, item.path);
            item.label = shortcut.label.empty() ? basenameForVirtualPath(item.path) : shortcut.label;
            item.iconName = shortcut.iconName;
            if (item.iconName.empty()) {
                apps::ExplorerFileEntry entry;
                entry.name = item.label;
                entry.fullPath = item.path;
                entry.kind = item.isDirectory ? apps::ExplorerEntryKind::Directory : apps::ExplorerEntryKind::File;
                item.iconName = apps::FileIconProvider::logicalIconNameForEntry(entry);
            }
            item.removable = true;
            item.pinned = true;
            Logger::write(LogLevel::Info, "Desktop shortcut loaded: type=" + item.shortcutType +
                " targetPath=" + item.path + " label=" + item.label + " icon=" + item.iconName);
            return item;
        }

        static std::string packMousePayload(int x, int y, int button, const std::string& action, uint64_t ownerPid, uint64_t windowId = 0) {
            std::string payload = std::to_string(x) + "|" + std::to_string(y) + "|" + std::to_string(button) + "|" + action;
#ifdef GX_ENABLE_EXPERIMENTAL_NATIVE_ELF_EXECUTION
            if (windowId != 0 && gxos::apps::NativeAppProcessTable::IsNativeProcessId(ownerPid)) {
                payload += "|0|" + std::to_string(windowId);
            }
#else
            (void)ownerPid;
            (void)windowId;
#endif
            return payload;
        }

        std::string Compositor::packMousePayloadForTarget(int x, int y, int button, const std::string& action, uint64_t ownerPid, uint64_t windowId) {
            int appX = x;
            int appY = y;
            if (windowId != 0) {
                std::lock_guard<std::mutex> lk(g_lock);
                auto it = g_windows.find(windowId);
                if (it != g_windows.end()) {
                    const DesktopTheme& theme = GetCurrentDesktopTheme();
                    const int titleBarH = theme.titleBarHeight;
                    appX = x - it->second.x;
                    appY = y - it->second.y - titleBarH;
                }
            }
            return packMousePayload(appX, appY, button, action, ownerPid, windowId);
        }

        void Compositor::refreshDesktopItems( ) {
            Logger::write(LogLevel::Info, std::string("Compositor refreshDesktopItems input pinned=") + std::to_string(g_cfg.pinned.size()) + " recent=" + std::to_string(g_cfg.recent.size()));
            std::set<std::string> selectedActions;
            for (int idx : g_selectedDesktopIconIndices) {
                if (idx >= 0 && idx < (int)g_items.size( )) selectedActions.insert(g_items[idx].action);
            }

            refreshStartMenuPinnedRecentFromConfig(g_cfg, g_startMenuPinnedRecent);
            refreshStartMenuPinnedRecentTargetIds(g_startMenuPinnedRecent, g_startMenuPinnedRecentTargetIds);

            std::vector<DesktopItem> refreshedItems;
            std::vector<std::string> seenLayoutKeys;
            std::vector<std::string> seenFilesystemPaths;
            auto appendDesktopItemIfUnique = [&] (const DesktopItem& item, const char* sourceLabel) {
                const std::string layoutKey = desktopLayoutKey(item);
                if (hasListItem(seenLayoutKeys, layoutKey)) {
                    Logger::write(LogLevel::Info, std::string("Compositor desktop item skipped duplicate layout key from ") + sourceLabel + ": " + layoutKey);
                    return false;
                }
                if (item.kind != DesktopItemKind::SystemObject && DesktopFolderResolver::IsReservedDesktopName(item.label)) {
                    Logger::write(LogLevel::Info, std::string("Compositor desktop item skipped reserved desktop name from ") + sourceLabel + ": " + item.label);
                    return false;
                }
                if (item.kind == DesktopItemKind::Shortcut && item.shortcutType == "App" && DesktopFolderResolver::IsReservedDesktopName(item.targetAppId)) {
                    Logger::write(LogLevel::Info, std::string("Compositor desktop shortcut skipped reserved desktop target from ") + sourceLabel + ": " + item.targetAppId);
                    return false;
                }
                if (item.kind == DesktopItemKind::FilesystemEntry) {
                    if (hasListItem(seenFilesystemPaths, item.path)) {
                        Logger::write(LogLevel::Info, std::string("Compositor desktop item skipped duplicate filesystem path from ") + sourceLabel + ": " + item.path);
                        return false;
                    }
                    seenFilesystemPaths.push_back(item.path);
                } else if (item.kind == DesktopItemKind::Shortcut && (item.shortcutType == "File" || item.shortcutType == "Folder")) {
                    if (hasListItem(seenFilesystemPaths, item.path)) {
                        Logger::write(LogLevel::Info, std::string("Compositor desktop shortcut skipped duplicate filesystem path from ") + sourceLabel + ": " + item.path);
                        return false;
                    }
                    seenFilesystemPaths.push_back(item.path);
                }
                seenLayoutKeys.push_back(layoutKey);
                refreshedItems.push_back(item);
                return true;
            };
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            const std::string hostedRoot = hostedDesktopRootPath();
            if (g_hostedDesktopDirectoryPath.empty()) g_hostedDesktopDirectoryPath = hostedRoot;
            g_hostedDesktopDirectoryPath = normalizeHostedVirtualPath(g_hostedDesktopDirectoryPath);
            if (!hostedDesktopIsWithinLiveRoot(g_hostedDesktopDirectoryPath)) {
                Logger::write(LogLevel::Warn, "Hosted desktop current path escaped live root; resetting to root");
                g_hostedDesktopDirectoryPath = hostedRoot;
            }
            if (!isDesktopFolderRootPath(g_hostedDesktopDirectoryPath)) {
                appendDesktopItemIfUnique(makeSystemDesktopItem(DesktopSystemObjectKind::DesktopBack, "Back", "desktop-nav:back", ""), "hosted-navigation");
                appendDesktopItemIfUnique(makeSystemDesktopItem(DesktopSystemObjectKind::DesktopHome, "Go to Desktop", "desktop-nav:home", ""), "hosted-navigation");
            }
            const bool showFileExplorer = g_cfg.showDesktopThisSystem || g_cfg.showDesktopFileManager;
            appendSystemDesktopItemIfEnabled(refreshedItems, seenLayoutKeys, g_cfg.showDesktopTrash, DesktopSystemObjectKind::Trash, "Trash", "system:Trash", hostedTrashIconLogicalName().c_str());
            appendSystemDesktopItemIfEnabled(refreshedItems, seenLayoutKeys, showFileExplorer, DesktopSystemObjectKind::FileExplorer, "File Explorer", "system:FileExplorer", "app.files");
            appendSystemDesktopItemIfEnabled(refreshedItems, seenLayoutKeys, g_cfg.showDesktopSystemSettings, DesktopSystemObjectKind::SystemSettings, "System Settings", "system:SystemSettings", "app.settings");
            std::vector<DesktopFolderEntry> desktopEntries = DesktopFolderResolver::Enumerate(g_hostedDesktopDirectoryPath);
#else
            const bool showFileExplorer = g_cfg.showDesktopThisSystem || g_cfg.showDesktopFileManager;
            appendSystemDesktopItemIfEnabled(refreshedItems, seenLayoutKeys, g_cfg.showDesktopTrash, DesktopSystemObjectKind::Trash, "Trash", "system:Trash", hostedTrashIconLogicalName().c_str());
            appendSystemDesktopItemIfEnabled(refreshedItems, seenLayoutKeys, showFileExplorer, DesktopSystemObjectKind::FileExplorer, "File Explorer", "system:FileExplorer", "app.files");
            appendSystemDesktopItemIfEnabled(refreshedItems, seenLayoutKeys, g_cfg.showDesktopSystemSettings, DesktopSystemObjectKind::SystemSettings, "System Settings", "system:SystemSettings", "app.settings");

            std::vector<DesktopFolderEntry> desktopEntries = DesktopFolderResolver::Enumerate();
#endif
            for (const auto& entry : desktopEntries) {
                appendDesktopItemIfUnique(makeFilesystemDesktopItem(entry), "filesystem-scan");
            }

            for (const auto& shortcut : g_cfg.desktopShortcuts) {
                std::string shortcutType = shortcut.shortcutType.empty() ? "App" : shortcut.shortcutType;
                if (shortcutType == "App" && shortcut.targetAppId.empty()) {
                    Logger::write(LogLevel::Warn, "Desktop shortcut skipped: missing targetAppId");
                    continue;
                }
                if ((shortcutType == "File" || shortcutType == "Folder") && shortcut.targetPath.empty()) {
                    Logger::write(LogLevel::Warn, "Desktop shortcut skipped: missing targetPath");
                    continue;
                }
                DesktopItem shortcutItem = shortcutType == "App"
                    ? makeAppShortcutDesktopItem(shortcut)
                    : makeFilesystemShortcutDesktopItem(shortcut);
                if (appendDesktopItemIfUnique(shortcutItem, "desktop-shortcut")) {
                    Logger::write(LogLevel::Info, "Desktop shortcut rendered: " + desktopLayoutKey(shortcutItem));
                }
            }

            g_items = std::move(refreshedItems);

            // Apply saved positions from config
            bool migratedIconPositions = false;
            for (auto& item : g_items) {
                const std::string key = desktopLayoutKey(item);
                for (const auto& ip : g_cfg.iconPositions) {
                    if (ip.name == key || ip.name == item.label) {
                        item.ix = ip.x;
                        item.iy = ip.y;
                        if (clampDesktopIconPosition(item.ix, item.iy)) {
                            migratedIconPositions = true;
                            Logger::write(LogLevel::Info, "Desktop icon saved position clamped into work area: " + key +
                                " x=" + std::to_string(item.ix) + " y=" + std::to_string(item.iy));
                        }
                        break;
                    }
                }
            }
            if (g_cfg.autoArrangeDesktopIcons) {
                arrangeDesktopIconsInGrid(g_items);
            }
            // Assign collision-aware grid positions to any items that don't have saved positions.
            for (auto& item : g_items) {
                if (item.ix >= 0 && item.iy >= 0) continue;
                int x = 20;
                int y = 20;
                findNextAvailableDesktopIconPosition(g_items, desktopLayoutKey(item), x, y);
                item.ix = x;
                item.iy = y;
                Logger::write(LogLevel::Info, "Desktop icon auto-positioned: " + desktopLayoutKey(item) +
                    " x=" + std::to_string(item.ix) + " y=" + std::to_string(item.iy));
            }
            if (!g_cfg.autoArrangeDesktopIcons && migratedIconPositions) {
                g_cfg.iconPositions.clear();
                for (const auto& di : g_items) {
                    DesktopIconPos ip;
                    ip.name = desktopLayoutKey(di);
                    ip.x = di.ix;
                    ip.y = di.iy;
                    g_cfg.iconPositions.push_back(ip);
                }
            }
            if (!g_cfg.autoArrangeDesktopIcons) {
                std::vector<DesktopIconPos> filteredPositions;
                filteredPositions.reserve(g_cfg.iconPositions.size());
                for (const auto& ip : g_cfg.iconPositions) {
                    if (hasListItem(seenLayoutKeys, ip.name)) {
                        filteredPositions.push_back(ip);
                    } else {
                        Logger::write(LogLevel::Info, "Pruned stale desktop icon position after refresh: " + ip.name);
                    }
                }
                g_cfg.iconPositions.swap(filteredPositions);
            }
            g_selectedDesktopIconIndices.clear( );
            for (int i = 0; i < (int)g_items.size( ); ++i) {
                bool selected = selectedActions.find(g_items[i].action) != selectedActions.end( );
                g_items[i].selected = selected;
                if (selected) g_selectedDesktopIconIndices.insert(i);
            }
            if (g_lastSelectedDesktopIconIndex >= (int)g_items.size( )) g_lastSelectedDesktopIconIndex = g_items.empty( ) ? -1 : (int)g_items.size( ) - 1;
            std::vector<std::string> finalDesktop;
            for (const auto& item : g_items) finalDesktop.push_back(item.label);
            logCompositorList("desktop item", finalDesktop);
        }

        void Compositor::refreshAllProgramsList( ) {
            g_startMenuAllProgsSorted.clear( );
            g_startMenuAllProgsTargetIds.clear( );
            std::vector<std::pair<std::string, std::string>> entries;
            const auto hasEntryLabel = [&entries](const std::string& label) {
                for (const auto& entry : entries) {
                    if (namesEquivalent(entry.first, label)) return true;
                }
                return false;
            };
            for (const auto& app : DesktopService::GetRegisteredApps()) {
                if (app.displayName.empty()) {
                    Logger::write(LogLevel::Info, "Compositor start menu skipped empty app display name");
                    continue;
                }

                const apps::LaunchTarget canonicalTarget = DesktopService::ResolveLaunchTarget(app.id);
                const apps::LaunchTarget displayTarget = DesktopService::ResolveLaunchTarget(app.displayName);
                if (displayTarget.diagnosticStatus == "ambiguous") {
                    if (hasEntryLabel(app.displayName)) continue;
                    Logger::write(LogLevel::Warn, "Compositor start menu retained ambiguous display name: " + app.displayName);
                    entries.emplace_back(app.displayName, std::string());
                    continue;
                }

                if (!displayTarget.appId.empty() && displayTarget.appId != app.id) {
                    Logger::write(LogLevel::Info, std::string("Compositor start menu skipped shadowed app: ") + app.displayName + " id=" + app.id + " selectedId=" + displayTarget.appId + " source=" + app.source);
                    continue;
                }
                if (hasEntryLabel(app.displayName)) continue;

                const std::string targetId = canonicalTarget.appId.empty() ? app.id : canonicalTarget.appId;
                Logger::write(LogLevel::Info, std::string("Compositor start menu include: ") + app.displayName + " targetAppId=" + targetId + " source=" + app.source);
                entries.emplace_back(app.displayName, targetId);
            }
            // Sort alphabetically (case-insensitive)
            std::sort(entries.begin( ), entries.end( ),
                [] (const std::pair<std::string, std::string>& a, const std::pair<std::string, std::string>& b) {
                    std::string al = a.first, bl = b.first;
                    std::transform(al.begin( ), al.end( ), al.begin( ), ::tolower);
                    std::transform(bl.begin( ), bl.end( ), bl.begin( ), ::tolower);
                    if (al != bl) return al < bl;
                    return a.second < b.second;
                });
            for (const auto& entry : entries) {
                g_startMenuAllProgsSorted.push_back(entry.first);
                g_startMenuAllProgsTargetIds.push_back(entry.second);
            }
            logCompositorList("start menu app", g_startMenuAllProgsSorted);
        }

        void Compositor::saveDesktopConfig( ) {
            g_cfg.taskbarPosition = taskbarPositionName(g_taskbarPosition);
            g_cfg.taskbarSize = TaskbarSizeModeName(g_taskbarSizeMode);
            g_cfg.taskbarPresentation = TaskbarPresentationName(g_taskbarPresentation);
            g_cfg.taskbarAutoHide = g_taskbarAutoHide;
            g_cfg.taskbarShowPreviews = g_taskbarShowPreviews;
            g_cfg.taskbarShowActivity = g_taskbarShowActivity;
            g_cfg.desktopThemeId = DesktopThemeIdToString(GetCurrentDesktopThemeId());
            g_cfg.backgroundScaleMode = g_backgroundScaleMode;
            ensureDisplayConfigDefaults(g_cfg);
            synchronizeStoredAppIds(g_cfg);

            std::string legacyErr;
            if (!DesktopConfig::Save("desktop.json", g_cfg, legacyErr)) {
                Logger::write(LogLevel::Error, "Shortcut persistence failure: " + legacyErr);
            } else {
                Logger::write(LogLevel::Info, "Desktop config persisted");
            }

            DisplayOptionsStoreData displayStore = displayOptionsFromDesktopConfig(g_cfg);
            std::string displayErr;
            if (!DisplayOptionsStore::Save("display-options.cfg", displayStore, displayErr)) {
                Logger::write(LogLevel::Warn, "Display options store save failed: " + displayErr);
            }
        }

        void Compositor::syncTaskbarPreferencesFromConfig()
        {
            g_taskbarPosition = parseTaskbarPosition(g_cfg.taskbarPosition);
            g_taskbarSizeMode = ParseTaskbarSizeMode(g_cfg.taskbarSize.c_str());
            g_taskbarPresentation = ParseTaskbarPresentation(g_cfg.taskbarPresentation.c_str());
            g_taskbarAutoHide = g_cfg.taskbarAutoHide;
            g_taskbarShowPreviews = g_cfg.taskbarShowPreviews;
            g_taskbarShowActivity = g_cfg.taskbarShowActivity;
            g_taskbarAutoHideController.reset();
            g_taskbarSettingsVisible = false;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (g_hwnd) {
                if (g_taskbarAutoHide) {
                    SetTimer(g_hwnd, kHostedTaskbarVisibilityTimerId, kHostedTaskbarVisibilityIntervalMs, nullptr);
                } else {
                    KillTimer(g_hwnd, kHostedTaskbarVisibilityTimerId);
                }
            }
#endif
        }
        static bool isRightColumnStartMenuShortcut(const std::string& act);
        static void syncRecentProgramsFromService(DesktopConfigData& cfg) {
            cfg.recent.clear();
            cfg.recentAppIds.clear();
            for (const auto& entry : DesktopService::GetRecentPrograms()) {
                if (entry.name.empty()) continue;
                bool duplicate = false;
                for (size_t i = 0; i < cfg.recent.size(); ++i) {
                    const std::string existingId = i < cfg.recentAppIds.size() ? cfg.recentAppIds[i] : std::string();
                    if ((!entry.appId.empty() && existingId == entry.appId) ||
                        (entry.appId.empty() && existingId.empty() && cfg.recent[i] == entry.name)) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) continue;
                cfg.recent.push_back(entry.name);
                cfg.recentAppIds.push_back(entry.appId);
                if (cfg.recent.size() >= kDesktopConfigMaxRecentEntries) break;
            }
        }

        void Compositor::addRecent(const std::string& act) {
            if (act.empty() || isRightColumnStartMenuShortcut(act)) return;
            DesktopService::AddRecentProgram(act);
            syncRecentProgramsFromService(g_cfg);
            refreshDesktopItems();
        }

        bool Compositor::removeRecentProgramFromStartMenu(const std::string& act) {
            if (act.empty()) return false;
            Logger::write(LogLevel::Info, "Start Menu recent removal requested: " + act);
            const bool removed = DesktopService::RemoveRecentProgram(act);
            if (!removed) {
                Logger::write(LogLevel::Info, "Start Menu recent removal skipped; item not found: " + act);
                return false;
            }
            syncRecentProgramsFromService(g_cfg);
            refreshDesktopItems();
            if (!g_startMenuAllProgs) {
                const int recentCount = (int)g_startMenuPinnedRecent.size();
                if (recentCount <= 0) {
                    g_startMenuSel = 0;
                    g_startMenuScroll = 0;
                } else {
                    if (g_startMenuSel >= recentCount) g_startMenuSel = recentCount - 1;
                    if (g_startMenuSel < 0) g_startMenuSel = 0;
                    if (g_startMenuScroll > g_startMenuSel) g_startMenuScroll = g_startMenuSel;
                    if (g_startMenuScroll >= recentCount) g_startMenuScroll = recentCount - 1;
                }
            }
            return true;
        }
        static bool taskbarAppHasRelaunchTarget(const std::string& appId, apps::LaunchTarget* resolved = nullptr) {
            if (appId.empty()) return false;
            const apps::LaunchTarget target = DesktopService::ResolveLaunchTarget(appId);
            if (target.appId != appId || target.type == apps::LaunchTargetType::Unknown ||
                target.type == apps::LaunchTargetType::ShellAction ||
                target.type == apps::LaunchTargetType::FileOpen ||
                target.type == apps::LaunchTargetType::Service ||
                target.type == apps::LaunchTargetType::HypervisorGuest ||
                target.type == apps::LaunchTargetType::Script ||
                !DesktopService::IsInstalledAppId(appId)) return false;
#if defined(GXOS_BARE_METAL)
            if (!target.bareMetalAvailable) return false;
#else
            if (!target.hostedAvailable) return false;
#endif
            if (resolved) *resolved = target;
            return true;
        }

        std::vector<TaskbarApplicationEntry> Compositor::taskbarApplications() {
            std::vector<TaskbarWindowSnapshot> windows;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                windows.reserve(g_z.size());
                for (uint64_t id : g_z) {
                    const auto found = g_windows.find(id);
                    if (found == g_windows.end()) continue;
                    const WinInfo& window = found->second;
                    TaskbarWindowSnapshot snapshot;
                    snapshot.id = window.id;
                    snapshot.title = window.title;
                    snapshot.appId = window.appId;
                    snapshot.minimized = window.minimized;
                    snapshot.maximized = window.maximized;
                    snapshot.focused = window.id == g_focus;
                    snapshot.tombstoned = window.tombstoned;
                    snapshot.resizable = window.resizable;
                    windows.push_back(std::move(snapshot));
                }
            }

            std::vector<TaskbarApplicationEntry> entries =
                BuildTaskbarApplicationEntries(g_cfg.taskbarPinnedAppIds, windows);
            for (TaskbarApplicationEntry& entry : entries) {
                apps::LaunchTarget target;
                entry.relaunchable = taskbarAppHasRelaunchTarget(entry.appId, &target);
                entry.missingApplication = entry.pinned && !entry.relaunchable;
                if (!target.displayName.empty()) entry.label = target.displayName;
                if (entry.label.empty()) entry.label = entry.appId.empty() ? "Window" : entry.appId;
            }
            {
                std::lock_guard<std::mutex> activityLock(g_taskbarActivityLock);
                ApplyTaskbarActivity(entries, g_taskbarActivityStore);
            }
            return entries;
        }

        bool Compositor::setTaskbarActivity(const std::string& appId, uint64_t windowId,
            TaskbarProgressState progress, uint8_t percent, bool attention) {
            bool accepted = false;
            {
                std::lock_guard<std::mutex> windowLock(g_lock);
                if (windowId != 0) {
                    const auto found = g_windows.find(windowId);
                    if (found == g_windows.end() || found->second.tombstoned) return false;
                }
                std::lock_guard<std::mutex> activityLock(g_taskbarActivityLock);
                accepted = g_taskbarActivityStore.set(appId.empty() ? nullptr : appId.c_str(),
                    windowId, progress, percent, attention);
            }
            if (accepted) invalidate(0);
            return accepted;
        }

        bool Compositor::clearTaskbarActivity(const std::string& appId, uint64_t windowId) {
            bool accepted = false;
            {
                std::lock_guard<std::mutex> activityLock(g_taskbarActivityLock);
                accepted = g_taskbarActivityStore.clear(appId.empty() ? nullptr : appId.c_str(), windowId);
            }
            if (accepted) invalidate(0);
            return accepted;
        }

        void Compositor::acknowledgeTaskbarActivity(const std::string& appId, uint64_t windowId) {
            {
                std::lock_guard<std::mutex> activityLock(g_taskbarActivityLock);
                g_taskbarActivityStore.acknowledgeWindow(appId.empty() ? nullptr : appId.c_str(), windowId);
            }
            invalidate(0);
        }

        bool Compositor::isTaskbarAppPinned(const std::string& canonicalAppId) {
            if (canonicalAppId.empty()) return false;
            return std::find(g_cfg.taskbarPinnedAppIds.begin(), g_cfg.taskbarPinnedAppIds.end(), canonicalAppId) !=
                g_cfg.taskbarPinnedAppIds.end();
        }

        bool Compositor::pinTaskbarApp(const std::string& canonicalAppId) {
            if (!taskbarAppHasRelaunchTarget(canonicalAppId) || isTaskbarAppPinned(canonicalAppId) ||
                g_cfg.taskbarPinnedAppIds.size() >= kDesktopConfigMaxPinnedEntries) return false;
            g_cfg.taskbarPinnedAppIds.push_back(canonicalAppId);
            saveDesktopConfig();
            return true;
        }

        bool Compositor::unpinTaskbarApp(const std::string& canonicalAppId) {
            const auto found = std::find(g_cfg.taskbarPinnedAppIds.begin(), g_cfg.taskbarPinnedAppIds.end(), canonicalAppId);
            if (canonicalAppId.empty() || found == g_cfg.taskbarPinnedAppIds.end()) return false;
            g_cfg.taskbarPinnedAppIds.erase(found);
            saveDesktopConfig();
            return true;
        }

        bool Compositor::launchTaskbarApp(const std::string& canonicalAppId, std::string& error) {
            if (!taskbarAppHasRelaunchTarget(canonicalAppId)) {
                error = "taskbar application launch target is unavailable";
                return false;
            }
            return DesktopService::LaunchApp(canonicalAppId, error);
        }

        static bool isRightColumnStartMenuShortcut(const std::string& act) {
            return act == "Computer" ||
                act == "Documents" ||
                act == "Pictures" ||
                act == "Music" ||
                act == "Network" ||
                act == "Control Panel" ||
                act == "Settings";
        }
        void Compositor::pinAction(const std::string& act) {
            if (act.empty() || g_cfg.pinned.size() >= kDesktopConfigMaxPinnedEntries) return;
            synchronizeStoredAppIds(g_cfg);
            const apps::LaunchTarget target = DesktopService::ResolveLaunchTarget(act);
            if (target.type == apps::LaunchTargetType::Unknown || target.diagnosticStatus == "ambiguous") return;
            const std::string appId = target.appId;
            const std::string displayName = target.displayName.empty() ? act : target.displayName;
            for (size_t i = 0; i < g_cfg.pinned.size(); ++i) {
                if ((!appId.empty() && i < g_cfg.pinnedAppIds.size() && g_cfg.pinnedAppIds[i] == appId) ||
                    (appId.empty() && g_cfg.pinned[i] == displayName)) return;
            }
            g_cfg.pinned.push_back(displayName);
            g_cfg.pinnedAppIds.push_back(appId);
            refreshDesktopItems();
            saveDesktopConfig();
        }
        void Compositor::unpinAction(const std::string& act) {
            synchronizeStoredAppIds(g_cfg);
            const apps::LaunchTarget target = DesktopService::ResolveLaunchTarget(act);
            for (size_t i = 0; i < g_cfg.pinned.size(); ++i) {
                const bool matches = g_cfg.pinned[i] == act ||
                    (!target.appId.empty() && i < g_cfg.pinnedAppIds.size() && g_cfg.pinnedAppIds[i] == target.appId);
                if (!matches) continue;
                g_cfg.pinned.erase(g_cfg.pinned.begin() + static_cast<std::ptrdiff_t>(i));
                if (i < g_cfg.pinnedAppIds.size()) g_cfg.pinnedAppIds.erase(g_cfg.pinnedAppIds.begin() + static_cast<std::ptrdiff_t>(i));
                refreshDesktopItems();
                saveDesktopConfig();
                return;
            }
        }
        static std::string hostedLaunchStatus(const RegisteredDesktopApp& app) {
            if (app.displayName == "App Model Demo" || app.launchName == "App Model Demo") return "launchable viewer";
            if (app.kind == apps::AppKind::BuiltIn) return "launchable if built-in handler exists";
            if (app.kind == apps::AppKind::NativeElf) return gxos::apps::NativeElfExecutor::ExperimentalExecutionEnabled() ? "experimental native path" : "disabled: native execution off";
            if (app.kind == apps::AppKind::GXAppPackage) return "disabled: GXApp launch not implemented";
            return "unknown";
        }

        static void appendAppModelSummaryLines(std::vector<std::string>& lines, const std::string& summaryText) {
            std::istringstream summary(summaryText);
            std::string line;
            while (std::getline(summary, line)) {
                if (line.size() > 112) line = line.substr(0, 109) + "...";
                lines.push_back("  " + line);
            }
        }

        static std::string appModelSummaryLineValue(const std::string& summaryText, const std::string& key) {
            std::istringstream summary(summaryText);
            std::string line;
            const std::string prefix = key + ":";
            while (std::getline(summary, line)) {
                if (line.rfind(prefix, 0) != 0) continue;
                std::string value = line.substr(prefix.size());
                while (!value.empty() && value.front() == ' ') value.erase(value.begin());
                return value;
            }
            return "not reported";
        }

        static void populateAppModelDemoViewerWindow(WinInfo& wi, const std::vector<RegisteredDesktopApp>& demoApps, const std::string& summaryText, const std::string& status) {
            wi.w = 920;
            wi.h = 620;
            wi.rects.clear();
            wi.images.clear();
            wi.widgets.clear();
            wi.positionedTexts.clear();
            wi.texts.clear();
            wi.rects.push_back(DrawRectItem{0, 0, wi.w, 28, 32, 40, 58});
            wi.rects.push_back(DrawRectItem{0, 250, wi.w, 2, 64, 80, 110});
            wi.rects.push_back(DrawRectItem{0, wi.h - 54, wi.w, 24, 32, 40, 58});

            wi.texts.push_back("App Model Demo");
            wi.texts.push_back("Runtime:");
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            wi.texts.push_back("  Mode: Windows compositor/test harness");
#else
            wi.texts.push_back("  Mode: compositor / unknown");
#endif
            wi.texts.push_back(std::string("  Native execution: ") + (gxos::apps::NativeElfExecutor::ExperimentalExecutionEnabled() ? "enabled" : "disabled"));
            wi.texts.push_back("  Discovered app-model demo apps: " + std::to_string(demoApps.size()));
            wi.texts.push_back("  Launch Target Comparison: " + appModelSummaryLineValue(summaryText, "launchTargetComparison"));
            wi.texts.push_back("");
            wi.texts.push_back("App Model Summary:");
            appendAppModelSummaryLines(wi.texts, summaryText);
            wi.texts.push_back("");
            wi.texts.push_back("Apps:");
            wi.texts.push_back("  Display name                 App ID/name                         Type         Status");
            for (const auto& app : demoApps) {
                std::ostringstream row;
                row << "  " << app.displayName;
                if (app.displayName.size() < 29) row << std::string(29 - app.displayName.size(), ' ');
                row << app.id;
                if (app.id.size() < 36) row << std::string(36 - app.id.size(), ' ');
                row << apps::ToString(app.kind);
                std::string kind = apps::ToString(app.kind);
                if (kind.size() < 13) row << std::string(13 - kind.size(), ' ');
                row << hostedLaunchStatus(app);
                wi.texts.push_back(row.str());
            }
            wi.texts.push_back("");
            wi.texts.push_back("Actions: R/F5 refresh app-model diagnostics, close window when done.");
            if (!status.empty()) wi.texts.push_back("Status: " + status);
        }

        void Compositor::openAppModelDemoViewerWindow() {
            std::vector<RegisteredDesktopApp> demoApps = DesktopService::GetAppModelDemoApps();
            bool hasDemo = false;
            for (const auto& app : demoApps) {
                if (app.displayName == "App Model Demo" || app.launchName == "App Model Demo") hasDemo = true;
            }
            if (!hasDemo) {
                RegisteredDesktopApp demo;
                demo.id = "gxos.builtin.appmodeldemo";
                demo.displayName = "App Model Demo";
                demo.kind = apps::AppKind::BuiltIn;
                demo.launchName = "App Model Demo";
                demo.source = "BuiltIn";
                demoApps.push_back(demo);
            }

            uint64_t id = s_nextWinId.fetch_add(1);
            WinInfo wi{};
            wi.id = id;
            wi.title = "App Model Demo";
            wi.w = 920;
            wi.h = 620;
            wi.x = 82;
            wi.y = 70;
            wi.visible = true;
            wi.dirty = true;
            wi.ownerPid = 0;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            wi.taskbarIcon = Icons::TaskbarIcon(16);
#endif
            const std::string summaryText = DesktopService::AppModelSummaryDiagnostic();
            populateAppModelDemoViewerWindow(wi, demoApps, summaryText, "snapshot refreshed");
            {
                std::lock_guard<std::mutex> lk(g_lock);
                g_windows[id] = wi;
                g_z.push_back(id);
                g_focus = id;
                g_appModelDemo.windowId = id;
                g_appModelDemo.apps = demoApps;
                g_appModelDemo.status = "snapshot refreshed";
            }
            invalidate(id);
        }

        void Compositor::updateAppModelDemoViewerWindow(const std::string& status) {
            std::vector<RegisteredDesktopApp> demoApps = DesktopService::GetAppModelDemoApps();
            const std::string summaryText = DesktopService::AppModelSummaryDiagnostic();
            std::lock_guard<std::mutex> lk(g_lock);
            auto it = g_windows.find(g_appModelDemo.windowId);
            if (it == g_windows.end()) return;
            g_appModelDemo.apps = demoApps;
            g_appModelDemo.status = status;
            populateAppModelDemoViewerWindow(it->second, demoApps, summaryText, status);
            it->second.dirty = true;
            invalidate(it->second.id);
        }

        bool Compositor::handleAppModelDemoKey(int key) {
            if (key == 82 || key == 114 || key == 116) {
                updateAppModelDemoViewerWindow("snapshot refreshed");
                return true;
            }
            return false;
        }

        static std::string buildLaunchTargetShadowDiagnosticLine(const std::string& source, const std::string& uiLabel, const std::string& shortcutTarget, const std::string& dispatchName, std::string* aliasFallbackLine = nullptr) {
            const TypedDispatchCandidateResult candidate = DesktopService::ComputeTypedDispatchCandidateForUiLaunch(source, uiLabel, shortcutTarget, dispatchName);
            const std::string adapterComparison = DesktopService::RecordLaunchTargetShadowObservation(source, candidate.target, dispatchName, candidate.typedDispatchCandidate);
            std::ostringstream oss;
            oss << "[LaunchTargetShadow] source=" << source
                << " uiLabel=" << uiLabel;
            if (!shortcutTarget.empty()) oss << " shortcutTarget=" << shortcutTarget;
            oss << " actualDispatch=" << dispatchName
                << " resolutionInput=" << candidate.resolutionInput
                << " resolvedType=" << apps::ToString(candidate.target.type)
                << " appId=" << candidate.target.appId
                << " resolvedDispatch=" << candidate.target.dispatchLaunchName
                << " typedDispatchCandidate=" << candidate.typedDispatchCandidate
                << " typedDispatchCandidateMatchesActual=" << (candidate.typedDispatchCandidateMatchesActual ? "true" : "false")
                << " typedDispatchCandidateComparison=" << candidate.typedDispatchCandidateComparison
                << " typedDispatchCandidateStatus=" << candidate.typedDispatchCandidateStatus
                << " typedDispatchCandidateReason=" << candidate.typedDispatchCandidateReason
                << " adapterComparison=" << adapterComparison
                << " status=" << candidate.target.diagnosticStatus
                << " reason=" << candidate.target.diagnosticReason;

            if (!candidate.target.dispatchLaunchName.empty() && candidate.target.dispatchLaunchName != dispatchName) {
                if (aliasFallbackLine) {
                    *aliasFallbackLine = "[LaunchTargetShadow] nonFatalAliasOrFallback source=" + source +
                        " actualDispatch=" + dispatchName +
                        " resolvedDispatch=" + candidate.target.dispatchLaunchName;
                }
            }

            return oss.str();
        }

        static std::vector<std::string> collectLaunchTargetShadowDiagnosticLines(const std::string& source, const std::string& uiLabel, const std::string& shortcutTarget, const std::string& dispatchName, bool emitLogs) {
            std::vector<std::string> lines;
            std::string aliasFallbackLine;
            lines.push_back(buildLaunchTargetShadowDiagnosticLine(source, uiLabel, shortcutTarget, dispatchName, &aliasFallbackLine));
            if (!aliasFallbackLine.empty()) lines.push_back(aliasFallbackLine);
            const LaunchDispatchDecision dispatchDecision = DesktopService::SelectLaunchDispatch(dispatchName);
            DesktopService::RecordLaunchDispatchDecision("HostedLaunchShadowSmoke", dispatchDecision);
            std::ostringstream dispatchLine;
            dispatchLine << "[LaunchDispatch] source=" << source
                << " target=" << dispatchDecision.originalDispatch
                << " resolvedType=" << apps::ToString(dispatchDecision.target.type)
                << " appId=" << dispatchDecision.target.appId
                << " usage=" << apps::ToString(dispatchDecision.usage)
                << " selectedDispatch=" << dispatchDecision.selectedDispatch
                << " behaviorPreserved=true"
                << " smokeSelectionOnly=true"
                << " reason=" << dispatchDecision.reason;
            lines.push_back(dispatchLine.str());
            if (emitLogs) {
                for (const std::string& line : lines) Logger::write(LogLevel::Info, line);
            }
            return lines;
        }

        static void logLaunchTargetShadowDiagnostic(const std::string& source, const std::string& uiLabel, const std::string& shortcutTarget, const std::string& dispatchName) {
            collectLaunchTargetShadowDiagnosticLines(source, uiLabel, shortcutTarget, dispatchName, true);
        }

        static void logStartMenuLaunchTargetShadowDiagnostic(const std::string& originalLegacyDispatch) {
#if defined(GXOS_APPMODEL_TYPED_DISPATCH_SHADOW_ONLY) && defined(_WIN32) && !defined(GXOS_BARE_METAL)
            // SHADOW_ONLY computes and records the typed candidate for Start Menu launches only.
            // This helper intentionally returns no dispatch string; callers must still launch
            // with originalLegacyDispatch so legacy dispatch remains authoritative.
            logLaunchTargetShadowDiagnostic("StartMenu", originalLegacyDispatch, "", originalLegacyDispatch);
#else
            logLaunchTargetShadowDiagnostic("StartMenu", originalLegacyDispatch, "", originalLegacyDispatch);
#endif
        }

        static void logDesktopShortcutLaunchTargetShadowDiagnostic(const std::string& uiLabel, const std::string& shortcutTarget, const std::string& originalLegacyDispatch) {
#if defined(GXOS_APPMODEL_TYPED_DISPATCH_SHADOW_ONLY) && defined(_WIN32) && !defined(GXOS_BARE_METAL)
            // SHADOW_ONLY computes and records the typed candidate for hosted app shortcuts only.
            // This helper intentionally returns no dispatch string; callers must still launch
            // with originalLegacyDispatch so legacy desktop shortcut dispatch remains authoritative.
            logLaunchTargetShadowDiagnostic("DesktopShortcut", uiLabel, shortcutTarget, originalLegacyDispatch);
#else
            logLaunchTargetShadowDiagnostic("DesktopShortcut", uiLabel, shortcutTarget, originalLegacyDispatch);
#endif
        }

        std::string Compositor::RunLaunchShadowSmokeDiagnostic() {
#if !defined(_WIN32) || defined(GXOS_BARE_METAL)
            return "[LaunchTargetShadowSmoke]\n"
                "command: gui.smoke.launchshadow\n"
                "mode: unavailable\n"
                "reason: hosted-only smoke/test harness path\n"
                "nonFatal: true\n";
#else
            struct SmokeCase {
                const char* source;
                const char* uiLabel;
                const char* shortcutTarget;
                const char* actualDispatch;
            };

            static const SmokeCase kSmokeCases[] = {
                { "StartMenu", "Notepad", "", "Notepad" },
                { "StartMenu", "ComputerFiles", "", "ComputerFiles" },
                { "DesktopShortcut", "Notepad", "gxos.builtin.notepad", "Notepad" },
                { "DesktopShortcut", "FileExplorer", "gxos.builtin.fileexplorer", "FileExplorer" },
                { "StartMenu", "FakeLaunchShadowApp", "", "FakeLaunchShadowApp" }
            };

            std::ostringstream oss;
            oss << "[LaunchTargetShadowSmoke]\n";
            oss << "command: gui.smoke.launchshadow\n";
            oss << "mode: diagnostic-only\n";
            oss << "launchesApps: false\n";
            oss << "usesExistingUiShadowHelper: true\n";
            oss << "cases:\n";
            for (const SmokeCase& smokeCase : kSmokeCases) {
                std::vector<std::string> lines = collectLaunchTargetShadowDiagnosticLines(
                    smokeCase.source,
                    smokeCase.uiLabel,
                    smokeCase.shortcutTarget,
                    smokeCase.actualDispatch,
                    true);
                for (const std::string& line : lines) oss << "  " << line << "\n";
            }
            oss << "summary:\n" << DesktopService::AppModelSummaryDiagnostic();
            oss << "dispatchUsage:\n" << DesktopService::LaunchDispatchUsageDiagnostic();
            oss << "coverage:\n" << DesktopService::BuiltInAppMetadataCoverageDiagnostic();
            oss << "runtimeLaunchBehaviorChanged: false\n";
            std::string evidenceError;
            const bool evidenceWritten = DesktopService::WriteTypedDispatchHostedSmokeEvidence(evidenceError);
            oss << "evidencePath: logs/appmodel-typed-dispatch-gate-hosted.evidence.txt\n";
            oss << "evidenceWritten: " << (evidenceWritten ? "true" : "false") << "\n";
            if (!evidenceWritten) oss << "evidenceError: " << evidenceError << "\n";
            oss << "nonFatal: true\n";
            return oss.str();
#endif
        }

        void Compositor::launchAction(const std::string& act) {
            uint64_t now = nowMs();
            if (!act.empty() && act == s_lastLaunchAction && (now - s_lastLaunchTicks) < 350) {
                Logger::write(LogLevel::Info, std::string("Desktop launch skipped duplicate click: ") + act);
                return;
            }
            s_lastLaunchAction = act;
            s_lastLaunchTicks = now;
            Logger::write(LogLevel::Info, std::string("Desktop launch: ") + act);
            if (act == "App Model Demo" || act == "AppModel" || act == "gxos.builtin.appmodeldemo") {
                const LaunchDispatchDecision dispatchDecision = DesktopService::SelectLaunchDispatch(act);
                DesktopService::RecordLaunchDispatchDecision("HostedCompositorEmbeddedAction", dispatchDecision);
                openAppModelDemoViewerWindow();
                addRecent(act);
                return;
            }
            // Actually launch the application
            std::string err;
            if (!DesktopService::LaunchApp(act, err)) {
                Logger::write(LogLevel::Error, std::string("Failed to launch app: ") + act + " - " + err);
                NotificationManager::Add(err.empty() ? std::string("Failed to launch app: ") + act : err, NotificationLevel::Error);
                return;
            }
            syncRecentProgramsFromService(g_cfg);
            refreshDesktopItems();
        }

        void Compositor::openStartMenuApp(const std::string& appName) {
            Logger::write(LogLevel::Info, "Start Menu context Open selected target: " + appName);
            logStartMenuLaunchTargetShadowDiagnostic(appName);
            // The list stores the canonical App Model id when resolution succeeds.  An
            // ambiguous legacy label remains visible but is intentionally not launched.
            launchAction(appName);
            g_startMenuVisible = false;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint();
#else
            g_needsRedraw = true;
#endif
        }

        void Compositor::closeStartMenu() {
            g_startMenuVisible = false;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint();
#else
            g_needsRedraw = true;
#endif
        }

        bool Compositor::isStartMenuAppPinnedToDesktop(const std::string& appName) {
            const RegisteredDesktopApp* app = findDesktopAppByNameOrId(appName);
            const std::string targetId = app ? app->id : appName;
            for (const auto& shortcut : g_cfg.desktopShortcuts) {
                if ((shortcut.shortcutType.empty() || shortcut.shortcutType == "App") && shortcut.targetAppId == targetId) return true;
            }
            return false;
        }

        bool Compositor::isStartMenuAllProgramsView() {
            return g_startMenuAllProgs;
        }

        bool Compositor::isFilesystemEntryPinnedToDesktop(const std::string& path, bool isDirectory) {
            const std::string normalized = normalizeHostedVirtualPath(path);
            const std::string shortcutType = isDirectory ? "Folder" : "File";
            for (const auto& shortcut : g_cfg.desktopShortcuts) {
                if (shortcut.shortcutType == shortcutType && normalizeHostedVirtualPath(shortcut.targetPath) == normalized) return true;
            }
            return false;
        }

        bool Compositor::pinStartMenuAppToDesktop(const std::string& appName) {
            Logger::write(LogLevel::Info, "Pin to Desktop selected for Start Menu app: " + appName);
            const RegisteredDesktopApp* app = findDesktopAppByNameOrId(appName);
            if (!app) {
                Logger::write(LogLevel::Warn, "Pin to Desktop failed: app id resolved target not found for " + appName);
                NotificationManager::Add("Shortcut target not found", NotificationLevel::Error);
                return false;
            }
            Logger::write(LogLevel::Info, "Pin to Desktop app ID resolved: " + app->id);
            for (const auto& shortcut : g_cfg.desktopShortcuts) {
                if ((shortcut.shortcutType.empty() || shortcut.shortcutType == "App") && shortcut.targetAppId == app->id) {
                    Logger::write(LogLevel::Info, "Desktop shortcut already exists: " + appShortcutLayoutKey(app->id));
                    NotificationManager::Add("Shortcut already exists on desktop", NotificationLevel::Info);
                    return false;
                }
            }

            DesktopShortcutRec shortcut;
            shortcut.shortcutType = "App";
            shortcut.targetAppId = app->id;
            shortcut.label = app->displayName;
            const apps::BuiltInAppMetadata* metadata = hostedBuiltInMetadataForRegisteredApp(app);
            shortcut.iconName = app->icon;
            if (shortcut.iconName.empty() && metadata && metadata->iconKey) shortcut.iconName = metadata->iconKey;
            if (shortcut.iconName.empty()) shortcut.iconName = startMenuLogicalIconName(app->displayName);
            g_cfg.desktopShortcuts.push_back(shortcut);
            Logger::write(LogLevel::Info, "Desktop shortcut created: " + appShortcutLayoutKey(app->id));
            refreshDesktopItems();
            const std::string shortcutKey = appShortcutLayoutKey(app->id);
            for (const auto& item : g_items) {
                if (desktopLayoutKey(item) == shortcutKey) {
                    upsertDesktopIconPosition(g_cfg.iconPositions, shortcutKey, item.ix, item.iy);
                    Logger::write(LogLevel::Info, "Desktop shortcut position persisted: " + shortcutKey +
                        " x=" + std::to_string(item.ix) + " y=" + std::to_string(item.iy));
                    break;
                }
            }
            saveDesktopConfig();
            Logger::write(LogLevel::Info, "Desktop shortcut persisted: " + appShortcutLayoutKey(app->id));
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint();
#else
            g_needsRedraw = true;
#endif
            return true;
        }

        bool Compositor::pinFilesystemEntryToDesktop(const std::string& path, bool isDirectory, const std::string& label, const std::string& iconName) {
            const std::string normalized = normalizeHostedVirtualPath(path);
            std::string shortcutType = isDirectory ? "Folder" : "File";
            Logger::write(LogLevel::Info, "Pin to Desktop selected for filesystem entry: " + normalized +
                " type=" + shortcutType);
            Logger::write(LogLevel::Info, "Pin to Desktop target path resolved: " + normalized);

            if (isDesktopFolderPath(normalized)) {
                Logger::write(LogLevel::Info, "Pin to Desktop skipped: item is already on desktop: " + normalized);
                NotificationManager::Add("Item is already on desktop", NotificationLevel::Info);
                return false;
            }

            std::error_code ec;
            std::filesystem::path hostPath = hostedPathForVirtual(normalized);
            if (!std::filesystem::exists(hostPath, ec) || ec) {
                Logger::write(LogLevel::Warn, "Pin to Desktop failed: target path missing " + normalized);
                NotificationManager::Add("Shortcut target missing", NotificationLevel::Error);
                return false;
            }
            const bool actualIsDirectory = std::filesystem::is_directory(hostPath, ec) && !ec;
            if (actualIsDirectory != isDirectory) {
                isDirectory = actualIsDirectory;
                shortcutType = isDirectory ? "Folder" : "File";
                Logger::write(LogLevel::Info, "Pin to Desktop target kind resolved from filesystem: " + shortcutType);
            }
            const std::string shortcutKey = filesystemShortcutLayoutKey(shortcutType, normalized);

            if (isFilesystemEntryPinnedToDesktop(normalized, isDirectory)) {
                Logger::write(LogLevel::Info, "Desktop shortcut already exists: " + shortcutKey);
                NotificationManager::Add("Shortcut already exists on desktop", NotificationLevel::Info);
                return false;
            }

            DesktopShortcutRec shortcut;
            shortcut.shortcutType = shortcutType;
            shortcut.targetPath = normalized;
            shortcut.label = label.empty() ? basenameForVirtualPath(normalized) : label;
            shortcut.iconName = iconName;
            if (DesktopFolderResolver::IsReservedDesktopName(shortcut.label)) {
                Logger::write(LogLevel::Info, "Desktop shortcut skipped: reserved desktop name " + shortcut.label);
                NotificationManager::Add("Item name is reserved", NotificationLevel::Info);
                return false;
            }
            if (shortcut.iconName.empty()) {
                apps::ExplorerFileEntry entry;
                entry.name = shortcut.label;
                entry.fullPath = normalized;
                entry.kind = isDirectory ? apps::ExplorerEntryKind::Directory : apps::ExplorerEntryKind::File;
                shortcut.iconName = apps::FileIconProvider::logicalIconNameForEntry(entry);
            }
            g_cfg.desktopShortcuts.push_back(shortcut);
            Logger::write(LogLevel::Info, "Desktop shortcut created: " + shortcutKey);

            refreshDesktopItems();
            for (const auto& item : g_items) {
                if (desktopLayoutKey(item) == shortcutKey) {
                    upsertDesktopIconPosition(g_cfg.iconPositions, shortcutKey, item.ix, item.iy);
                    Logger::write(LogLevel::Info, "Desktop shortcut position persisted: " + shortcutKey +
                        " x=" + std::to_string(item.ix) + " y=" + std::to_string(item.iy));
                    break;
                }
            }
            saveDesktopConfig();
            Logger::write(LogLevel::Info, "Desktop shortcut persisted: " + shortcutKey);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint();
#else
            g_needsRedraw = true;
#endif
            return true;
        }

        bool Compositor::unpinStartMenuAppFromDesktop(const std::string& appName) {
            const RegisteredDesktopApp* app = findDesktopAppByNameOrId(appName);
            const std::string targetId = app ? app->id : appName;
            for (auto it = g_cfg.desktopShortcuts.begin(); it != g_cfg.desktopShortcuts.end(); ++it) {
                if ((it->shortcutType.empty() || it->shortcutType == "App") && it->targetAppId == targetId) {
                    Logger::write(LogLevel::Info, "Desktop shortcut removed: " + appShortcutLayoutKey(targetId));
                    g_cfg.desktopShortcuts.erase(it);
                    refreshDesktopItems();
                    saveDesktopConfig();
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    requestRepaint();
#else
                    g_needsRedraw = true;
#endif
                    return true;
                }
            }
            Logger::write(LogLevel::Info, "Desktop shortcut remove skipped, not pinned: " + targetId);
            return false;
        }

        bool Compositor::removeDesktopShortcut(int index) {
            if (index < 0 || index >= (int)g_items.size()) return false;
            const DesktopItem item = g_items[index];
            if (item.kind != DesktopItemKind::Shortcut) {
                Logger::write(LogLevel::Warn, "Remove from Desktop ignored for non-shortcut desktop item");
                return false;
            }
            for (auto it = g_cfg.desktopShortcuts.begin(); it != g_cfg.desktopShortcuts.end(); ++it) {
                const std::string recType = it->shortcutType.empty() ? "App" : it->shortcutType;
                const bool matchesApp = recType == "App" && item.shortcutType == "App" && it->targetAppId == item.targetAppId;
                const bool matchesFile = (recType == "File" || recType == "Folder") && recType == item.shortcutType &&
                    normalizeHostedVirtualPath(it->targetPath) == normalizeHostedVirtualPath(item.path);
                if (matchesApp || matchesFile) {
                    Logger::write(LogLevel::Info, "Shortcut removed from desktop: " + desktopLayoutKey(item));
                    g_cfg.desktopShortcuts.erase(it);
                    refreshDesktopItems();
                    saveDesktopConfig();
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    requestRepaint();
#else
                    g_needsRedraw = true;
#endif
                    return true;
                }
            }
            Logger::write(LogLevel::Warn, "Shortcut removal failed; record not found: " + desktopLayoutKey(item));
            return false;
        }

        bool Compositor::openDesktopShortcutTargetLocation(int index) {
            if (index < 0 || index >= (int)g_items.size()) return false;
            const DesktopItem item = g_items[index];
            if (item.kind != DesktopItemKind::Shortcut || (item.shortcutType != "File" && item.shortcutType != "Folder")) {
                Logger::write(LogLevel::Warn, "Open Target Location ignored for non-filesystem shortcut");
                return false;
            }
            const std::string normalized = normalizeHostedVirtualPath(item.path);
            std::string targetLocation = normalized;
            if (item.shortcutType == "File") {
                size_t slash = normalized.find_last_of('/');
                targetLocation = slash == 0 ? "/" : normalized.substr(0, slash);
            }
            Logger::write(LogLevel::Info, "Desktop shortcut Open Target Location selected: " + desktopLayoutKey(item) +
                " location=" + targetLocation);
            std::string error;
            if (!DesktopService::OpenFolder(targetLocation, error)) {
                Logger::write(LogLevel::Warn, "Desktop shortcut target folder activation failed: " + error);
            }
            return true;
        }

        bool Compositor::isDesktopFolderRenameActive() {
            return g_desktopRename.active;
        }

        bool Compositor::desktopFolderRenameContainsPoint(int x, int y) {
            if (!g_desktopRename.active) return false;
            if (g_desktopRename.itemIndex < 0 || g_desktopRename.itemIndex >= (int)g_items.size()) return false;
            RECT bounds = GetDesktopIconBounds(g_desktopRename.itemIndex);
            return x >= bounds.left && x < bounds.right && y >= bounds.top && y < bounds.bottom;
        }

        void Compositor::cancelDesktopFolderRename() {
            if (!g_desktopRename.active) return;
            Logger::write(LogLevel::Info, std::string("Desktop rename cancelled: ") + g_desktopRename.originalLayoutKey);
            g_desktopRename = DesktopRenameState{};
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint();
#else
            g_needsRedraw = true;
#endif
        }

        bool Compositor::beginDesktopFolderRename(int index) {
            if (index < 0 || index >= (int)g_items.size()) return false;
            const DesktopItem& item = g_items[index];
            if (!desktopFolderRenameable(item)) {
                Logger::write(LogLevel::Warn, "Desktop rename ignored for non-folder item: " + desktopLayoutKey(item));
                return false;
            }

            if (g_desktopRename.active && g_desktopRename.itemIndex == index) {
                return true;
            }

            if (g_desktopRename.active) {
                cancelDesktopFolderRename();
            }

            g_desktopRename.active = true;
            g_desktopRename.itemIndex = index;
            g_desktopRename.originalLayoutKey = desktopLayoutKey(item);
            g_desktopRename.originalPath = item.path;
            g_desktopRename.originalLabel = item.label;
            g_desktopRename.buffer = DesktopFolderResolver::TrimAsciiWhitespace(item.label);
            g_desktopRename.caretPos = g_desktopRename.buffer.size();
            SelectDesktopIcon(index, false);
            Logger::write(LogLevel::Info, "Desktop rename started: " + g_desktopRename.originalLayoutKey);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint();
#else
            g_needsRedraw = true;
#endif
            return true;
        }

        bool Compositor::handleDesktopFolderRenameChar(char32_t ch) {
            if (!g_desktopRename.active) return false;
            if (ch < 32 || ch > 126) return true;
            if (g_desktopRename.buffer.size() >= desktopFolderRenameMaxLength()) return true;
            char c = static_cast<char>(ch);
            if (c == '/' || c == '\\') return true;
            if (g_desktopRename.caretPos > g_desktopRename.buffer.size()) g_desktopRename.caretPos = g_desktopRename.buffer.size();
            g_desktopRename.buffer.insert(g_desktopRename.buffer.begin() + static_cast<std::ptrdiff_t>(g_desktopRename.caretPos), c);
            ++g_desktopRename.caretPos;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint();
#else
            g_needsRedraw = true;
#endif
            return true;
        }

        bool Compositor::handleDesktopFolderRenameKeyDown(uint32_t key) {
            if (!g_desktopRename.active) return false;

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            const uint32_t kBack = VK_BACK;
            const uint32_t kDelete = VK_DELETE;
            const uint32_t kLeft = VK_LEFT;
            const uint32_t kRight = VK_RIGHT;
            const uint32_t kHome = VK_HOME;
            const uint32_t kEnd = VK_END;
            const uint32_t kEnter = VK_RETURN;
            const uint32_t kEscape = VK_ESCAPE;
#else
            const uint32_t kBack = '\b';
            const uint32_t kDelete = shell::KEY_DELETE;
            const uint32_t kLeft = shell::KEY_LEFT;
            const uint32_t kRight = shell::KEY_RIGHT;
            const uint32_t kHome = shell::KEY_HOME;
            const uint32_t kEnd = shell::KEY_END;
            const uint32_t kEnter = '\n';
            const uint32_t kEscape = 27;
#endif

            if (key == kEscape) {
                cancelDesktopFolderRename();
                return true;
            }

            if (key == kEnter) {
                std::string trimmedName;
                std::string validationError;
                if (!DesktopFolderResolver::ValidateRenameName(g_desktopRename.buffer, trimmedName, validationError)) {
                    Logger::write(LogLevel::Warn, std::string("Desktop rename validation failed: ") + validationError);
                    NotificationManager::Add(validationError, NotificationLevel::Error);
                    return true;
                }

                const DesktopItem item = g_items[g_desktopRename.itemIndex];
                if (!desktopFolderRenameable(item)) {
                    Logger::write(LogLevel::Warn, "Desktop rename commit aborted: item is no longer renameable");
                    cancelDesktopFolderRename();
                    return true;
                }

                const std::string parentPath = DesktopFolderResolver::ParentVirtualPath(item.path);
                const std::string newVirtualPath = DesktopFolderResolver::JoinVirtualPath(parentPath, trimmedName);
                const std::string normalizedOldPath = normalizeHostedVirtualPath(g_desktopRename.originalPath.empty() ? item.path : g_desktopRename.originalPath);
                const std::string normalizedNewPath = normalizeHostedVirtualPath(newVirtualPath);

                if (normalizedNewPath == normalizedOldPath) {
                    Logger::write(LogLevel::Info, "Desktop rename resolved to the existing name; no filesystem change required");
                    cancelDesktopFolderRename();
                    return true;
                }

                std::error_code ec;
                const std::filesystem::path oldHostPath = hostedPathForVirtual(normalizedOldPath);
                const std::filesystem::path newHostPath = hostedPathForVirtual(normalizedNewPath);
                if (std::filesystem::exists(newHostPath, ec)) {
                    if (ec) {
                        const std::string error = std::string("Rename failed: ") + ec.message();
                        Logger::write(LogLevel::Warn, "Desktop rename destination check failed: " + error);
                        NotificationManager::Add(error, NotificationLevel::Error);
                        return true;
                    }
                    const std::string error = "A folder named '" + trimmedName + "' already exists";
                    Logger::write(LogLevel::Warn, "Desktop rename rejected: " + error);
                    NotificationManager::Add(error, NotificationLevel::Error);
                    return true;
                }

                ec.clear();
                std::filesystem::rename(oldHostPath, newHostPath, ec);
                if (ec) {
                    const std::string error = std::string("Rename failed: ") + ec.message();
                    Logger::write(LogLevel::Warn, "Desktop rename filesystem error: " + error);
                    NotificationManager::Add(error, NotificationLevel::Error);
                    return true;
                }

                const std::string newLayoutKey = std::string("desktop-folder:") + normalizedNewPath;
                for (auto& pos : g_cfg.iconPositions) {
                    if (pos.name == g_desktopRename.originalLayoutKey) {
                        pos.name = newLayoutKey;
                    }
                }

                refreshDesktopItems();
                saveDesktopConfig();

                for (int i = 0; i < (int)g_items.size(); ++i) {
                    if (desktopLayoutKey(g_items[i]) == newLayoutKey) {
                        ClearDesktopIconSelection();
                        SelectDesktopIcon(i, false);
                        break;
                    }
                }

                Logger::write(LogLevel::Info, "Desktop rename committed: " + g_desktopRename.originalLayoutKey + " -> " + newLayoutKey);
                g_desktopRename = DesktopRenameState{};
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                requestRepaint();
#else
                g_needsRedraw = true;
#endif
                return true;
            }

            if (key == kBack) {
                if (g_desktopRename.caretPos > 0 && g_desktopRename.caretPos <= g_desktopRename.buffer.size()) {
                    g_desktopRename.buffer.erase(g_desktopRename.buffer.begin() + static_cast<std::ptrdiff_t>(g_desktopRename.caretPos - 1));
                    --g_desktopRename.caretPos;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    requestRepaint();
#else
                    g_needsRedraw = true;
#endif
                }
                return true;
            }

            if (key == kDelete) {
                if (g_desktopRename.caretPos < g_desktopRename.buffer.size()) {
                    g_desktopRename.buffer.erase(g_desktopRename.buffer.begin() + static_cast<std::ptrdiff_t>(g_desktopRename.caretPos));
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    requestRepaint();
#else
                    g_needsRedraw = true;
#endif
                }
                return true;
            }

            if (key == kLeft) {
                if (g_desktopRename.caretPos > 0) {
                    --g_desktopRename.caretPos;
                    requestRepaint();
                }
                return true;
            }

            if (key == kRight) {
                if (g_desktopRename.caretPos < g_desktopRename.buffer.size()) {
                    ++g_desktopRename.caretPos;
                    requestRepaint();
                }
                return true;
            }

            if (key == kHome) {
                g_desktopRename.caretPos = 0;
                requestRepaint();
                return true;
            }

            if (key == kEnd) {
                g_desktopRename.caretPos = g_desktopRename.buffer.size();
                requestRepaint();
                return true;
            }

            return true;
        }

        bool Compositor::hostedDesktopCanNavigateTo(const std::string& path) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            const std::string normalized = normalizeHostedVirtualPath(path);
            if (!hostedDesktopIsWithinLiveRoot(normalized)) {
                Logger::write(LogLevel::Warn, "Hosted desktop navigation rejected outside live root: " + normalized);
                return false;
            }

            std::string ensureError;
            const bool createIfMissing = isDesktopFolderRootPath(normalized);
            if (!DesktopFolderResolver::EnsureExists(normalized, ensureError, createIfMissing)) {
                Logger::write(LogLevel::Warn, "Hosted desktop navigation target unavailable: " + ensureError);
                return false;
            }

            return true;
#else
            (void)path;
            return false;
#endif
        }

        std::string Compositor::hostedDesktopCurrentPath() {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            return normalizeHostedVirtualPath(g_hostedDesktopDirectoryPath.empty()
                ? DesktopFolderResolver::VirtualPath()
                : g_hostedDesktopDirectoryPath);
#else
            return DesktopFolderResolver::VirtualPath();
#endif
        }

        bool Compositor::hostedDesktopSetCurrentPath(const std::string& path, bool pushHistory) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            const std::string normalized = normalizeHostedVirtualPath(path);
            if (!hostedDesktopCanNavigateTo(normalized)) return false;
            const std::string current = normalizeHostedVirtualPath(g_hostedDesktopDirectoryPath);
            if (normalized == current) {
                Logger::write(LogLevel::Info, "Hosted desktop navigation already at path=" + normalized);
                return true;
            }

            if (pushHistory && !current.empty() && current != normalized) {
                g_hostedDesktopBackHistory.push_back(current);
            }
            g_hostedDesktopDirectoryPath = normalized;
            Logger::write(LogLevel::Info, "Hosted desktop current path=" + g_hostedDesktopDirectoryPath);
            refreshDesktopItems();
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint();
#endif
            return true;
#else
            (void)path;
            (void)pushHistory;
            return false;
#endif
        }

        bool Compositor::hostedDesktopGoBack() {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (g_hostedDesktopBackHistory.empty()) {
                Logger::write(LogLevel::Info, "Hosted desktop back navigation ignored: no history");
                return false;
            }

            const std::string target = g_hostedDesktopBackHistory.back();
            g_hostedDesktopBackHistory.pop_back();
            Logger::write(LogLevel::Info, "Hosted desktop navigating back to " + target);
            return hostedDesktopSetCurrentPath(target, false);
#else
            return false;
#endif
        }

        bool Compositor::hostedDesktopGoHome() {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            const std::string root = hostedDesktopRootPath();
            Logger::write(LogLevel::Info, "Hosted desktop navigating home to " + root);
            return hostedDesktopSetCurrentPath(root, true);
#else
            return false;
#endif
        }

        void Compositor::openDesktopItem(int index) {
            if (index < 0 || index >= (int)g_items.size()) return;
            const DesktopItem& item = g_items[index];
            Logger::write(LogLevel::Info, std::string("Desktop item open requested: ") + desktopLayoutKey(item));

            std::string err;
            if (item.kind == DesktopItemKind::SystemObject) {
                switch (item.systemObject) {
                    case DesktopSystemObjectKind::Trash:
                        launchAction("Trash");
                        return;
                    case DesktopSystemObjectKind::ThisSystem:
                        if (DesktopService::OpenFilesystemEntry("/", true, err, false)) return;
                        return;
                    case DesktopSystemObjectKind::FileManager:
                    case DesktopSystemObjectKind::FileExplorer:
                        if (DesktopService::LaunchApp("Files", err, false)) return;
                        return;
                    case DesktopSystemObjectKind::SystemSettings:
                        launchAction("ControlPanel");
                        return;
                    case DesktopSystemObjectKind::DesktopBack:
                        if (hostedDesktopGoBack()) return;
                        err = "No previous hosted desktop folder";
                        break;
                    case DesktopSystemObjectKind::DesktopHome:
                        if (hostedDesktopGoHome()) return;
                        err = "Unable to return to hosted desktop root";
                        break;
                    default:
                        err = "Unknown system desktop object: " + item.label;
                        break;
                }
            } else if (item.kind == DesktopItemKind::FilesystemEntry) {
                if (item.isDirectory) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    if (hostedDesktopSetCurrentPath(item.path, true)) return;
#endif
                }
                if (DesktopService::OpenFilesystemEntry(item.path, item.isDirectory, err)) return;
            } else if (item.kind == DesktopItemKind::Shortcut && item.shortcutType == "App") {
                const RegisteredDesktopApp* app = findDesktopAppByNameOrId(item.targetAppId);
                if (!app) {
                    err = "Shortcut target not found";
                } else {
                    Logger::write(LogLevel::Info, "Desktop shortcut launched: " + desktopLayoutKey(item) + " -> " + app->displayName);
                    logDesktopShortcutLaunchTargetShadowDiagnostic(item.label, item.targetAppId, app->displayName);
                    // Desktop shortcuts persist targetAppId, so activation must preserve
                    // that canonical identity instead of converting back to a label.
                    launchAction(item.targetAppId);
                    return;
                }
            } else if (item.kind == DesktopItemKind::Shortcut && (item.shortcutType == "File" || item.shortcutType == "Folder")) {
                const std::string normalized = normalizeHostedVirtualPath(item.path);
                std::error_code ec;
                std::filesystem::path hostPath = hostedPathForVirtual(normalized);
                if (!std::filesystem::exists(hostPath, ec) || ec) {
                    err = "Shortcut target missing";
                } else {
                    bool isDirectory = item.shortcutType == "Folder";
                    Logger::write(LogLevel::Info, "Desktop shortcut opened: " + desktopLayoutKey(item));
                    if (DesktopService::OpenFilesystemEntry(normalized, isDirectory, err)) return;
                }
            } else {
                err = "Desktop shortcuts are not implemented yet";
            }

            Logger::write(LogLevel::Warn, "Desktop item open failed: " + err);
            NotificationManager::Add(err.empty() ? "Unable to open desktop item" : err, NotificationLevel::Error);
        }

        void Compositor::requestDesktopRefresh() {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            Logger::write(LogLevel::Info,
                std::string("Desktop icon refresh requested; trash items=") + std::to_string(hostedTrashItemCount()));
            refreshDesktopItems();
            requestRepaint();
#endif
        }

        bool Compositor::showFolderOnHostedDesktop(const std::string& path) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            const std::string normalized = normalizeHostedVirtualPath(path);
            Logger::write(LogLevel::Info, "Hosted desktop show-on-desktop requested path=" + normalized);
            return hostedDesktopSetCurrentPath(normalized, true);
#else
            (void)path;
            return false;
#endif
        }

        bool Compositor::hostedDesktopUsesCompactIconLayout() {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            return !isDesktopFolderRootPath(g_hostedDesktopDirectoryPath) && g_cfg.smallLiveDesktopFolderIcons;
#else
            return false;
#endif
        }

        bool Compositor::hostedDesktopPrefersCompactFolderIcons() {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            return g_cfg.smallLiveDesktopFolderIcons;
#else
            return false;
#endif
        }

        bool Compositor::setHostedDesktopPrefersCompactFolderIcons(bool smallIcons) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (g_cfg.smallLiveDesktopFolderIcons == smallIcons) {
                Logger::write(LogLevel::Info,
                    std::string("Hosted desktop folder icon preference unchanged: ") + (smallIcons ? "small" : "normal"));
                return false;
            }
            g_cfg.smallLiveDesktopFolderIcons = smallIcons;
            g_cfg.taskbarPosition = taskbarPositionName(g_taskbarPosition);
            saveDesktopConfig();
            refreshDesktopItems();
            invalidate(0);
            Logger::write(LogLevel::Info,
                std::string("Hosted desktop folder icon preference set: ") + (smallIcons ? "small" : "normal"));
            return true;
#else
            (void)smallIcons;
            return false;
#endif
        }

        bool Compositor::hostedDesktopAutoArrangeIcons() {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            return g_cfg.autoArrangeDesktopIcons;
#else
            return false;
#endif
        }

        bool Compositor::setHostedDesktopAutoArrangeIcons(bool enabled) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (g_cfg.autoArrangeDesktopIcons == enabled) {
                Logger::write(LogLevel::Info,
                    std::string("Hosted desktop auto-arrange preference unchanged: ") + (enabled ? "enabled" : "disabled"));
                return false;
            }
            g_cfg.autoArrangeDesktopIcons = enabled;
            g_cfg.taskbarPosition = taskbarPositionName(g_taskbarPosition);
            saveDesktopConfig();
            refreshDesktopItems();
            invalidate(0);
            Logger::write(LogLevel::Info,
                std::string("Hosted desktop auto-arrange preference set: ") + (enabled ? "enabled" : "disabled"));
            return true;
#else
            (void)enabled;
            return false;
#endif
        }

        void Compositor::arrangeHostedDesktopIcons() {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            arrangeDesktopIconsInGrid(g_items);
            g_cfg.iconPositions.clear();
            for (const auto& item : g_items) {
                DesktopIconPos pos;
                pos.name = desktopLayoutKey(item);
                pos.x = item.ix;
                pos.y = item.iy;
                g_cfg.iconPositions.push_back(pos);
            }
            saveDesktopConfig();
            invalidate(0);
            Logger::write(LogLevel::Info, "Hosted desktop icons arranged into grid");
#endif
        }

        void Compositor::ClearDesktopIconSelection( ) {
            bool hadSelection = !g_selectedDesktopIconIndices.empty( );
            for (int idx : g_selectedDesktopIconIndices) {
                if (idx >= 0 && idx < (int)g_items.size( )) g_items[idx].selected = false;
            }
            for (auto& item : g_items) item.selected = false;
            g_selectedDesktopIconIndices.clear( );
            g_lastSelectedDesktopIconIndex = -1;
            if (hadSelection) Logger::write(LogLevel::Info, "Desktop icon selection cleared");
        }

        void Compositor::SelectDesktopIcon(int index, bool additive) {
            if (index < 0 || index >= (int)g_items.size( )) return;
            if (!additive) ClearDesktopIconSelection( );
            g_items[index].selected = true;
            g_selectedDesktopIconIndices.insert(index);
            g_lastSelectedDesktopIconIndex = index;
            Logger::write(LogLevel::Info, std::string("Desktop icon selected: ") + g_items[index].label + " count=" + std::to_string(g_selectedDesktopIconIndices.size( )));
        }

        void Compositor::ToggleDesktopIconSelection(int index) {
            if (index < 0 || index >= (int)g_items.size( )) return;
            auto it = g_selectedDesktopIconIndices.find(index);
            if (it != g_selectedDesktopIconIndices.end( )) {
                g_selectedDesktopIconIndices.erase(it);
                g_items[index].selected = false;
                if (g_lastSelectedDesktopIconIndex == index) {
                    g_lastSelectedDesktopIconIndex = g_selectedDesktopIconIndices.empty( ) ? -1 : *g_selectedDesktopIconIndices.rbegin( );
                }
                Logger::write(LogLevel::Info, std::string("Desktop icon deselected: ") + g_items[index].label + " count=" + std::to_string(g_selectedDesktopIconIndices.size( )));
            } else {
                g_items[index].selected = true;
                g_selectedDesktopIconIndices.insert(index);
                g_lastSelectedDesktopIconIndex = index;
                Logger::write(LogLevel::Info, std::string("Desktop icon toggled selected: ") + g_items[index].label + " count=" + std::to_string(g_selectedDesktopIconIndices.size( )));
            }
        }

        void Compositor::SelectDesktopIconRange(int startIndex, int endIndex) {
            if (g_items.empty( )) return;
            if (startIndex < 0 || startIndex >= (int)g_items.size( )) startIndex = endIndex;
            if (endIndex < 0 || endIndex >= (int)g_items.size( )) return;
            ClearDesktopIconSelection( );
            int first = std::min(startIndex, endIndex);
            int last = std::max(startIndex, endIndex);
            for (int i = first; i <= last; ++i) {
                g_items[i].selected = true;
                g_selectedDesktopIconIndices.insert(i);
            }
            g_lastSelectedDesktopIconIndex = endIndex;
            Logger::write(LogLevel::Info, "Desktop icon range selected: " + std::to_string(first) + "-" + std::to_string(last) + " count=" + std::to_string(g_selectedDesktopIconIndices.size( )));
        }

        std::vector<int> Compositor::GetSelectedDesktopIconIndices( ) {
            return std::vector<int>(g_selectedDesktopIconIndices.begin( ), g_selectedDesktopIconIndices.end( ));
        }

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        bool Compositor::IsCtrlDown( ) {
            // Hosted compositor receives Win32 mouse messages; GetKeyState is the local modifier source.
            return (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        }

        bool Compositor::IsShiftDown( ) {
            // Hosted compositor receives Win32 mouse messages; GetKeyState is the local modifier source.
            return (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        }

        RECT Compositor::GetDesktopIconBounds(int index) {
            if (index < 0 || index >= (int)g_items.size( )) return RECT{ 0,0,0,0 };
            const DesktopGridMetrics metrics = desktopGridMetrics();
            const int cellH = desktopIconCellHeightForItem(g_items[index], metrics);
            return RECT{ g_items[index].ix, g_items[index].iy, g_items[index].ix + metrics.cellW, g_items[index].iy + cellH };
        }

        int Compositor::HitTestDesktopIcon(int mouseX, int mouseY) {
            for (int i = 0; i < (int)g_items.size( ); ++i) {
                RECT bounds = GetDesktopIconBounds(i);
                if (mouseX >= bounds.left && mouseX < bounds.right && mouseY >= bounds.top && mouseY < bounds.bottom) return i;
            }
            return -1;
        }

        static RECT normalizedRect(int x1, int y1, int x2, int y2) {
            return RECT{ std::min(x1, x2), std::min(y1, y2), std::max(x1, x2), std::max(y1, y2) };
        }

        void Compositor::SelectIconsInRectangle(const RECT& selectionRect, bool additive) {
            std::set<int> before = g_selectedDesktopIconIndices;
            if (!additive) {
                for (int idx : g_selectedDesktopIconIndices) {
                    if (idx >= 0 && idx < (int)g_items.size( )) g_items[idx].selected = false;
                }
                g_selectedDesktopIconIndices.clear( );
                g_lastSelectedDesktopIconIndex = -1;
            }
            for (int i = 0; i < (int)g_items.size( ); ++i) {
                RECT iconBounds = GetDesktopIconBounds(i);
                RECT intersection{};
                if (IntersectRect(&intersection, &selectionRect, &iconBounds)) {
                    g_items[i].selected = true;
                    g_selectedDesktopIconIndices.insert(i);
                    g_lastSelectedDesktopIconIndex = i;
                }
            }
            if (before != g_selectedDesktopIconIndices) {
                Logger::write(LogLevel::Info, "Desktop drag selection count=" + std::to_string(g_selectedDesktopIconIndices.size( )));
            }
        }
#endif

        WinInfo* Compositor::hitWindowAt(int mx, int my) { for (int idx = (int)g_z.size( ) - 1; idx >= 0; --idx) { uint64_t wid = g_z[idx]; auto it = g_windows.find(wid); if (it == g_windows.end( )) continue; WinInfo& w = it->second; if (w.minimized || w.tombstoned) continue; if (mx >= w.x && mx < w.x + w.w && my >= w.y && my < w.y + w.h) return &w; } return nullptr; }
        bool Compositor::isDialogTitle(const std::string& title) { return title == "Save As" || title == "Open" || title == "Unsaved Changes"; }
        bool Compositor::blockInputBehindModal(int mx, int my) { if (g_modalWindow == 0) return false; auto modalIt = g_windows.find(g_modalWindow); if (modalIt == g_windows.end( ) || modalIt->second.minimized || modalIt->second.tombstoned) { g_modalWindow = 0; return false; } WinInfo& modal = modalIt->second; bool inside = mx >= modal.x && mx < modal.x + modal.w && my >= modal.y && my < modal.y + modal.h; if (!inside) { for (auto it = g_z.begin( ); it != g_z.end( ); ++it) { if (*it == modal.id) { g_z.erase(it); break; } } g_z.push_back(modal.id); g_focus = modal.id; return true; } return false; }
        uint64_t Compositor::inputOwnerPid() { uint64_t ownerPid = 0; uint64_t focusId = g_modalWindow ? g_modalWindow : g_focus; auto it = g_windows.find(focusId); if (it != g_windows.end( ) && !it->second.minimized && !it->second.tombstoned) { ownerPid = it->second.ownerPid; } return ownerPid; }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        struct HostedTaskbarThumbnail {
            uint64_t windowId{0};
            uint64_t generation{0};
            int width{0};
            int height{0};
            bool occupied{false};
            std::array<uint32_t, 176 * 100> pixels{};
        };
        static std::array<HostedTaskbarThumbnail, 4> g_taskbarThumbnailCache{};
        static size_t g_taskbarThumbnailReplaceIndex = 0;

        static void invalidateHostedTaskbarThumbnail(uint64_t windowId) {
            for (HostedTaskbarThumbnail& item : g_taskbarThumbnailCache) {
                if (item.occupied && item.windowId == windowId) item.occupied = false;
            }
        }

        static std::vector<TaskbarButtonRect> hostedTaskbarButtonLayout(
            const std::vector<TaskbarApplicationEntry>& entries, const WorkRect& tb, const DesktopTheme& theme) {
            const bool vertical = g_taskbarPosition == TaskbarPosition::Left || g_taskbarPosition == TaskbarPosition::Right;
            const int thickness = hostedTaskbarThickness(tb.right - tb.left, tb.bottom - tb.top);
            const bool showLabels = g_taskbarPresentation == TaskbarPresentation::IconsAndLabels;
            std::vector<int> preferredWidths;
            preferredWidths.reserve(entries.size());
            for (const TaskbarApplicationEntry& entry : entries) {
                const std::string label = entry.label.empty() ? "Window" : entry.label;
                int width = showLabels
                    ? measureUiText(label.c_str(), static_cast<int>(label.size()), FontRole::Small) +
                        theme.taskbarItemPadding * 2 + 22
                    : thickness;
                if (showLabels && entry.windowCount() > 1) width += 12;
                preferredWidths.push_back(showLabels ? std::max(64, std::min(180, width)) : std::max(32, thickness));
            }
            const int startX = vertical ? tb.left + 4 : tb.left + (g_taskbarSizeMode == TaskbarSizeMode::Compact ? thickness + 8 : 216);
            const int startY = vertical ? tb.top + thickness + 8 : tb.top + 6;
            const int reservedRight = vertical ? 0 : 184;
            WorkRect buttonArea = tb;
            if (vertical) buttonArea.bottom = std::max(buttonArea.top, buttonArea.bottom - 44);
            const int buttonHeight = vertical ? std::max(24, thickness - 8) : std::max(22, thickness - 12);
            return LayoutTaskbarButtons(preferredWidths, buttonArea.left, buttonArea.top, buttonArea.right, buttonArea.bottom,
                vertical, startX, startY, vertical ? 4 : theme.taskbarItemPadding / 2,
                reservedRight, buttonHeight, showLabels ? 56 : std::max(32, thickness));
        }

        static TaskbarRect hostedTaskbarDisplayBounds(const DisplayViewport& viewport) {
            return TaskbarRect{viewport.originX, viewport.originY,
                viewport.originX + viewport.width, viewport.originY + viewport.height};
        }

        static std::vector<std::string> hostedTaskbarSettingsLabels()
        {
            return {
                "Position: " + std::string(TaskbarDockName(static_cast<TaskbarDock>(g_taskbarPosition))),
                "Size: " + std::string(TaskbarSizeModeName(g_taskbarSizeMode)),
                std::string("Auto-hide: ") + (g_taskbarAutoHide ? "On" : "Off"),
                std::string("Application labels: ") +
                    (g_taskbarPresentation == TaskbarPresentation::IconsAndLabels ? "On" : "Off"),
                std::string("Application previews: ") + (g_taskbarShowPreviews ? "On" : "Off"),
                std::string("Activity indicators: ") + (g_taskbarShowActivity ? "On" : "Off")
            };
        }

        static void openHostedTaskbarSettingsMenu(int mx, int my, const DisplayViewport& viewport)
        {
            const TaskbarRect bounds = hostedTaskbarDisplayBounds(viewport);
            const int width = std::min(264, bounds.width());
            const int height = std::min(kTaskbarSettingsHeaderHeight + kTaskbarSettingsRowCount * kTaskbarSettingsRowHeight + 8,
                bounds.height());
            if (width <= 0 || height <= 0) return;
            const int left = std::clamp(mx, bounds.left, bounds.right - width);
            const int top = std::clamp(my, bounds.top, bounds.bottom - height);
            g_taskbarSettingsRect = TaskbarRect{left, top, left + width, top + height};
            g_taskbarSettingsVisible = true;
            g_taskbarAutoHideController.reset();
        }

        static bool hostedTaskbarPointInPreview(int x, int y,
            const std::vector<TaskbarApplicationEntry>& entries,
            const std::vector<TaskbarButtonRect>& buttons,
            const TaskbarRect& displayBounds);

        static bool updateHostedTaskbarPreviewHover(
            int mx, int my, const DisplayVirtualDesktop& desktop,
            const DisplayViewport& viewport, int fallbackWidth, int fallbackHeight,
            bool popupSuppressed, bool& pointerOverPreview) {
            const std::string previousAppId = g_taskbarPreviewAppId;
            const uint64_t previousWindowId = g_taskbarPreviewWindowId;
            pointerOverPreview = false;
            if (!g_taskbarShowPreviews || RightClickMenu::IsVisible() || popupSuppressed ||
                !hostedPrimaryTaskbarVisibleInViewport(desktop, viewport)) {
                g_taskbarPreviewAppId.clear();
                g_taskbarPreviewWindowId = 0;
                return !previousAppId.empty() || previousWindowId != 0;
            }
            const DesktopTheme& theme = GetCurrentDesktopTheme();
            const WorkRect taskbar = taskbarWorkRectForViewport(desktop, viewport, fallbackWidth, fallbackHeight);
            const std::vector<TaskbarApplicationEntry> entries = Compositor::taskbarApplications();
            const std::vector<TaskbarButtonRect> buttons = hostedTaskbarButtonLayout(entries, taskbar, theme);
            const TaskbarRect displayBounds = hostedTaskbarDisplayBounds(viewport);
            TaskbarPreviewHoverState currentState;
            for (size_t i = 0; i < entries.size(); ++i) {
                const TaskbarApplicationEntry& entry = entries[i];
                if ((!g_taskbarPreviewAppId.empty() && entry.appId == g_taskbarPreviewAppId) ||
                    (g_taskbarPreviewAppId.empty() && g_taskbarPreviewWindowId != 0 &&
                     std::any_of(entry.windows.begin(), entry.windows.end(), [](const TaskbarWindowSnapshot& window) {
                         return window.id == g_taskbarPreviewWindowId;
                     }))) {
                    currentState.entryIndex = i;
                    break;
                }
            }
            const size_t hit = HitTestTaskbarButton(buttons, mx, my);
            const bool pointerInsideCurrentPreview = currentState.visible() &&
                hostedTaskbarPointInPreview(mx, my, entries, buttons, displayBounds);
            const bool hoveredEntryRunning = hit < entries.size() && entries[hit].running();
            const TaskbarPreviewHoverState nextState = DecideTaskbarPreviewHoverTransition(
                currentState, hit, entries.size(), hoveredEntryRunning,
                pointerInsideCurrentPreview, false);
            if (nextState.visible()) {
                const TaskbarApplicationEntry& entry = entries[nextState.entryIndex];
                g_taskbarPreviewAppId = entry.appId;
                g_taskbarPreviewWindowId = entry.appId.empty()
                    ? TaskbarEntryPrimaryWindowId(entry) : 0;
                if (previousAppId != g_taskbarPreviewAppId || previousWindowId != g_taskbarPreviewWindowId)
                    g_taskbarPreviewHoverTicks = nowMs();
            } else {
                g_taskbarPreviewAppId.clear();
                g_taskbarPreviewWindowId = 0;
            }
            pointerOverPreview = nextState.visible() &&
                hostedTaskbarPointInPreview(mx, my, entries, buttons, displayBounds);
            return previousAppId != g_taskbarPreviewAppId || previousWindowId != g_taskbarPreviewWindowId;
        }

        struct HostedTaskbarPreviewCard {
            TaskbarRect bounds{};
            uint64_t windowId{0};
        };

        struct HostedTaskbarPreviewLayout {
            TaskbarRect bounds{};
            std::array<HostedTaskbarPreviewCard, 4> cards{};
            size_t count{0};
            size_t entryIndex{static_cast<size_t>(-1)};
        };

        static COLORREF hostedTaskbarColor(uint32_t value) {
            return RGB((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
        }

        static void drawBitmapCentered(HDC dc, HBITMAP hb, RECT r);

        static size_t hostedTaskbarPreviewEntryIndex(const std::vector<TaskbarApplicationEntry>& entries) {
            if (g_taskbarPreviewAppId.empty() && g_taskbarPreviewWindowId == 0) return static_cast<size_t>(-1);
            for (size_t i = 0; i < entries.size(); ++i) {
                const TaskbarApplicationEntry& entry = entries[i];
                if (entry.windows.empty()) continue;
                if (!g_taskbarPreviewAppId.empty() && entry.appId == g_taskbarPreviewAppId) return i;
                if (g_taskbarPreviewAppId.empty()) {
                    for (const TaskbarWindowSnapshot& window : entry.windows) {
                        if (window.id == g_taskbarPreviewWindowId) return i;
                    }
                }
            }
            return static_cast<size_t>(-1);
        }

        static HostedTaskbarPreviewLayout hostedTaskbarPreviewLayout(
            const std::vector<TaskbarApplicationEntry>& entries,
            const std::vector<TaskbarButtonRect>& buttons,
            const TaskbarRect& displayBounds) {
            HostedTaskbarPreviewLayout layout;
            const size_t entryIndex = hostedTaskbarPreviewEntryIndex(entries);
            if (entryIndex >= entries.size()) {
                g_taskbarPreviewAppId.clear();
                g_taskbarPreviewWindowId = 0;
                return layout;
            }
            const TaskbarApplicationEntry& entry = entries[entryIndex];
            const auto button = std::find_if(buttons.begin(), buttons.end(), [entryIndex](const TaskbarButtonRect& item) {
                return item.entryIndex == entryIndex;
            });
            if (button == buttons.end()) return layout;
            const TaskbarRect anchor{button->left, button->top, button->right, button->bottom};
            const bool vertical = g_taskbarPosition == TaskbarPosition::Left || g_taskbarPosition == TaskbarPosition::Right;
            const TaskbarDockEdge edge = g_taskbarPosition == TaskbarPosition::Top ? TaskbarDockEdge::Top :
                g_taskbarPosition == TaskbarPosition::Left ? TaskbarDockEdge::Left :
                g_taskbarPosition == TaskbarPosition::Right ? TaskbarDockEdge::Right : TaskbarDockEdge::Bottom;
            const size_t desiredCount = std::min<size_t>(4, entry.windows.size());
            if (desiredCount == 0) return layout;
            const int cardPreferredW = desiredCount == 1 ? 264 : 188;
            const int requestedWidth = static_cast<int>(desiredCount) * cardPreferredW +
                static_cast<int>(desiredCount + 1) * 8;
            const TaskbarRect popup = PositionTaskbarPopup(anchor, displayBounds,
                requestedWidth, 184, edge, 0);
            if (popup.empty()) return layout;
            const int gap = 8;
            const int padding = 8;
            const int usableWidth = popup.right - popup.left - padding * 2;
            const int capacity = desiredCount == 1 ? 1 : std::max(1, (usableWidth + gap) / (cardPreferredW + gap));
            layout.count = std::min<size_t>(desiredCount, static_cast<size_t>(capacity));
            if (layout.count == 0) return HostedTaskbarPreviewLayout{};
            const int cardWidth = (usableWidth - static_cast<int>(layout.count - 1) * gap) /
                static_cast<int>(layout.count);
            const int cardHeight = popup.bottom - popup.top - padding * 2;
            for (size_t i = 0; i < layout.count; ++i) {
                const TaskbarWindowSnapshot& window = entry.windows[i];
                const int left = popup.left + padding + static_cast<int>(i) * (cardWidth + gap);
                layout.cards[i] = {{left, popup.top + padding, left + cardWidth, popup.top + padding + cardHeight}, window.id};
            }
            layout.bounds = popup;
            layout.entryIndex = entryIndex;
            (void)vertical;
            return layout;
        }

        bool Compositor::taskbarPreviewPixels(uint64_t windowId, const uint32_t*& pixels, int& width, int& height) {
            pixels = nullptr;
            width = 0;
            height = 0;
            std::lock_guard<std::mutex> lock(g_lock);
            const auto found = g_windows.find(windowId);
            if (found == g_windows.end()) return false;
            const WinInfo& window = found->second;
            if (!window.hasFrame) return false;
            const FrameSurfaceItem& source = window.captureFrozen ? window.captureFrozenFrame : window.frame;
            if (source.pixelFormat != gui::kPixelFormatXrgb8888 || source.w <= 0 || source.h <= 0 ||
                source.w > 4096 || source.h > 4096 || source.strideBytes < static_cast<uint32_t>(source.w) * 4u) return false;
            const uint64_t required = static_cast<uint64_t>(source.strideBytes) * static_cast<uint64_t>(source.h);
            if (required == 0 || required > 16ull * 1024ull * 1024ull || source.pixels.size() < required) return false;

            int thumbW = 0;
            int thumbH = 0;
            if (!ComputeTaskbarThumbnailSize(source.w, source.h, 176, 100, thumbW, thumbH)) return false;
            const uint64_t generation = window.captureFrozen ? window.captureFrozenGeneration : window.frameGeneration;
            HostedTaskbarThumbnail* cache = nullptr;
            for (HostedTaskbarThumbnail& item : g_taskbarThumbnailCache) {
                if (item.occupied && item.windowId == windowId && item.generation != generation) item.occupied = false;
                if (item.occupied && item.windowId == windowId && item.generation == generation &&
                    item.width == thumbW && item.height == thumbH) {
                    cache = &item;
                    break;
                }
            }
            if (!cache) {
                cache = &g_taskbarThumbnailCache[g_taskbarThumbnailReplaceIndex++ % g_taskbarThumbnailCache.size()];
                cache->occupied = false;
                for (int y = 0; y < thumbH; ++y) {
                    const uint64_t sourceY = static_cast<uint64_t>(y) * static_cast<uint64_t>(source.h) /
                        static_cast<uint64_t>(thumbH);
                    for (int x = 0; x < thumbW; ++x) {
                        const uint64_t sourceX = static_cast<uint64_t>(x) * static_cast<uint64_t>(source.w) /
                            static_cast<uint64_t>(thumbW);
                        const uint64_t offset = sourceY * source.strideBytes + sourceX * 4u;
                        if (offset + 4u > source.pixels.size()) return false;
                        uint32_t color = 0;
                        std::memcpy(&color, source.pixels.data() + static_cast<size_t>(offset), sizeof(color));
                        cache->pixels[static_cast<size_t>(y) * 176u + static_cast<size_t>(x)] = color & 0x00FFFFFFu;
                    }
                }
                cache->windowId = windowId;
                cache->generation = generation;
                cache->width = thumbW;
                cache->height = thumbH;
                cache->occupied = true;
            }
            pixels = cache->pixels.data();
            width = cache->width;
            height = cache->height;
            return true;
        }

        bool Compositor::taskbarWindowPreviewState(uint64_t windowId, bool& minimized, bool& focused, HBITMAP& icon) {
            std::lock_guard<std::mutex> lock(g_lock);
            const auto found = g_windows.find(windowId);
            if (found == g_windows.end()) return false;
            minimized = found->second.minimized || found->second.tombstoned;
            focused = found->second.id == g_focus;
            if (found->second.taskbarIcon) icon = found->second.taskbarIcon;
            return true;
        }

        static bool hostedTaskbarPointInPreview(int x, int y,
            const std::vector<TaskbarApplicationEntry>& entries,
            const std::vector<TaskbarButtonRect>& buttons,
            const TaskbarRect& displayBounds) {
            const HostedTaskbarPreviewLayout layout = hostedTaskbarPreviewLayout(entries, buttons, displayBounds);
            return !layout.bounds.empty() && layout.bounds.contains(x, y);
        }

        static bool hostedTaskbarPreviewCardAt(int x, int y,
            const std::vector<TaskbarApplicationEntry>& entries,
            const std::vector<TaskbarButtonRect>& buttons,
            const TaskbarRect& displayBounds,
            uint64_t& windowId) {
            const HostedTaskbarPreviewLayout layout = hostedTaskbarPreviewLayout(entries, buttons, displayBounds);
            for (size_t i = 0; i < layout.count; ++i) {
                if (layout.cards[i].bounds.contains(x, y)) {
                    windowId = layout.cards[i].windowId;
                    return true;
                }
            }
            return false;
        }

        static void drawHostedTaskbarPreview(HDC dc,
            const std::vector<TaskbarApplicationEntry>& entries,
            const std::vector<TaskbarButtonRect>& buttons,
            const TaskbarRect& displayBounds,
            const DesktopTheme& theme,
            bool sciFiTheme) {
            const HostedTaskbarPreviewLayout layout = hostedTaskbarPreviewLayout(entries, buttons, displayBounds);
            if (layout.bounds.empty() || layout.entryIndex >= entries.size()) return;
            RECT popup{layout.bounds.left, layout.bounds.top, layout.bounds.right, layout.bounds.bottom};
            HBRUSH shadow = CreateSolidBrush(RGB(12, 14, 20));
            RECT shadowRect{popup.left + 3, popup.top + 3, popup.right + 3, popup.bottom + 3};
            FillRect(dc, &shadowRect, shadow);
            DeleteObject(shadow);
            HBRUSH panel = CreateSolidBrush(hostedTaskbarColor(hostedPanelSurfaceColor(theme)));
            FillRect(dc, &popup, panel);
            DeleteObject(panel);
            HPEN border = CreatePen(PS_SOLID, 1, hostedTaskbarColor(sciFiTheme ? hostedPanelBorderColor(theme) : theme.taskbarBorder));
            HGDIOBJ oldPen = SelectObject(dc, border);
            HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, popup.left, popup.top, popup.right, popup.bottom);
            SelectObject(dc, oldPen);
            SelectObject(dc, oldBrush);
            DeleteObject(border);
            const TaskbarApplicationEntry& entry = entries[layout.entryIndex];
            for (size_t i = 0; i < layout.count; ++i) {
                const HostedTaskbarPreviewCard& card = layout.cards[i];
                RECT cardRect{card.bounds.left, card.bounds.top, card.bounds.right, card.bounds.bottom};
                bool minimized = false;
                bool focused = false;
                HBITMAP icon = Icons::TaskbarIcon(16);
                if (!Compositor::taskbarWindowPreviewState(card.windowId, minimized, focused, icon)) continue;
                const uint32_t fill = minimized
                    ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.windowBorder, 16)
                    : hostedPanelSurfaceColor(theme);
                HBRUSH cardBrush = CreateSolidBrush(hostedTaskbarColor(fill));
                FillRect(dc, &cardRect, cardBrush);
                DeleteObject(cardBrush);
                HPEN cardPen = CreatePen(PS_SOLID, 1, hostedTaskbarColor(focused ? theme.accent : theme.taskbarBorder));
                HGDIOBJ previousPen = SelectObject(dc, cardPen);
                HGDIOBJ previousBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
                Rectangle(dc, cardRect.left, cardRect.top, cardRect.right, cardRect.bottom);
                SelectObject(dc, previousPen);
                SelectObject(dc, previousBrush);
                DeleteObject(cardPen);
                RECT header{cardRect.left + 6, cardRect.top + 5, cardRect.right - 6, cardRect.top + 26};
                RECT iconRect{header.left, header.top, header.left + 16, header.top + 16};
                drawBitmapCentered(dc, icon, iconRect);
                const TaskbarWindowSnapshot& snapshot = entry.windows[i];
                const std::string title = snapshot.title.empty() ? entry.label : snapshot.title;
                const int saved = SaveDC(dc);
                IntersectClipRect(dc, header.left + 20, header.top, header.right, header.bottom);
                drawUiText(dc, header.left + 20, header.top + 2, title, RGB(238, 240, 246), FontRole::Small);
                if (saved != 0) RestoreDC(dc, saved);
                const int imageTop = header.bottom + 4;
                const int imageBottom = cardRect.bottom - 22;
                RECT imageRect{cardRect.left + 6, imageTop, cardRect.right - 6, imageBottom};
                if (!minimized) {
                    const uint32_t* pixels = nullptr;
                    int sourceW = 0;
                    int sourceH = 0;
                    if (Compositor::taskbarPreviewPixels(card.windowId, pixels, sourceW, sourceH)) {
                        BITMAPINFO info{};
                        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        info.bmiHeader.biWidth = sourceW;
                        info.bmiHeader.biHeight = -sourceH;
                        info.bmiHeader.biPlanes = 1;
                        info.bmiHeader.biBitCount = 32;
                        info.bmiHeader.biCompression = BI_RGB;
                        StretchDIBits(dc, imageRect.left, imageRect.top,
                            imageRect.right - imageRect.left, imageRect.bottom - imageRect.top,
                            0, 0, sourceW, sourceH, pixels, &info, DIB_RGB_COLORS, SRCCOPY);
                    } else {
                        HBRUSH fallback = CreateSolidBrush(hostedTaskbarColor(hostedTaskbarSurfaceColor(theme)));
                        FillRect(dc, &imageRect, fallback);
                        DeleteObject(fallback);
                        drawUiText(dc, imageRect.left + 4, imageRect.top + 8,
                            "Preview unavailable", RGB(162, 168, 181), FontRole::Small);
                    }
                } else {
                    HBRUSH minimizedFill = CreateSolidBrush(hostedTaskbarColor(hostedTaskbarSurfaceColor(theme)));
                    FillRect(dc, &imageRect, minimizedFill);
                    DeleteObject(minimizedFill);
                    drawUiText(dc, imageRect.left + 4, imageRect.top + 8,
                        "Window minimized", RGB(172, 176, 188), FontRole::Small);
                }
                drawUiText(dc, cardRect.left + 7, cardRect.bottom - 17,
                    focused ? "Active" : (minimized ? "Minimized" : "Running"),
                    focused ? RGB(135, 184, 248) : RGB(170, 176, 189), FontRole::Small);
            }
        }

        size_t Compositor::hitTestTaskbarButton(int mx, int my, const DisplayVirtualDesktop& desktop, const DisplayViewport& viewport, int fallbackWidth, int fallbackHeight) {
            const DesktopTheme& theme = GetCurrentDesktopTheme();
            if (!hostedPrimaryTaskbarVisibleInViewport(desktop, viewport)) {
                // Synthetic extend mode keeps the taskbar primary-monitor-only for now.
                // TODO(v0.2): expand hit testing once per-monitor taskbars exist.
                return static_cast<size_t>(-1);
            }

            WorkRect tb = taskbarWorkRectForViewport(desktop, viewport, fallbackWidth, fallbackHeight);
            if (mx < tb.left || mx >= tb.right || my < tb.top || my >= tb.bottom) return static_cast<size_t>(-1);
            const std::vector<TaskbarApplicationEntry> entries = taskbarApplications();
            const std::vector<TaskbarButtonRect> buttons = hostedTaskbarButtonLayout(entries, tb, theme);
            return HitTestTaskbarButton(buttons, mx, my);
        }
        void Compositor::updateHostedTaskbarPointerVisuals(HWND h, int mx, int my, bool pointerInside, bool primaryHeld,
            const DisplayVirtualDesktop& desktop, const DisplayViewport& viewport, int fallbackWidth, int fallbackHeight) {
            if (!primaryHeld) g_taskbarPress.pointerUp();
            const bool taskbarVisible = pointerInside && hostedPrimaryTaskbarVisibleInViewport(desktop, viewport) &&
                g_taskbarAutoHideController.visible();
            bool startHover = false;
            bool startPressed = false;
            size_t hoveredEntry = static_cast<size_t>(-1);
            size_t pressedEntry = static_cast<size_t>(-1);
            uint32_t tooltipKey = 0u;
            if (taskbarVisible) {
                const DesktopTheme& theme = GetCurrentDesktopTheme();
                const WorkRect tb = taskbarWorkRectForViewport(desktop, viewport, fallbackWidth, fallbackHeight);
                const gxos::gui::TaskbarVisualRect startRect = hostedInclusiveVisualRect(hostedStartButtonRect(theme, tb));
                startHover = startRect.contains(mx, my);
                startPressed = g_taskbarPress.pressed(startRect, mx, my);
                // Only lay out application buttons while the pointer is on the bar.
                if (!startHover && mx >= tb.left && mx < tb.right && my >= tb.top && my < tb.bottom) {
                    const std::vector<TaskbarApplicationEntry> entries = taskbarApplications();
                    const std::vector<TaskbarButtonRect> buttons = hostedTaskbarButtonLayout(entries, tb, theme);
                    for (const TaskbarButtonRect& button : buttons) {
                        const gxos::gui::TaskbarVisualRect rect{button.left, button.top, button.right, button.bottom};
                        if (!rect.contains(mx, my)) continue;
                        hoveredEntry = button.entryIndex;
                        if (g_taskbarPress.pressed(rect, mx, my)) pressedEntry = button.entryIndex;
                        // A running entry's hover preview already names its
                        // windows, so it gets a tooltip only when previews are off.
                        if (button.entryIndex < entries.size() &&
                            (!entries[button.entryIndex].running() || !g_taskbarShowPreviews)) {
                            tooltipKey = static_cast<uint32_t>(button.entryIndex + 1u);
                        }
                        break;
                    }
                }
            }
            const uint32_t now = hostedVisualNowMs();
            if (startHover && !g_startLogoSpin.hovered()) g_startLogoSpin.setReducedMotion(hostedReducedMotionPreferred());
            if (g_startLogoSpin.updateHover(startHover, now) && h) {
                SetTimer(h, kHostedStartLogoTimerId, gxos::gui::kStartLogoSpinFrameIntervalMs, nullptr);
            }
            const uint32_t key = (startHover ? 1u : 0u) | (startPressed ? 2u : 0u) |
                ((static_cast<uint32_t>(hoveredEntry + 1u) & 0xFFFu) << 2) |
                ((static_cast<uint32_t>(pressedEntry + 1u) & 0xFFFu) << 14);
            if (key != g_taskbarPointerVisualKey) {
                g_taskbarPointerVisualKey = key;
                requestRepaint();
            }
            const bool tooltipSuppressed = primaryHeld || g_taskbarMenuVisible || g_startMenuVisible ||
                RightClickMenu::IsVisible();
            if (g_taskbarTooltip.update(tooltipKey, tooltipSuppressed, now)) requestRepaint();
            if (h) {
                const uint32_t wait = g_taskbarTooltip.msUntilVisible(now);
                if (wait > 0u) SetTimer(h, kHostedTooltipTimerId, wait, nullptr);
                else KillTimer(h, kHostedTooltipTimerId);
            }
        }
        struct HostedWindowCreateInfo {
            int targetIndex{1};
        };

        static bool ensureHostedSecondaryWindow(const DisplayVirtualDesktop& desktop)
        {
            const bool syntheticDualMonitor = hostedSyntheticDualMonitorEnabled();
            const bool dualWindowOutput = hostedSyntheticDualWindowOutputEnabled();
            const bool syntheticExtend = syntheticExtendModeActive(desktop);

            if (g_hwndSecondary) {
                if (syntheticDualMonitor || dualWindowOutput) {
                    Logger::write(
                        LogLevel::Info,
                        std::string("[hosted-dual-window] ensureHostedSecondaryWindow already-present hwnd=")
                            + hostedWindowHandleString(g_hwndSecondary)
                            + " primary=" + hostedWindowHandleString(Compositor::g_hwnd)
                            + " syntheticExtend=" + hostedBoolText(syntheticExtend));
                }
                return true;
            }

            if (syntheticDualMonitor || dualWindowOutput) {
                Logger::write(
                    LogLevel::Info,
                    std::string("[hosted-dual-window] ensureHostedSecondaryWindow enter primary=")
                        + hostedWindowHandleString(Compositor::g_hwnd)
                        + " secondary=(null)"
                        + " syntheticDualMonitor=" + hostedBoolText(syntheticDualMonitor)
                        + " dualWindowOutput=" + hostedBoolText(dualWindowOutput)
                        + " syntheticExtend=" + hostedBoolText(syntheticExtend)
                        + " activeMonitors=" + std::to_string(desktop.activeMonitorCount())
                        + " desktop=" + desktop.summary());
            }

            if (!syntheticExtend || !dualWindowOutput) {
                if (syntheticDualMonitor || dualWindowOutput) {
                    Logger::write(
                        LogLevel::Info,
                        std::string("[hosted-dual-window] ensureHostedSecondaryWindow skipped syntheticExtend=")
                            + hostedBoolText(syntheticExtend)
                            + " dualWindowOutput=" + hostedBoolText(dualWindowOutput)
                            + " activeMonitors=" + std::to_string(desktop.activeMonitorCount()));
                }
                return false;
            }

            HostedWindowCreateInfo secondaryCreateInfo{ 2 };
            g_hwndSecondary = CreateWindowExA(
                0,
                "GXOS_COMPOSITOR",
                "guideXOSCpp Compositor - Monitor 2",
                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                CW_USEDEFAULT,
                CW_USEDEFAULT,
                hostedSurfaceWidth(),
                hostedSurfaceHeight(),
                nullptr,
                nullptr,
                GetModuleHandleA(nullptr),
                &secondaryCreateInfo);
            if (!g_hwndSecondary) {
                const DWORD err = GetLastError();
                Logger::write(
                    LogLevel::Warn,
                    std::string("[hosted-dual-window] secondary CreateWindowExA failed err=")
                        + std::to_string(err)
                        + " msg=" + hostedWin32ErrorString(err)
                        + " primary=" + hostedWindowHandleString(Compositor::g_hwnd));
                return false;
            }

            const BOOL secondaryShown = ShowWindow(g_hwndSecondary, SW_SHOW);
            RECT primaryRect{};
            const int cascadeOffset = 48;
            const int secondaryX = (Compositor::g_hwnd && GetWindowRect(Compositor::g_hwnd, &primaryRect))
                ? (primaryRect.left + cascadeOffset)
                : cascadeOffset;
            const int secondaryY = (Compositor::g_hwnd && primaryRect.bottom > primaryRect.top)
                ? (primaryRect.top + cascadeOffset)
                : cascadeOffset;
            const BOOL secondaryMoved = SetWindowPos(
                g_hwndSecondary,
                HWND_TOP,
                secondaryX,
                secondaryY,
                0,
                0,
                SWP_NOSIZE | SWP_SHOWWINDOW);
            const BOOL secondaryUpdated = UpdateWindow(g_hwndSecondary);
            if (Compositor::g_hwnd) {
                SetWindowTextA(Compositor::g_hwnd, "guideXOSCpp Compositor - Monitor 1");
            }
            if (Compositor::g_hwnd) {
                InvalidateRect(Compositor::g_hwnd, nullptr, FALSE);
            }
            if (g_hwndSecondary) {
                InvalidateRect(g_hwndSecondary, nullptr, FALSE);
            }
            if (Compositor::g_hwnd) {
                UpdateWindow(Compositor::g_hwnd);
            }
            Logger::write(
                LogLevel::Info,
                std::string("[hosted-dual-window] secondary hwnd=")
                    + hostedWindowHandleString(g_hwndSecondary)
                    + " rect=" + hostedWindowRectString(g_hwndSecondary)
                    + " shown=" + hostedBoolText(secondaryShown != FALSE)
                    + " moved=" + hostedBoolText(secondaryMoved != FALSE)
                    + " updated=" + hostedBoolText(secondaryUpdated != FALSE)
                    + " primary=" + hostedWindowHandleString(Compositor::g_hwnd)
                    + " title1=guideXOSCpp Compositor - Monitor 1"
                    + " title2=guideXOSCpp Compositor - Monitor 2");
            return true;
        }

        void Compositor::initWindow( ) {
            WNDCLASSA wc{};
            wc.style = CS_OWNDC;
            wc.lpfnWndProc = Compositor::WndProc;
            wc.hInstance = GetModuleHandleA(nullptr);
            wc.lpszClassName = "GXOS_COMPOSITOR";
            RegisterClassA(&wc);

            const int surfaceW = hostedSurfaceWidth();
            const int surfaceH = hostedSurfaceHeight();
            HostedWindowCreateInfo primaryCreateInfo{ 1 };
            g_hwnd = CreateWindowExA(
                0,
                wc.lpszClassName,
                "guideXOSCpp Compositor",
                WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                CW_USEDEFAULT,
                CW_USEDEFAULT,
                surfaceW,
                surfaceH,
                nullptr,
                nullptr,
                wc.hInstance,
                &primaryCreateInfo);
            if (!g_hwnd) {
                const DWORD err = GetLastError();
                Logger::write(
                    LogLevel::Warn,
                    std::string("[hosted-dual-window] primary CreateWindowExA failed err=")
                        + std::to_string(err)
                        + " msg=" + hostedWin32ErrorString(err));
                return;
            }
            const BOOL primaryShown = ShowWindow(g_hwnd, SW_SHOW);
            const BOOL primaryUpdated = UpdateWindow(g_hwnd);
            if (hostedSyntheticDualMonitorEnabled()) {
                Logger::write(
                    LogLevel::Info,
                    std::string("[hosted-dual-window] primary hwnd=")
                        + hostedWindowHandleString(g_hwnd)
                        + " rect=" + hostedWindowRectString(g_hwnd)
                        + " shown=" + hostedBoolText(primaryShown != FALSE)
                        + " updated=" + hostedBoolText(primaryUpdated != FALSE)
                        + " title=guideXOSCpp Compositor");
            }

            g_startBtnBmp = (HBITMAP)LoadImageA(nullptr, "assets/start_button.bmp", IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            g_hostedFreezeDiag.enabled = hostedFreezeDiagnosticsEnabled( );
            if (g_hostedFreezeDiag.enabled) {
                UINT_PTR timerId = SetTimer(g_hwnd, kHostedFreezeDiagTimerId, 1000, nullptr);
                g_hostedFreezeDiag.timerInstalled = (timerId != 0);
                if (g_hostedFreezeDiag.timerInstalled) {
                    Logger::write(LogLevel::Info, "Hosted freeze diagnostics enabled (GXOS_COMPOSITOR_FREEZE_DIAGNOSTICS=1, timer=1s)");
                } else {
                    Logger::write(LogLevel::Warn, "Hosted freeze diagnostics requested but SetTimer failed");
                }
            }
            if (g_hwnd) {
                UINT_PTR timerId = SetTimer(g_hwnd, kHostedUiRefreshTimerId, kHostedUiRefreshIntervalMs, nullptr);
                if (timerId == 0) {
                    Logger::write(LogLevel::Warn, "Hosted compositor UI refresh timer failed");
                }
                if (g_taskbarAutoHide) {
                    SetTimer(g_hwnd, kHostedTaskbarVisibilityTimerId, kHostedTaskbarVisibilityIntervalMs, nullptr);
                }
            }
#endif
        }
        void Compositor::shutdownWindow( ) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (g_hostedFreezeDiag.timerInstalled && g_hwnd) {
                KillTimer(g_hwnd, kHostedFreezeDiagTimerId);
                g_hostedFreezeDiag.timerInstalled = false;
            }
            if (g_hwnd) {
                KillTimer(g_hwnd, kHostedUiRefreshTimerId);
                KillTimer(g_hwnd, kHostedTaskbarVisibilityTimerId);
            }
#endif
            releaseHostedPaintSurface();
            if (g_hwndSecondary) {
                DestroyWindow(g_hwndSecondary);
                g_hwndSecondary = nullptr;
            }
            if (g_hwnd) {
                DestroyWindow(g_hwnd);
                g_hwnd = nullptr;
            }
        }
        void Compositor::requestRepaint( ) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            hostedFreezeDiagnosticsOnRequestRepaint( );
            if (hostedSyntheticDualWindowOutputEnabled()) {
                hostedDualWindowTrace(
                    std::string("requestRepaint primary=")
                        + hostedWindowHandleString(g_hwnd)
                        + " secondary=" + hostedWindowHandleString(g_hwndSecondary)
                        + " invalidatePrimary=" + hostedBoolText(g_hwnd != nullptr)
                        + " invalidateSecondary=" + hostedBoolText(g_hwndSecondary != nullptr));
            }
#endif
            if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
            if (g_hwndSecondary) InvalidateRect(g_hwndSecondary, nullptr, FALSE);
        }
        bool Compositor::hostedHasDirtyWindows() {
            std::lock_guard<std::mutex> lk(g_lock);
            for (const auto& kv : g_windows) {
                if (kv.second.dirty && kv.second.visible && !kv.second.minimized) {
                    return true;
                }
            }
            return false;
        }
        void Compositor::drawDesktopIcons(HDC dc, RECT cr, HWND hwnd, const DisplayViewport& viewport) {
            const DesktopGridMetrics metrics = desktopGridMetrics();
            (void)cr;
            HFONT font = (HFONT)GetStockObject(ANSI_VAR_FONT); SelectObject(dc, font); SetBkMode(dc, TRANSPARENT); POINT cursor; GetCursorPos(&cursor); ScreenToClient(hwnd, &cursor); cursor.x = viewport.virtualXFromLocal(cursor.x); cursor.y = viewport.virtualYFromLocal(cursor.y); int idx = 0; for (auto& it : g_items) {
                int x = it.ix; int y = it.iy; const int cellW = metrics.cellW; const int iconW = metrics.iconW; const int iconH = metrics.iconH; const int cellH = desktopIconCellHeightForItem(it, metrics); const int labelMaxW = cellW - 8; std::vector<std::string> labelLines = wrapUiTextToWidth(it.label, labelMaxW, FontRole::Small, static_cast<size_t>(std::max(1, metrics.labelMaxLines))); RECT cell{ x, y, x + cellW, y + cellH }; bool hover = (cursor.x >= cell.left && cursor.x <= cell.right && cursor.y >= cell.top && cursor.y <= cell.bottom);
                if (it.selected) {
                    HBRUSH sel = CreateSolidBrush(RGB(50, 90, 160)); FillRect(dc, &cell, sel); DeleteObject(sel); 
                    // Draw focus indicator for selected icon
                    FocusIndicator::DrawFocusRect(dc, cell.left, cell.top, cellW, cellH, 4, 2, 3);
                } else if (hover) { HBRUSH hov = CreateSolidBrush(RGB(50, 55, 65)); FillRect(dc, &cell, hov); DeleteObject(hov); HPEN hovP = CreatePen(PS_SOLID, 1, RGB(80, 100, 140)); HGDIOBJ oP = SelectObject(dc, hovP); HGDIOBJ oB = SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, cell.left, cell.top, cell.right, cell.bottom); SelectObject(dc, oP); SelectObject(dc, oB); DeleteObject(hovP); }
                const int iconTopPad = desktopIconTopPadding(metrics);
                const int labelTopPad = desktopIconLabelPadding(metrics);
                RECT iconR{ x + (cellW - iconW) / 2, y + iconTopPad, x + (cellW - iconW) / 2 + iconW, y + iconTopPad + iconH };
                std::string lbl = it.label;
                if (!drawDesktopThemedIcon(dc, iconR, it)) {
                    if (!it.iconName.empty()) Logger::write(LogLevel::Warn, "Desktop icon fallback used for " + it.label + " logical=" + it.iconName);
                    COLORREF iconColor = startMenuFallbackIconColor(lbl);
                    if (lbl == "ImageViewer" || lbl == "Image Viewer") iconColor = RGB(200, 120, 60);
                    else if (lbl == "System Settings") iconColor = RGB(140, 90, 180);
                    else if (lbl == "Files" || lbl == "ComputerFiles" || lbl == "File Manager" || lbl == "This System" || it.isDirectory) iconColor = RGB(200, 180, 60);
                    else if (it.pinned && iconColor == RGB(90, 100, 120)) iconColor = RGB(90, 140, 220);
                    HBRUSH ib = CreateSolidBrush(iconColor); FillRect(dc, &iconR, ib); DeleteObject(ib);
                    {
                        int cx = iconR.left + (iconW / 2); int cy = iconR.top + (iconH / 2);
                        HBRUSH inner = CreateSolidBrush(RGB(GetRValue(iconColor) + 40 > 255 ? 255 : GetRValue(iconColor) + 40, GetGValue(iconColor) + 40 > 255 ? 255 : GetGValue(iconColor) + 40, GetBValue(iconColor) + 40 > 255 ? 255 : GetBValue(iconColor) + 40));
                        RECT innerR{ cx - 10, cy - 10, cx + 10, cy + 10 }; FillRect(dc, &innerR, inner); DeleteObject(inner);
                    }
                    HPEN iconFrame = CreatePen(PS_SOLID, 1, RGB(180, 180, 200)); HGDIOBJ oP2 = SelectObject(dc, iconFrame); HGDIOBJ oB2 = SelectObject(dc, GetStockObject(NULL_BRUSH)); Rectangle(dc, iconR.left, iconR.top, iconR.right, iconR.bottom); SelectObject(dc, oP2); SelectObject(dc, oB2); DeleteObject(iconFrame);
                }
                // Label with text shadow
                int labelY = iconR.bottom + labelTopPad;
                int lineH = uiTextHeight(FontRole::Small);
                const bool renameActive = g_desktopRename.active && g_desktopRename.itemIndex == idx;
                if (renameActive) {
                    RECT editRect{ x + 4, labelY - 1, x + cellW - 4, y + cellH - 4 };
                    HBRUSH editFill = CreateSolidBrush(RGB(28, 34, 48));
                    FillRect(dc, &editRect, editFill);
                    DeleteObject(editFill);
                    HPEN editPen = CreatePen(PS_SOLID, 1, RGB(120, 180, 245));
                    HGDIOBJ oldPen = SelectObject(dc, editPen);
                    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
                    Rectangle(dc, editRect.left, editRect.top, editRect.right, editRect.bottom);
                    SelectObject(dc, oldPen);
                    SelectObject(dc, oldBrush);
                    DeleteObject(editPen);

                    const std::string& text = g_desktopRename.buffer;
                    int textW = measureUiText(text.c_str(), static_cast<int>(text.size()), FontRole::Small);
                    int textX = editRect.left + 4;
                    int textY = editRect.top + std::max(0, static_cast<int>((editRect.bottom - editRect.top - lineH) / 2));
                    drawUiText(dc, textX + 1, textY + 1, text, RGB(0, 0, 0), FontRole::Small);
                    drawUiText(dc, textX, textY, text, RGB(235, 240, 250), FontRole::Small);
                    int caretX = textX + textW + 1;
                    if (caretX < editRect.right - 3) {
                        HPEN caretPen = CreatePen(PS_SOLID, 1, RGB(235, 240, 250));
                        HGDIOBJ oldCaretPen = SelectObject(dc, caretPen);
                        MoveToEx(dc, caretX, textY + 1, nullptr);
                        LineTo(dc, caretX, textY + lineH - 1);
                        SelectObject(dc, oldCaretPen);
                        DeleteObject(caretPen);
                    }
                } else {
                    for (const std::string& line : labelLines) {
                        int lineW = measureUiText(line.c_str(), static_cast<int>(line.size()), FontRole::Small);
                        int lx = x + (cellW - lineW) / 2;
                        drawUiText(dc, lx + 1, labelY + 1, line, RGB(0, 0, 0), FontRole::Small);
                        drawUiText(dc, lx, labelY, line, RGB(230, 230, 240), FontRole::Small);
                        labelY += lineH;
                    }
                }
                // Pin indicator
                if (it.pinned && it.kind == DesktopItemKind::Shortcut) { const char* pin = "*"; drawUiText(dc, iconR.right - 10, iconR.top + 2, pin, 1, RGB(255, 200, 60), FontRole::SmallBold); }
                idx++;
            }
            if (g_iconSelectionDragPending || g_iconSelectionDragActive) {
                RECT selRect = normalizedRect(g_iconSelectionStartX, g_iconSelectionStartY, g_iconSelectionCurrentX, g_iconSelectionCurrentY);
                if (selRect.right > selRect.left && selRect.bottom > selRect.top) {
                    HBRUSH fill = CreateHatchBrush(HS_DIAGCROSS, RGB(70, 130, 220));
                    HBRUSH oldBrush = (HBRUSH)SelectObject(dc, fill);
                    HPEN pen = CreatePen(PS_DOT, 1, RGB(110, 170, 245));
                    HPEN oldPen = (HPEN)SelectObject(dc, pen);
                    SetBkMode(dc, TRANSPARENT);
                    Rectangle(dc, selRect.left, selRect.top, selRect.right, selRect.bottom);
                    SelectObject(dc, oldPen);
                    SelectObject(dc, oldBrush);
                    DeleteObject(pen);
                    DeleteObject(fill);
                }
            }
        }

        // helper: draw a bitmap centered in rect
        static void drawBitmapCentered(HDC dc, HBITMAP hb, RECT r) { if (!hb) return; HDC mem = CreateCompatibleDC(dc); HGDIOBJ old = SelectObject(mem, hb); BITMAP bm{}; GetObject(hb, sizeof(bm), &bm); int w = bm.bmWidth, h = bm.bmHeight; int dx = r.left + ((r.right - r.left) - w) / 2; int dy = r.top + ((r.bottom - r.top) - h) / 2; BitBlt(dc, dx, dy, w, h, mem, 0, 0, SRCCOPY); SelectObject(mem, old); DeleteDC(mem); }

        LRESULT CALLBACK Compositor::WndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (msg == Compositor::kHostedTitleInputDiagnosticMessage) {
                if (hostedInputDiagnosticsEnabled( )) {
                    std::ostringstream oss;
                    oss << "diagnostic message receipt " << hostedInputWindowContext(h)
                        << " lParam=" << static_cast<long long>(l);
                    hostedInputDiagnostic(oss.str( ));
                }
                return 0;
            }
            if (hostedInputDiagnosticsEnabled( ) &&
                (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
                 msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE ||
                 (msg == WM_MOUSEMOVE && (GetCapture( ) == h || (w & MK_LBUTTON) != 0)))) {
                std::ostringstream oss;
                oss << "WndProc msg=" << msg
                    << " capture=" << (GetCapture( ) == h ? 1 : 0)
                    << " flags=" << static_cast<unsigned long long>(w);
                if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_MOUSEMOVE) {
                    oss << " x=" << GET_X_LPARAM(l) << " y=" << GET_Y_LPARAM(l);
                }
                hostedInputDiagnostic(oss.str( ));
            }
#endif
            switch (msg) {
            case WM_NCCREATE: {
                const CREATESTRUCTA* cs = reinterpret_cast<const CREATESTRUCTA*>(l);
                if (cs && cs->lpCreateParams) {
                    const HostedWindowCreateInfo* info = static_cast<const HostedWindowCreateInfo*>(cs->lpCreateParams);
                    SetWindowLongPtrA(h, GWLP_USERDATA, static_cast<LONG_PTR>(info->targetIndex));
                    if (hostedSyntheticDualMonitorEnabled()) {
                        Logger::write(
                            LogLevel::Info,
                            std::string("[hosted-dual-window] WM_NCCREATE hwnd=")
                                + hostedWindowHandleString(h)
                                + " targetIndex=" + std::to_string(info->targetIndex));
                    }
                }
                return TRUE;
            }
            case WM_NCDESTROY:
                if (hostedSyntheticDualMonitorEnabled()) {
                    Logger::write(
                        LogLevel::Info,
                        std::string("[hosted-dual-window] WM_NCDESTROY hwnd=")
                            + hostedWindowHandleString(h)
                            + " targetIndex=" + std::to_string(hostedOutputIndexForWindow(h)));
                }
                return 0;
            case WM_CLOSE: PostQuitMessage(0); return 0;
            case WM_SIZE: { const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg); const DisplayViewport viewport = hostedViewportForWindow(h, desktop, hostedSurfaceWidth(), hostedSurfaceHeight()); std::lock_guard<std::mutex> lk(g_lock); for (auto& kv : g_windows) { WinInfo& wi = kv.second; if (wi.maximized) { const DisplayRect windowRect{ wi.x, wi.y, wi.x + wi.w, wi.y + wi.h }; const DisplayRect work = monitorWorkAreaForWindow(desktop, viewport, windowRect); wi.x = work.left; wi.y = work.top; wi.w = work.width(); wi.h = work.height(); wi.dirty = true; } } requestRepaint( ); return 0; }
            case WM_ERASEBKGND: return 1;
            case WM_TIMER:
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                if (w == kHostedFreezeDiagTimerId) {
                    hostedFreezeDiagnosticsOnTimer( );
                    return 0;
                }
                if (w == kHostedUiRefreshTimerId) {
                    if (hostedHasDirtyWindows()) {
                        requestRepaint( );
                        UpdateWindow(h);
                    }
                    return 0;
                }
                if (w == kHostedTooltipTimerId) {
                    // The hover delay elapsed: draw the tooltip once.
                    KillTimer(h, kHostedTooltipTimerId);
                    requestRepaint();
                    return 0;
                }
                if (w == kHostedStartLogoTimerId) {
                    // Spin frame: repaint only the Start button. The timer is
                    // killed once the rotation finishes, after a final upright frame.
                    if (!g_startLogoSpin.step(hostedVisualNowMs())) KillTimer(h, kHostedStartLogoTimerId);
                    if (!invalidateHostedStartButton()) requestRepaint();
                    return 0;
                }
                if (w == kHostedTaskbarVisibilityTimerId) {
                    RECT cr{};
                    GetClientRect(h, &cr);
                    const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                    const DisplayViewport viewport = hostedViewportForWindow(
                        h, desktop, cr.right - cr.left, cr.bottom - cr.top);
                    if (updateHostedTaskbarAutoHide(
                            g_taskbarPointerX, g_taskbarPointerY, desktop, viewport)) {
                        requestRepaint();
                    }
                    return 0;
                }
#endif
                break;
            case WM_PAINT: {
                PAINTSTRUCT ps;
                const uint64_t paintStartMs = nowMs( );
                uint64_t vncDurationMs = 0;
                HDC visibleDc = BeginPaint(h, &ps);
                if (g_presentationPaused.load(std::memory_order_acquire)) {
                    EndPaint(h, &ps);
                    return 0;
                }
                g_presentationBusy.store(true, std::memory_order_release);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                hostedFreezeDiagnosticsOnPaintBegin( );
#endif
                RECT cr;
                GetClientRect(h, &cr);
                const int clientW = cr.right - cr.left;
                const int clientH = cr.bottom - cr.top;
                const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                const DisplayRenderTarget renderTarget = hostedRenderTargetForWindow(h, desktop, clientW, clientH);
                const DisplayViewport viewport = renderTarget.viewportDescriptor();
                updateHostedTaskbarAutoHide(
                    g_taskbarPointerX, g_taskbarPointerY, desktop, viewport);
                const bool taskbarOwnedByViewport = hostedPrimaryTaskbarVisibleInViewport(desktop, viewport);
                const bool taskbarVisible = taskbarOwnedByViewport && g_taskbarAutoHideController.visible();
                if (hostedSyntheticDualWindowOutputEnabled()) {
                    hostedDualWindowTrace(
                        std::string("WM_PAINT hwnd=")
                            + hostedWindowHandleString(h)
                            + " targetIndex=" + std::to_string(renderTarget.targetIndex)
                            + " viewport=" + viewport.summary()
                            + " renderTarget=" + renderTarget.summary()
                            + " client=" + std::to_string(clientW) + "x" + std::to_string(clientH)
                            + " taskbarVisible=" + hostedBoolText(taskbarVisible));
                }
                HDC drawDc = visibleDc;
                const bool hostedOffscreenReady = ensureHostedPaintSurface(visibleDc, clientW, clientH);
                if (hostedOffscreenReady && s_hostedPaintDc) {
                    drawDc = s_hostedPaintDc;
                }
#define dc drawDc
                // Hosted paint lifecycle: redraw the full client frame into the
                // offscreen buffer, then compose the window stack on top.
                const DesktopTheme& theme = GetCurrentDesktopTheme();
                const bool sciFiTheme = hostedSciFiTheme(theme);
                auto colorFromTheme = [](uint32_t value) -> COLORREF {
                    return RGB((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
                };
                const bool themeDesktopSurface = sciFiTheme && (!g_wallpaperImage || !g_wallpaperImage->isValid());
                POINT viewportCursor{};
                GetCursorPos(&viewportCursor);
                ScreenToClient(h, &viewportCursor);
                viewportCursor.x += viewport.originX;
                viewportCursor.y += viewport.originY;
                // TODO(v0.2): keep wallpaper and taskbar on the primary viewport only
                // until the compositor can paint each monitor into its own framebuffer.
                DesktopWallpaper::DrawGradient(dc, cr,
                    themeDesktopSurface ? hostedDesktopTopColor(theme) : g_gradientTopColor,
                    themeDesktopSurface ? hostedDesktopBottomColor(theme) : g_gradientBottomColor,
                    themeDesktopSurface ? hostedDesktopAccentColor(theme) : g_gradientAccentColor,
                    !g_wallpaperImage);
                if (g_wallpaperImage && g_wallpaperImage->isValid()) { drawBackgroundImageToHdc(dc, cr, g_wallpaperImage, WallpaperRegistry::ParseScaleMode(g_backgroundScaleMode)); } else { DesktopWallpaper::DrawBranding(dc, cr); }
                POINT oldViewportOrigin{ 0, 0 };
                const bool viewportTranslated = SetViewportOrgEx(dc, -viewport.originX, -viewport.originY, &oldViewportOrigin) != 0;
                drawDesktopIcons(dc, cr, h, viewport);
#if defined(GXOS_SYSTEM_FONT_DEMO)
                drawSystemFontDemo(dc, cr);
#endif
                // Draw application windows in Z-order (bottom to top)
                const int titleBarH = theme.titleBarHeight;
                const int windowCornerRadius = WindowRenderer::GetWindowChromeCornerRadius(theme);
                HFONT font = (HFONT)GetStockObject(ANSI_VAR_FONT); 
                SelectObject(dc, font); 
                SetBkMode(dc, TRANSPARENT);
                uint64_t paintedFrameWindowId = 0;
                uint64_t paintedFrameGeneration = 0;
                
                for (size_t i = 0; i < g_z.size( ); ++i) {
                    auto it = g_windows.find(g_z[i]); 
                    if (it == g_windows.end( )) continue; 
                    WinInfo& winfo = it->second;
                    if (winfo.minimized || !winfo.visible) continue;
                    
                    bool isFocused = (winfo.id == g_focus);
                    RECT wrect{ winfo.x, winfo.y, winfo.x + winfo.w, winfo.y + winfo.h };
                    
                    // Phase 2D: hosted-only Sci Fi soft shadow preview. The
                    // offscreen hosted paint path redraws the full client
                    // frame before windows, so this conservative shadow can
                    // extend slightly beyond the shell without stale pixels.
                    WindowRenderer::DrawWindowShadow(dc, winfo.x, winfo.y, winfo.w, winfo.h, theme);

                    // Draw window glow/shadow (matching Legacy)
                    WindowRenderer::DrawWindowGlow(dc, winfo.x, winfo.y, winfo.w, winfo.h, titleBarH, isFocused);
                    
                    // Draw window content background
                    WindowRenderer::DrawRoundedRect(dc, winfo.x, winfo.y, winfo.w, winfo.h,
                        colorFromTheme(theme.windowBackground),
                        windowCornerRadius);
                    
                    // Draw title bar
                    WindowRenderer::DrawTitleBar(dc, winfo.x, winfo.y, winfo.w, titleBarH, isFocused);
                    
                    // Draw window border
                    WindowRenderer::DrawWindowBorder(dc, winfo.x, winfo.y, winfo.w, winfo.h, isFocused);
                    
                    // Draw window title text
                    if (UISettings::EnableWindowTitles) {
                    SystemFont::DrawText(dc, winfo.x + theme.titleTextInset, centeredUiTextY(winfo.y, titleBarH, FontRole::Title), winfo.title.c_str(), (int)winfo.title.size(), colorFromTheme(theme.titleBarText), FontRole::Title);
                    }

                    // Titlebar buttons (matching Legacy: minimize, maximize, tombstone, close from left to right)
                    // Button layout right-to-left: close, tombstone, maximize, minimize
                    const int btnSize = std::max(12, titleBarH - theme.controlPadding * 2);
                    const int btnGap = theme.titleButtonGap;
                    int btnY = winfo.y + theme.controlPadding;
                    
                    // Position buttons from right to left
                    int closeLeft = winfo.x + winfo.w - theme.controlPadding - btnSize;
                    int tombLeft = closeLeft - btnGap - btnSize;
                    int maxLeft = tombLeft - btnGap - btnSize;
                    int minLeft = maxLeft - btnGap - btnSize;
                    
                    // Draw buttons using improved renderer (matching Legacy style)
                    // buttonType: 0=close, 1=maximize, 2=minimize, 3=tombstone
                    WindowRenderer::DrawTitleButton(dc, minLeft, btnY, btnSize, 2, 
                        winfo.titleBtnMinHover, winfo.titleBtnMinPressed, isFocused);
                    if (winfo.resizable) {
                        WindowRenderer::DrawTitleButton(dc, maxLeft, btnY, btnSize, 1,
                            winfo.titleBtnMaxHover, winfo.titleBtnMaxPressed, isFocused);
                    }
                    WindowRenderer::DrawTitleButton(dc, tombLeft, btnY, btnSize, 3, 
                        winfo.titleBtnTombHover, winfo.titleBtnTombPressed, isFocused);
                    WindowRenderer::DrawTitleButton(dc, closeLeft, btnY, btnSize, 0, 
                        winfo.titleBtnCloseHover, winfo.titleBtnClosePressed, isFocused);

                    // Draw resize grip
                    if (winfo.resizable && !winfo.maximized) {
                        WindowRenderer::DrawResizeGrip(dc, winfo.x, winfo.y, winfo.w, winfo.h);
                    }

                    // Draw window content (rects, images, widgets, text)
                    const int contentX = winfo.x + theme.windowPadding;
                    const int contentY = winfo.y + titleBarH + theme.windowPadding;
                    const FrameSurfaceItem& frameToPaint = winfo.captureFrozen ? winfo.captureFrozenFrame : winfo.frame;
                    if (winfo.hasFrame && frameToPaint.pixelFormat == gui::kPixelFormatXrgb8888 &&
                        frameToPaint.w > 0 && frameToPaint.h > 0 && frameToPaint.strideBytes >= static_cast<uint32_t>(frameToPaint.w * 4) &&
                        frameToPaint.pixels.size() >= static_cast<size_t>(frameToPaint.strideBytes) * static_cast<size_t>(frameToPaint.h)) {
                        paintedFrameWindowId = winfo.id;
                        paintedFrameGeneration = winfo.captureFrozen ? winfo.captureFrozenGeneration : winfo.frameGeneration;
                        const uint8_t* framePixels = frameToPaint.pixels.data();
                        std::vector<uint8_t> tightPixels;
                        const uint32_t tightStride = static_cast<uint32_t>(frameToPaint.w * 4);
                        if (frameToPaint.strideBytes != tightStride) {
                            tightPixels.resize(static_cast<size_t>(tightStride) * static_cast<size_t>(frameToPaint.h));
                            for (int row = 0; row < frameToPaint.h; ++row) {
                                std::memcpy(tightPixels.data() + static_cast<size_t>(row) * tightStride,
                                    framePixels + static_cast<size_t>(row) * frameToPaint.strideBytes, tightStride);
                            }
                            framePixels = tightPixels.data();
                        }
                        BITMAPINFO frameInfo{};
                        frameInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        frameInfo.bmiHeader.biWidth = frameToPaint.w;
                        frameInfo.bmiHeader.biHeight = -frameToPaint.h;
                        frameInfo.bmiHeader.biPlanes = 1;
                        frameInfo.bmiHeader.biBitCount = 32;
                        frameInfo.bmiHeader.biCompression = BI_RGB;
                        StretchDIBits(dc, contentX + frameToPaint.x, contentY + frameToPaint.y,
                            frameToPaint.w, frameToPaint.h, 0, 0, frameToPaint.w, frameToPaint.h,
                            framePixels, &frameInfo, DIB_RGB_COLORS, SRCCOPY);
                    }
                    for (const auto& ri : winfo.rects) { 
                        RECT rr{ contentX + ri.x, contentY + ri.y, contentX + ri.x + ri.w, contentY + ri.h };
                        HBRUSH rb = CreateSolidBrush(RGB(ri.r, ri.g, ri.b)); 
                        FillRect(dc, &rr, rb); 
                        DeleteObject(rb); 
                    }
                    for (const auto& img : winfo.images) {
                        const ImageBitmap& shown = displayedImage(img);
                        if (img.w > 0 && img.h > 0) ImageAdapter::DrawToHdc(dc, shown, contentX + img.x, contentY + img.y, img.w, img.h);
                        else ImageAdapter::DrawToHdc(dc, shown, contentX + img.x, contentY + img.y);
                    }
                    for (const auto& wd : winfo.widgets) { 
                        RECT wr{ contentX + wd.x, contentY + wd.y, contentX + wd.x + wd.w, contentY + wd.y + wd.h };
                        const uint32_t fillColor = widgetFillColor(winfo, wd, theme);
                        HBRUSH wb = CreateSolidBrush(colorFromTheme(fillColor));
                        FillRect(dc, &wr, wb);
                        DeleteObject(wb);
                        HBRUSH borderBrush = CreateSolidBrush(colorFromTheme(widgetBorderColor(winfo, wd, theme)));
                        FrameRect(dc, &wr, borderBrush);
                        DeleteObject(borderBrush);
                        const int textX = wr.left + (wd.icon.status == ImageLoadStatus::Ok ? 24 : 6);
                        if (wd.icon.status == ImageLoadStatus::Ok) ImageAdapter::DrawToHdc(dc, wd.icon, wr.left + 4, wr.top + (wd.h - 16) / 2, 16, 16);
                        const uint32_t textColor = widgetTextColor(winfo, wd, theme);
                        drawUiText(dc, textX, centeredUiTextY(wr.top, wd.h), wd.text, colorFromTheme(textColor), FontRole::Default);
                    }
                    for (const auto& tx : winfo.positionedTexts) {
                        if (tx.styled) drawStyledText(dc, contentX + tx.x, contentY + tx.y, tx);
                        else SystemFont::DrawText(dc, contentX + tx.x, contentY + tx.y, tx.text.c_str(), (int)tx.text.size(),
                            tx.hasColor ? RGB(tx.r, tx.g, tx.b) : RGB(220, 220, 220), FontRole::Default);
                    }
                    int ty = contentY;
                    for (const auto& tx : winfo.texts) {
                        drawUiText(dc, contentX, ty, tx, RGB(220, 220, 220), FontRole::Default);
                        ty += uiTextHeight(FontRole::Default);
                    }
                    
                    // Draw tombstone overlay
                    if (winfo.tombstoned) { 
                        WindowRenderer::DrawTombstoneOverlay(dc, winfo.x, winfo.y, winfo.w, winfo.h);
                    }
                    winfo.dirty = false;
                }
                POINT cursor = viewportCursor;
                RECT startBtn{};
                if (taskbarVisible) {
                    WorkRect tbWork = taskbarWorkRectForViewport(desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                    RECT tb{ tbWork.left, tbWork.top, tbWork.right, tbWork.bottom };
                    int taskbarH = hostedTaskbarThickness(tb.right - tb.left, tb.bottom - tb.top);
                    bool taskbarVertical = (g_taskbarPosition == TaskbarPosition::Left || g_taskbarPosition == TaskbarPosition::Right);
                    int taskbarSpan = taskbarVertical ? (tb.right - tb.left) : (tb.bottom - tb.top);
                    const uint32_t taskbarSurface = hostedTaskbarSurfaceColor(theme);
                    if (sciFiTheme) {
                        HBRUSH tbFill = CreateSolidBrush(colorFromTheme(taskbarSurface));
                        FillRect(dc, &tb, tbFill);
                        DeleteObject(tbFill);

                        RECT accentLine = taskbarVertical
                            ? ((g_taskbarPosition == TaskbarPosition::Left)
                                ? RECT{ tb.right - 1, tb.top, tb.right, tb.bottom }
                                : RECT{ tb.left, tb.top, tb.left + 1, tb.bottom })
                            : ((g_taskbarPosition == TaskbarPosition::Top)
                                ? RECT{ tb.left, tb.bottom - 1, tb.right, tb.bottom }
                                : RECT{ tb.left, tb.top, tb.right, tb.top + 1 });
                        HBRUSH accentBrush = CreateSolidBrush(colorFromTheme(hostedTaskbarHighlightColor(theme)));
                        FillRect(dc, &accentLine, accentBrush);
                        DeleteObject(accentBrush);

                        RECT borderLine = taskbarVertical
                            ? ((g_taskbarPosition == TaskbarPosition::Left)
                                ? RECT{ tb.right - 2, tb.top, tb.right - 1, tb.bottom }
                                : RECT{ tb.left + 1, tb.top, tb.left + 2, tb.bottom })
                            : ((g_taskbarPosition == TaskbarPosition::Top)
                                ? RECT{ tb.left, tb.bottom - 2, tb.right, tb.bottom - 1 }
                                : RECT{ tb.left, tb.top + 1, tb.right, tb.top + 2 });
                        HBRUSH borderBrush = CreateSolidBrush(colorFromTheme(hostedTaskbarBorderColor(theme)));
                        FillRect(dc, &borderLine, borderBrush);
                        DeleteObject(borderBrush);
                    } else {
                        const uint32_t taskbarStartColor = theme.taskbarBackground;
                        const uint32_t taskbarEndColor = theme.mutedAccent;
                        auto mixChannel = [&](uint32_t start, uint32_t end, float t) -> uint32_t {
                            return static_cast<uint32_t>(static_cast<int>(start) + ((static_cast<int>(end) - static_cast<int>(start)) * t));
                        };
                        for (int ty2 = 0; ty2 < taskbarSpan; ++ty2) {
                            float gt = (float)ty2 / (float)(taskbarSpan > 1 ? taskbarSpan - 1 : 1);
                            uint32_t mixedColor =
                                (mixChannel((taskbarStartColor >> 16) & 0xFF, (taskbarEndColor >> 16) & 0xFF, gt) << 16) |
                                (mixChannel((taskbarStartColor >> 8) & 0xFF, (taskbarEndColor >> 8) & 0xFF, gt) << 8) |
                                mixChannel(taskbarStartColor & 0xFF, taskbarEndColor & 0xFF, gt);
                            HBRUSH tbLine = CreateSolidBrush(colorFromTheme(mixedColor));
                            RECT tbLn = taskbarVertical ? RECT{ tb.left + ty2, tb.top, tb.left + ty2 + 1, tb.bottom } : RECT{ tb.left, tb.top + ty2, tb.right, tb.top + ty2 + 1 };
                            FillRect(dc, &tbLn, tbLine);
                            DeleteObject(tbLine);
                        }
                        HPEN tbEdge = CreatePen(PS_SOLID, 1, colorFromTheme(theme.taskbarBorder));
                        HGDIOBJ oldP = SelectObject(dc, tbEdge);
                        if (taskbarVertical) {
                            int edgeX = (g_taskbarPosition == TaskbarPosition::Left) ? tb.right : tb.left;
                            MoveToEx(dc, edgeX, tb.top, nullptr);
                            LineTo(dc, edgeX, tb.bottom);
                        } else {
                            int edgeY = (g_taskbarPosition == TaskbarPosition::Top) ? tb.bottom : tb.top;
                            MoveToEx(dc, tb.left, edgeY, nullptr);
                            LineTo(dc, tb.right, edgeY);
                        }
                        SelectObject(dc, oldP);
                        DeleteObject(tbEdge);
                    }
                    cursor = viewportCursor;
                    startBtn = hostedStartButtonRect(theme, tb);
                    const bool startHover = (cursor.x >= startBtn.left && cursor.x <= startBtn.right && cursor.y >= startBtn.top && cursor.y <= startBtn.bottom);
                    // TASKBAR-VISUAL1: hover / pressed / open feedback and logo spin.
                    const bool startPressed = g_taskbarPress.pressed(hostedInclusiveVisualRect(startBtn), cursor.x, cursor.y);
                    const gxos::gui::TaskbarButtonVisual startVisual =
                        gxos::gui::DecideTaskbarButtonVisual(startHover, startPressed, g_startMenuVisible);
                    const uint32_t startFill = hostedStartButtonVisualFill(theme, startVisual);
                    HBRUSH sbg = CreateSolidBrush(colorFromTheme(startFill));
                    FillRect(dc, &startBtn, sbg);
                    DeleteObject(sbg);
                    if (g_startBtnBmp) {
                        // A deployment-supplied bitmap keeps its static presentation.
                        drawBitmapCentered(dc, g_startBtnBmp, startBtn);
                    } else {
                        drawHostedStartLogo(dc, startBtn, startFill, g_startLogoSpin.angleSteps(hostedVisualNowMs()),
                            gxos::gui::TaskbarVisualIsPressed(startVisual));
                    }
                    if (sciFiTheme) {
                        HPEN startBorder = CreatePen(PS_SOLID, 1, colorFromTheme(hostedStartButtonBorderColor(theme, startHover, g_startMenuVisible)));
                        HGDIOBJ oldStartPen = SelectObject(dc, startBorder);
                        HGDIOBJ oldStartBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
                        Rectangle(dc, startBtn.left, startBtn.top, startBtn.right, startBtn.bottom);
                        SelectObject(dc, oldStartPen);
                        SelectObject(dc, oldStartBr);
                        DeleteObject(startBorder);
                    } else {
                        FrameRect(dc, &startBtn, (HBRUSH)GetStockObject(WHITE_BRUSH));
                    }
                    g_startButtonPaintHwnd = h;
                    g_startButtonClientRect = RECT{ startBtn.left - viewport.originX - 1, startBtn.top - viewport.originY - 1,
                        startBtn.right - viewport.originX + 2, startBtn.bottom - viewport.originY + 2 };
                    // Search box placeholder (after start button)
                    if (!taskbarVertical && g_taskbarSizeMode != TaskbarSizeMode::Compact)
                        drawTaskbarSearchBox(dc, tb.left + 48, tb.top + std::max(2, (taskbarH - 24) / 2),
                            160, std::max(8, std::min(24, taskbarH - 8)));
                    // Taskbar entries are derived from live windows plus stable App Model pins.
                    const std::vector<TaskbarApplicationEntry> taskbarEntries = Compositor::taskbarApplications();
                    const std::vector<TaskbarButtonRect> taskbarButtons = hostedTaskbarButtonLayout(
                        taskbarEntries, tbWork, theme);
                    for (const TaskbarButtonRect& button : taskbarButtons) {
                        if (button.entryIndex == kTaskbarOverflowEntry) {
                            RECT overflowRect{button.left, button.top, button.right, button.bottom};
                            HBRUSH overflowBrush = CreateSolidBrush(colorFromTheme(
                                hostedTaskbarItemFillColor(theme, false, overflowRect.left <= cursor.x &&
                                    cursor.x < overflowRect.right && overflowRect.top <= cursor.y && cursor.y < overflowRect.bottom,
                                    false, false)));
                            FillRect(dc, &overflowRect, overflowBrush);
                            DeleteObject(overflowBrush);
                            drawUiText(dc, overflowRect.left + 8, overflowRect.top + 8, "More…",
                                RGB(226, 231, 241), FontRole::Small);
                            continue;
                        }
                        if (button.entryIndex >= taskbarEntries.size()) continue;
                        const TaskbarApplicationEntry& entry = taskbarEntries[button.entryIndex];
                        const uint64_t focusedWindow = entry.focusedWindowId();
                        bool allMinimized = entry.running();
                        for (const TaskbarWindowSnapshot& window : entry.windows) {
                            if (!window.minimized && !window.tombstoned) allMinimized = false;
                        }
                        const bool hover = cursor.x >= button.left && cursor.x < button.right &&
                            cursor.y >= button.top && cursor.y < button.bottom;
                        RECT br{button.left, button.top, button.right, button.bottom};
                        const bool pressed = g_taskbarPress.pressed(
                            gxos::gui::TaskbarVisualRect{button.left, button.top, button.right, button.bottom},
                            cursor.x, cursor.y);
                        const uint32_t fillColor = hostedTaskbarItemVisualFill(theme,
                            gxos::gui::DecideTaskbarButtonVisual(hover, pressed, focusedWindow != 0),
                            allMinimized, entry.missingApplication);
                        HBRUSH bbg = CreateSolidBrush(colorFromTheme(fillColor));
                        FillRect(dc, &br, bbg);
                        DeleteObject(bbg);
                        if (sciFiTheme) {
                            HPEN outlinePen = CreatePen(PS_SOLID, 1,
                                colorFromTheme(hostedTaskbarItemBorderColor(theme, focusedWindow != 0, hover)));
                            HGDIOBJ oldOutlinePen = SelectObject(dc, outlinePen);
                            HGDIOBJ oldOutlineBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
                            Rectangle(dc, br.left, br.top, br.right, br.bottom);
                            SelectObject(dc, oldOutlinePen);
                            SelectObject(dc, oldOutlineBrush);
                            DeleteObject(outlinePen);
                        }
                        if (focusedWindow != 0) {
                            HBRUSH indicator = CreateSolidBrush(colorFromTheme(
                                sciFiTheme ? WindowRenderer::BlendThemeColor(theme.accent, theme.mutedAccent, 14) : theme.accent));
                            RECT indicatorRect = taskbarVertical
                                ? RECT{br.right - 3, br.top + 2, br.right - 1, br.bottom - 2}
                                : RECT{br.left + 2, br.bottom - 3, br.right - 2, br.bottom - 1};
                            FillRect(dc, &indicatorRect, indicator);
                            DeleteObject(indicator);
                        } else if (entry.running()) {
                            HBRUSH runningIndicator = CreateSolidBrush(colorFromTheme(
                                allMinimized ? theme.taskbarBorder : WindowRenderer::BlendThemeColor(theme.taskbarBorder, theme.mutedAccent, 24)));
                            RECT indicatorRect = taskbarVertical
                                ? RECT{br.right - 3, br.top + 5, br.right - 1, br.bottom - 5}
                                : RECT{br.left + 7, br.bottom - 3, br.right - 7, br.bottom - 1};
                            FillRect(dc, &indicatorRect, runningIndicator);
                            DeleteObject(runningIndicator);
                        }
                        HBITMAP icon = Icons::TaskbarIcon(16);
                        if (!entry.windows.empty()) {
                            const auto window = g_windows.find(entry.windows.front().id);
                            if (window != g_windows.end()) icon = window->second.taskbarIcon;
                        }
                        const int iconSize = taskbarVertical
                            ? (g_taskbarSizeMode == TaskbarSizeMode::Compact ? 8 : 12)
                            : (g_taskbarPresentation == TaskbarPresentation::IconsOnly ? 16 : 16);
                        const int iconX = taskbarVertical || g_taskbarPresentation == TaskbarPresentation::IconsOnly
                            ? br.left + std::max(0, (static_cast<int>(br.right - br.left) - iconSize) / 2) : br.left + 4;
                        const int iconY = taskbarVertical
                            ? br.top + 2
                            : br.top + std::max(0, (static_cast<int>(br.bottom - br.top) - iconSize) / 2);
                        RECT iconRect{iconX, iconY, iconX + iconSize, iconY + iconSize};
                        drawBitmapCentered(dc, icon, iconRect);
                        if (g_taskbarPresentation == TaskbarPresentation::IconsAndLabels) {
                            if (taskbarVertical) {
                                RECT labelClip{br.left + 2, br.top + iconSize + 3, br.right - 2, br.bottom - 2};
                                const int savedDc = SaveDC(dc);
                                IntersectClipRect(dc, labelClip.left, labelClip.top, labelClip.right, labelClip.bottom);
                                drawUiText(dc, labelClip.left + 1, labelClip.top, entry.label, RGB(230, 230, 240), FontRole::Small);
                                if (savedDc != 0) RestoreDC(dc, savedDc);
                            } else {
                            RECT labelClip{br.left + theme.taskbarItemPadding + 18, br.top + 2, br.right - 5, br.bottom - 2};
                            const int savedDc = SaveDC(dc);
                            IntersectClipRect(dc, labelClip.left, labelClip.top, labelClip.right, labelClip.bottom);
                            drawUiText(dc, labelClip.left, br.top + std::max(2, (static_cast<int>(br.bottom - br.top) - uiTextHeight(FontRole::Small)) / 2), entry.label, RGB(230, 230, 240), FontRole::Small);
                            if (savedDc != 0) RestoreDC(dc, savedDc);
                            if (entry.windowCount() > 1) {
                                const std::string count = std::to_string(entry.windowCount());
                                drawUiText(dc, br.right - 15, br.top + std::max(2, (static_cast<int>(br.bottom - br.top) - uiTextHeight(FontRole::Small)) / 2), count, RGB(190, 205, 235), FontRole::Small);
                            }
                            }
                        }
                        if (g_taskbarShowActivity && entry.activity.attention && br.right - br.left >= 30 && br.bottom - br.top >= 15) {
                            HBRUSH attention = CreateSolidBrush(RGB(235, 105, 84));
                            RECT badge{br.right - 14, br.top + 3, br.right - 5, br.top + 12};
                            FillRect(dc, &badge, attention);
                            DeleteObject(attention);
                            drawUiText(dc, badge.left + 2, badge.top, "!", RGB(255, 255, 255), FontRole::Small);
                        }
                        if (g_taskbarShowActivity && entry.activity.progress != TaskbarProgressState::None && br.bottom - br.top >= 4) {
                            const uint32_t statusColor = entry.activity.progress == TaskbarProgressState::Failed
                                ? RGB(238, 105, 91) : entry.activity.progress == TaskbarProgressState::Completed
                                    ? RGB(91, 190, 130) : RGB(102, 174, 235);
                            const int usable = std::max(0, static_cast<int>(br.right - br.left) - 4);
                            const int progressWidth = entry.activity.progress == TaskbarProgressState::Determinate ||
                                entry.activity.progress == TaskbarProgressState::Completed
                                ? usable * entry.activity.percent / 100 : std::max(1, usable / 3);
                            if (progressWidth > 0) {
                                HBRUSH progress = CreateSolidBrush(statusColor);
                                RECT progressRect{br.left + 2, br.bottom - 3,
                                    br.left + 2 + std::min(usable, progressWidth), br.bottom - 1};
                                FillRect(dc, &progressRect, progress);
                                DeleteObject(progress);
                            }
                        }
                        if (hover && g_taskbarTooltip.item() == static_cast<uint32_t>(button.entryIndex + 1u) &&
                            g_taskbarTooltip.visible(hostedVisualNowMs())) {
                            const std::string tooltip = entry.windowCount() > 1
                                ? entry.label + " (" + std::to_string(entry.windowCount()) + " windows)"
                                : entry.label;
                            // Open away from the dock edge, like the hover preview.
                            const int placement = g_taskbarPosition == TaskbarPosition::Top ? 1 :
                                g_taskbarPosition == TaskbarPosition::Left ? 2 :
                                g_taskbarPosition == TaskbarPosition::Right ? 3 : 0;
                            const RECT anchor{br.left, taskbarVertical ? br.top : tb.top,
                                br.right, taskbarVertical ? br.bottom : tb.bottom};
                            drawTaskbarTooltip(dc, anchor, placement, tooltip.c_str());
                        }
                    }
                    if (g_taskbarShowPreviews) {
                        drawHostedTaskbarPreview(dc, taskbarEntries, taskbarButtons,
                            hostedTaskbarDisplayBounds(viewport), theme, sciFiTheme);
                    }
                    // System tray area (before clock)
                    if (!taskbarVertical) drawSystemTray(dc, cr, taskbarH);
                    // Taskbar clock/date display (right side, matching Legacy Taskbar.cs)
                    if (!taskbarVertical) {
                        const std::time_t now = std::time(nullptr);
                        const std::string timeText = clocktime::formatTimeOfDay(now, g_clockDisplaySettings, false);
                        const std::string dateText = clocktime::formatShortDate(now, g_clockDisplaySettings);
                        int timeW = measureUiText(timeText.c_str(), (int)timeText.size(), FontRole::Small);
                        int dateW = measureUiText(dateText.c_str(), (int)dateText.size(), FontRole::Small);
                        int lineH = uiTextHeight(FontRole::Small);
                        int clockW = (timeW > dateW ? timeW : dateW) + 16;
                        int clockX = tb.right - clockW - theme.taskbarPadding;
                        int timeY = tb.top + std::max(2, (taskbarH - (lineH * 2 - 1)) / 2);
                        int dateY = timeY + lineH - 1;
                        drawUiText(dc, clockX + (clockW - timeW) / 2, timeY, timeText.c_str(), (int)timeText.size(), RGB(200, 200, 210), FontRole::Small);
                        drawUiText(dc, clockX + (clockW - dateW) / 2, dateY, dateText.c_str(), (int)dateText.size(), RGB(150, 150, 165), FontRole::Small);
                    } else if (taskbarVertical) {
                        const std::time_t now = std::time(nullptr);
                        const std::string timeText = clocktime::formatTimeOfDay(now, g_clockDisplaySettings, false);
                        const std::string dateText = clocktime::formatShortDate(now, g_clockDisplaySettings);
                        const int clockTop = tb.bottom - 44;
                        const int lineH = uiTextHeight(FontRole::Small);
                        const int savedDc = SaveDC(dc);
                        IntersectClipRect(dc, tb.left + 1, clockTop, tb.right - 1, tb.bottom - 6);
                        drawUiText(dc, tb.left + 2, clockTop + 3, timeText.c_str(), (int)timeText.size(), RGB(200, 200, 210), FontRole::Small);
                        drawUiText(dc, tb.left + 2, clockTop + 3 + lineH, dateText.c_str(), (int)dateText.size(), RGB(150, 150, 165), FontRole::Small);
                        if (savedDc != 0) RestoreDC(dc, savedDc);
                    }
                    // Show Desktop button (thin sliver on far right, matching Legacy)
                    {
                        int sdW = 6; RECT sdRect = taskbarVertical ? RECT{ tb.left, tb.bottom - sdW, tb.right, tb.bottom } : RECT{ tb.right - sdW, tb.top, tb.right, tb.bottom };
                        bool hoverSD = (cursor.x >= sdRect.left && cursor.y >= sdRect.top && cursor.x <= sdRect.right && cursor.y <= sdRect.bottom);
                        HBRUSH sdBrush = CreateSolidBrush(hoverSD ? RGB(70, 80, 100) : RGB(50, 50, 60));
                        FillRect(dc, &sdRect, sdBrush); DeleteObject(sdBrush);
                    }
                    if (g_taskbarMenuVisible) {
                        const int tmItemH = 28; const int tmPad = 6;
                        static const char* tmLabels[] = { "Task Manager", "Reboot", "Log Off", "Taskbar Settings..." };
                        const int tmItemCount = 4;
                        const TaskbarRect menuBounds = hostedTaskbarDisplayBounds(viewport);
                        const int tmMenuW = std::min(180, menuBounds.width());
                        const int tmH = std::min(tmItemH * tmItemCount + tmPad * 2, menuBounds.height());
                        const int tmX = std::clamp(static_cast<int>(g_taskbarMenuRect.left),
                            menuBounds.left, menuBounds.right - tmMenuW);
                        const int tmY = std::clamp(static_cast<int>(g_taskbarMenuRect.top),
                            menuBounds.top, menuBounds.bottom - tmH);
                        g_taskbarMenuRect = { tmX, tmY, tmX + tmMenuW, tmY + tmH };
                        HBRUSH tmBg = CreateSolidBrush(colorFromTheme(sciFiTheme ? hostedPanelSurfaceColor(theme) : RGB(42, 42, 42)));
                        FillRect(dc, &g_taskbarMenuRect, tmBg); DeleteObject(tmBg);
                        if (sciFiTheme) {
                            HBRUSH accent = CreateSolidBrush(colorFromTheme(hostedTaskbarHighlightColor(theme)));
                            RECT line{ g_taskbarMenuRect.left, g_taskbarMenuRect.top, g_taskbarMenuRect.right, g_taskbarMenuRect.top + 1 };
                            FillRect(dc, &line, accent);
                            DeleteObject(accent);
                        }
                        HPEN tmBorder = CreatePen(PS_SOLID, 1, colorFromTheme(sciFiTheme ? hostedPanelBorderColor(theme) : RGB(63, 63, 63)));
                        HGDIOBJ oldPen2 = SelectObject(dc, tmBorder);
                        HGDIOBJ oldBr2 = SelectObject(dc, GetStockObject(NULL_BRUSH));
                        Rectangle(dc, g_taskbarMenuRect.left, g_taskbarMenuRect.top, g_taskbarMenuRect.right, g_taskbarMenuRect.bottom);
                        SelectObject(dc, oldPen2); SelectObject(dc, oldBr2); DeleteObject(tmBorder);
                        SetBkMode(dc, TRANSPARENT);
                        for (int tmi = 0; tmi < tmItemCount; ++tmi) {
                            int iy = g_taskbarMenuRect.top + tmPad + tmi * tmItemH;
                            RECT itemR{ g_taskbarMenuRect.left + 1, iy, g_taskbarMenuRect.right - 1, iy + tmItemH };
                            bool hov = (cursor.x >= itemR.left && cursor.x <= itemR.right && cursor.y >= itemR.top && cursor.y <= itemR.bottom);
                            if (tmi == g_taskbarMenuSel || hov) {
                                const uint32_t itemColor = sciFiTheme
                                    ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), hov ? theme.accent : theme.mutedAccent, hov ? 22 : 16)
                                    : RGB(60, 80, 120);
                                HBRUSH sel = CreateSolidBrush(colorFromTheme(itemColor));
                                FillRect(dc, &itemR, sel);
                                DeleteObject(sel);
                            }
                            drawUiText(dc, itemR.left + 8, itemR.top + 6, tmLabels[tmi], RGB(230, 230, 240), FontRole::Small);
                        }
                    }
                }
                if (taskbarOwnedByViewport && g_taskbarAutoHide && !g_taskbarAutoHideController.visible()) {
                    const DisplayRect displayTaskbar = primaryTaskbarDisplayRect(desktop);
                    const TaskbarRect reveal = TaskbarRevealRect(
                        TaskbarRect{displayTaskbar.left, displayTaskbar.top, displayTaskbar.right, displayTaskbar.bottom},
                        static_cast<TaskbarDock>(g_taskbarPosition));
                    RECT revealRect{reveal.left, reveal.top, reveal.right, reveal.bottom};
                    HBRUSH revealBrush = CreateSolidBrush(colorFromTheme(hostedTaskbarHighlightColor(theme)));
                    FillRect(dc, &revealRect, revealBrush);
                    DeleteObject(revealBrush);
                }
                // Notification toasts (top-right, matching Legacy NotificationManager.cs)
                {
                    uint64_t nowTicks = nowMs( );
                    NotificationManager::Update(nowTicks);
                    auto notes = NotificationManager::Snapshot( );
                    int noteY = 8;
                    for (size_t ni = 0; ni < notes.size( ); ni++) {
                        const auto& n = notes[ni];
                        if (n.dismissed) continue;
                        const char* nmsg = n.message.c_str( );
                        int noteW = measureUiText(nmsg, (int)n.message.size(), FontRole::Default) + 24; if (noteW < 160) noteW = 160;
                        int noteH = 32;
                        int noteX = cr.right - noteW - 8;
                        RECT noteR{ noteX, noteY, noteX + noteW, noteY + noteH };
                        HBRUSH nb = CreateSolidBrush(n.level == NotificationLevel::Error ? RGB(120, 40, 40) : RGB(40, 55, 80));
                        FillRect(dc, &noteR, nb); DeleteObject(nb);
                        FrameRect(dc, &noteR, (HBRUSH)GetStockObject(WHITE_BRUSH));
                        drawUiText(dc, noteX + 12, noteY + 8, nmsg, (int)n.message.size(), RGB(240, 240, 240), FontRole::Default);
                        noteY += noteH + 4;
                    }
                }
                // Start menu popup (recent programs OR all programs)
                if (taskbarVisible && g_startMenuVisible) {
                    int smW = 440; // wider to accommodate two columns
                    int maxRows = 14;
                    int rowH = kStartMenuRowH;
                    int leftColW = 260; // left list column width
                    int rightColW = 160; // right column for shortcuts
                    int smH = maxRows * rowH + 10;
                    RECT sm = (g_taskbarPosition == TaskbarPosition::Top)
                        ? RECT{ startBtn.left, startBtn.bottom + 6, startBtn.left + smW, startBtn.bottom + 6 + smH }
                        : RECT{ startBtn.left, startBtn.top - smH - 6, startBtn.left + smW, startBtn.top - 6 };
                    if (sm.top < 0) { sm.top = 4; sm.bottom = sm.top + smH; }
                    if (sm.bottom > cr.bottom) { sm.bottom = cr.bottom - 4; sm.top = sm.bottom - smH; }
                    g_startMenuRect = sm;
                    HBRUSH mBg = CreateSolidBrush(colorFromTheme(sciFiTheme ? hostedPanelSurfaceColor(theme) : RGB(45, 45, 55)));
                    FillRect(dc, &sm, mBg);
                    DeleteObject(mBg);
                    if (sciFiTheme) {
                        HBRUSH accent = CreateSolidBrush(colorFromTheme(hostedTaskbarHighlightColor(theme)));
                        RECT line{ sm.left, sm.top, sm.right, sm.top + 1 };
                        FillRect(dc, &line, accent);
                        DeleteObject(accent);
                    }
                    HBRUSH mBorder = CreateSolidBrush(colorFromTheme(sciFiTheme ? hostedPanelBorderColor(theme) : RGB(255, 255, 255)));
                    FrameRect(dc, &sm, mBorder);
                    DeleteObject(mBorder);

                    // Left column - Recent Programs / All Programs list
                    int y = sm.top + 4;
                    HFONT f = (HFONT)GetStockObject(ANSI_VAR_FONT);
                    SelectObject(dc, f);
                    SetBkMode(dc, TRANSPARENT);
                    SetTextColor(dc, RGB(230, 230, 230));
                    int row = 0;
                    int startIndex = g_startMenuScroll;
                    bool freezeStartMenuHover = RightClickMenu::IsStartMenuAppMenuVisible();

                    if (g_startMenuAllProgs) {
                        // Show all programs alphabetically
                        for (size_t i = startIndex; i < g_startMenuAllProgsSorted.size( ) && row < maxRows; ++i) {
                            RECT r{ sm.left + 4, y, sm.left + leftColW - 4, y + rowH };
                            bool isSel = ((int)i == g_startMenuSel);
                            bool isHover = !freezeStartMenuHover && (cursor.x >= r.left && cursor.x <= r.right && cursor.y >= r.top && cursor.y <= r.bottom);
                            const uint32_t rowColor = sciFiTheme
                                ? (isSel
                                    ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.accent, 22)
                                    : (isHover
                                        ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.mutedAccent, 16)
                                        : WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.windowBorder, 8)))
                                : (isSel ? RGB(80, 100, 150) : (isHover ? RGB(70, 90, 130) : RGB(55, 55, 70)));
                            HBRUSH rb = CreateSolidBrush(colorFromTheme(rowColor));
                            FillRect(dc, &r, rb);
                            DeleteObject(rb);
                            
                            // Draw focus indicator if selected (keyboard focus)
                            if (isSel && !isHover) {
                                FocusIndicator::DrawFocusRect(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 3, 2, 2);
                            }
                            
                            std::string txt = g_startMenuAllProgsSorted[i];
                            int textX = r.left + 4;
                            drawStartMenuIcon(dc, r, txt, textX);
                            drawUiText(dc, textX, centeredUiTextY(r.top, rowH), txt, sciFiTheme ? RGB(232, 236, 246) : RGB(230, 230, 230), FontRole::Default);
                            y += rowH; row++;
                        }
                    } else {
                        // Show recent programs
                        for (size_t i = startIndex; i < g_startMenuPinnedRecent.size( ) && row < maxRows; ++i) {
                            RECT r{ sm.left + 4, y, sm.left + leftColW - 4, y + rowH };
                            bool isSel = ((int)i == g_startMenuSel);
                            bool isHover = !freezeStartMenuHover && (cursor.x >= r.left && cursor.x <= r.right && cursor.y >= r.top && cursor.y <= r.bottom);
                            const uint32_t rowColor = sciFiTheme
                                ? (isSel
                                    ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.accent, 22)
                                    : (isHover
                                        ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.mutedAccent, 16)
                                        : WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.windowBorder, 8)))
                                : (isSel ? RGB(80, 100, 150) : (isHover ? RGB(70, 90, 130) : RGB(55, 55, 70)));
                            HBRUSH rb = CreateSolidBrush(colorFromTheme(rowColor));
                            FillRect(dc, &r, rb);
                            DeleteObject(rb);
                            
                            // Draw focus indicator if selected (keyboard focus)
                            if (isSel && !isHover) {
                                FocusIndicator::DrawFocusRect(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 3, 2, 2);
                            }
                            
                            std::string txt = g_startMenuPinnedRecent[i];
                            int textX = r.left + 4;
                            drawStartMenuIcon(dc, r, txt, textX);
                            drawUiText(dc, textX, centeredUiTextY(r.top, rowH), txt, sciFiTheme ? RGB(232, 236, 246) : RGB(230, 230, 230), FontRole::Default);
                            y += rowH; row++;
                        }
                    }

                    // Right column - shortcuts
                    int rcX = sm.left + leftColW + 4;
                    int rcY = sm.top + 6;
                    SetTextColor(dc, RGB(200, 200, 200));
                    for (const auto& shortcut : kStartMenuRightColumnShortcuts) {
                        RECT rc{ rcX, rcY, sm.right - 6, rcY + rowH };
                        bool isHover = !freezeStartMenuHover && (cursor.x >= rc.left && cursor.x <= rc.right && cursor.y >= rc.top && cursor.y <= rc.bottom);
                        if (isHover) {
                            HBRUSH hb = CreateSolidBrush(colorFromTheme(sciFiTheme ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.accent, 18) : RGB(70, 90, 130)));
                            FillRect(dc, &rc, hb);
                            DeleteObject(hb);
                        }
                        int textX = rc.left + 6;
                        drawStartMenuIcon(dc, rc, shortcut.label, textX);
                        drawUiText(dc, textX, centeredUiTextY(rc.top, rowH), shortcut.label, static_cast<int>(std::strlen(shortcut.label)), sciFiTheme ? RGB(220, 228, 244) : RGB(200, 200, 200), FontRole::Default);
                        rcY += rowH + kStartMenuRowGap;
                    }

                    // Bottom area - "All Programs" toggle button
                    int btnY = sm.bottom - 30;
                    RECT allProgBtn{ sm.left + 6, btnY, sm.left + leftColW - 6, btnY + 24 };
                    bool overAllProg = !freezeStartMenuHover && (cursor.x >= allProgBtn.left && cursor.x <= allProgBtn.right && cursor.y >= allProgBtn.top && cursor.y <= allProgBtn.bottom);
                    HBRUSH apb = CreateSolidBrush(colorFromTheme(sciFiTheme
                        ? (overAllProg
                            ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.mutedAccent, 20)
                            : WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.windowBorder, 12))
                        : (overAllProg ? RGB(70, 80, 100) : RGB(60, 60, 75))));
                    FillRect(dc, &allProgBtn, apb); DeleteObject(apb);
                    if (sciFiTheme) {
                        HBRUSH apbBorder = CreateSolidBrush(colorFromTheme(hostedPanelBorderColor(theme)));
                        FrameRect(dc, &allProgBtn, apbBorder);
                        DeleteObject(apbBorder);
                    } else {
                        FrameRect(dc, &allProgBtn, (HBRUSH)GetStockObject(WHITE_BRUSH));
                    }
                    const char* btnText = g_startMenuAllProgs ? "Recent Programs" : "All Programs";
                    drawUiText(dc, allProgBtn.left + 8, centeredUiTextY(allProgBtn.top, allProgBtn.bottom - allProgBtn.top), btnText, sciFiTheme ? RGB(232, 236, 246) : RGB(230, 230, 230), FontRole::Default);

                    // Power menu area (bottom-right)
                    int shutdownBtnW = 80;
                    int shutdownBtnH = 24;
                    RECT shutdownBtn{ sm.right - shutdownBtnW - 30, btnY, sm.right - 30, btnY + shutdownBtnH };
                    bool overShutdown = !freezeStartMenuHover && (cursor.x >= shutdownBtn.left && cursor.x <= shutdownBtn.right && cursor.y >= shutdownBtn.top && cursor.y <= shutdownBtn.bottom);
                    HBRUSH sdb = CreateSolidBrush(colorFromTheme(sciFiTheme
                        ? (overShutdown
                            ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.accent, 18)
                            : WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(theme), theme.windowBorder, 12))
                        : (overShutdown ? RGB(80, 40, 40) : RGB(60, 60, 75))));
                    FillRect(dc, &shutdownBtn, sdb); DeleteObject(sdb);
                    if (sciFiTheme) {
                        HBRUSH sbBorder = CreateSolidBrush(colorFromTheme(hostedPanelBorderColor(theme)));
                        FrameRect(dc, &shutdownBtn, sbBorder);
                        DeleteObject(sbBorder);
                    } else {
                        FrameRect(dc, &shutdownBtn, (HBRUSH)GetStockObject(WHITE_BRUSH));
                    }
                    drawUiText(dc, shutdownBtn.left + 10, centeredUiTextY(shutdownBtn.top, shutdownBtn.bottom - shutdownBtn.top), "Shutdown", 8, sciFiTheme ? RGB(232, 236, 246) : RGB(230, 230, 230), FontRole::Default);
                }

                // Right-click context menus are top-level popups over Start and desktop surfaces.
                RightClickMenu::Draw(dc);

                if (g_taskbarSettingsVisible) {
                    const DesktopTheme& settingsTheme = GetCurrentDesktopTheme();
                    const bool settingsSciFi = settingsTheme.id == DesktopThemeId::SciFi;
                    RECT settingsRect{g_taskbarSettingsRect.left, g_taskbarSettingsRect.top,
                        g_taskbarSettingsRect.right, g_taskbarSettingsRect.bottom};
                    HBRUSH settingsBg = CreateSolidBrush(colorFromTheme(settingsSciFi
                        ? hostedPanelSurfaceColor(settingsTheme) : RGB(42, 42, 42)));
                    FillRect(dc, &settingsRect, settingsBg);
                    DeleteObject(settingsBg);
                    HPEN settingsBorder = CreatePen(PS_SOLID, 1, colorFromTheme(settingsSciFi
                        ? hostedPanelBorderColor(settingsTheme) : RGB(70, 70, 76)));
                    HGDIOBJ oldSettingsPen = SelectObject(dc, settingsBorder);
                    HGDIOBJ oldSettingsBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
                    Rectangle(dc, settingsRect.left, settingsRect.top, settingsRect.right, settingsRect.bottom);
                    SelectObject(dc, oldSettingsPen);
                    SelectObject(dc, oldSettingsBrush);
                    DeleteObject(settingsBorder);
                    RECT headerRect{settingsRect.left + 1, settingsRect.top + 1,
                        settingsRect.right - 1, settingsRect.top + kTaskbarSettingsHeaderHeight};
                    HBRUSH headerBrush = CreateSolidBrush(colorFromTheme(settingsSciFi
                        ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(settingsTheme), settingsTheme.accent, 16)
                        : RGB(54, 62, 76)));
                    FillRect(dc, &headerRect, headerBrush);
                    DeleteObject(headerBrush);
                    drawUiText(dc, headerRect.left + 9, headerRect.top + 7,
                        "Taskbar settings", RGB(238, 241, 248), FontRole::Small);
                    SetBkMode(dc, TRANSPARENT);
                    const std::vector<std::string> settingsLabels = hostedTaskbarSettingsLabels();
                    for (int row = 0; row < kTaskbarSettingsRowCount && row < static_cast<int>(settingsLabels.size()); ++row) {
                        const int rowTop = settingsRect.top + kTaskbarSettingsHeaderHeight + row * kTaskbarSettingsRowHeight;
                        RECT rowRect{settingsRect.left + 1, rowTop,
                            settingsRect.right - 1, rowTop + kTaskbarSettingsRowHeight};
                        if (g_taskbarPointerKnown && g_taskbarPointerX >= rowRect.left &&
                            g_taskbarPointerX < rowRect.right && g_taskbarPointerY >= rowRect.top &&
                            g_taskbarPointerY < rowRect.bottom) {
                            HBRUSH hoverBrush = CreateSolidBrush(colorFromTheme(settingsSciFi
                                ? WindowRenderer::BlendThemeColor(hostedPanelSurfaceColor(settingsTheme), settingsTheme.accent, 20)
                                : RGB(61, 77, 105)));
                            FillRect(dc, &rowRect, hoverBrush);
                            DeleteObject(hoverBrush);
                        }
                        drawUiText(dc, rowRect.left + 9, rowRect.top + 5,
                            settingsLabels[static_cast<size_t>(row)].c_str(), RGB(226, 230, 239), FontRole::Small);
                    }
                }

                // Capture framebuffer for VNC if server is running.
                // When using the GDI backend we still capture from the
                // window DC because the compositor paints via GDI calls.
                // Once the compositor migrates to painting into the
                // VideoBackend pixel buffer, feedVncFromBackend() will
                // be the sole path and this block can be removed.
                if (h == g_hwnd && vnc::VncServer::IsRunning( )) {
                    const uint64_t vncStartMs = nowMs( );
                    // Capture the completed hosted frame, not the visible DC, so VNC
                    // stays aligned with the atomic offscreen composition result.
                    if (hostedOffscreenReady && s_hostedPaintPixels) {
                        vnc::VncServer::UpdateFramebuffer(
                            reinterpret_cast<const uint8_t*>(s_hostedPaintPixels),
                            clientW,
                            clientH,
                            clientW * 4);

                        // Keep the compatibility backend buffer in sync for callers
                        // that still read from VideoBackend on the hosted path.
                        if (g_videoBackend && g_videoBackend->getPixels( )) {
                            uint32_t* dst = g_videoBackend->getPixels( );
                            int bw = g_videoBackend->getWidth( );
                            int bh = g_videoBackend->getHeight( );
                            int copyW = clientW < bw ? clientW : bw;
                            int copyH = clientH < bh ? clientH : bh;
                            for (int y = 0; y < copyH; ++y) {
                                std::memcpy(dst + y * bw, s_hostedPaintPixels + y * clientW, static_cast<size_t>(copyW) * 4);
                            }
                        }
                    } else {
                        HDC memDC = CreateCompatibleDC(drawDc);
                        HBITMAP memBitmap = CreateCompatibleBitmap(drawDc, clientW, clientH);
                        HGDIOBJ oldBitmap = SelectObject(memDC, memBitmap);
                        BitBlt(memDC, 0, 0, clientW, clientH, drawDc, 0, 0, SRCCOPY);

                        BITMAPINFO bmi{};
                        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        bmi.bmiHeader.biWidth = clientW;
                        bmi.bmiHeader.biHeight = -clientH; // negative for top-down
                        bmi.bmiHeader.biPlanes = 1;
                        bmi.bmiHeader.biBitCount = 32;
                        bmi.bmiHeader.biCompression = BI_RGB;

                        std::vector<uint8_t> pixels(clientW * clientH * 4);
                        GetDIBits(memDC, memBitmap, 0, clientH, pixels.data( ), &bmi, DIB_RGB_COLORS);
                        vnc::VncServer::UpdateFramebuffer(pixels.data( ), clientW, clientH, clientW * 4);

                        // Also copy into the video backend buffer so the legacy
                        // compatibility path remains synchronized.
                        if (g_videoBackend && g_videoBackend->getPixels( )) {
                            uint32_t* dst = g_videoBackend->getPixels( );
                            int bw = g_videoBackend->getWidth( );
                            int bh = g_videoBackend->getHeight( );
                            int copyW = clientW < bw ? clientW : bw;
                            int copyH = clientH < bh ? clientH : bh;
                            const uint32_t* src = reinterpret_cast<const uint32_t*>(pixels.data( ));
                            for (int y = 0; y < copyH; ++y) {
                                std::memcpy(dst + y * bw, src + y * clientW, static_cast<size_t>(copyW) * 4);
                            }
                        }

                        SelectObject(memDC, oldBitmap);
                        DeleteObject(memBitmap);
                        DeleteDC(memDC);
                    }
                    vncDurationMs = nowMs( ) - vncStartMs;
                }

                if (viewportTranslated) {
                    SetViewportOrgEx(dc, oldViewportOrigin.x, oldViewportOrigin.y, nullptr);
                }

#undef dc
                // Present the fully composed hosted frame in one blit.
                if (hostedOffscreenReady && drawDc != visibleDc) {
                    BitBlt(visibleDc, 0, 0, clientW, clientH, drawDc, 0, 0, SRCCOPY);
                }

                g_presentationBusy.store(false, std::memory_order_release);
                EndPaint(h, &ps);
                uint64_t completedPaintGeneration = 0;
                if (paintedFrameWindowId != 0) {
                    std::lock_guard<std::mutex> lk(g_lock);
                    auto painted = g_windows.find(paintedFrameWindowId);
                    if (painted != g_windows.end( ) &&
                        ((painted->second.captureFrozen && painted->second.captureFrozenGeneration == paintedFrameGeneration) ||
                         (!painted->second.captureFrozen && painted->second.frameGeneration == paintedFrameGeneration))) {
                        painted->second.paintGeneration = paintedFrameGeneration;
                        completedPaintGeneration = painted->second.paintGeneration;
                    }
                }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                if (hostedFrameDiagnosticsEnabled( ) && paintedFrameWindowId != 0) {
                    Logger::write(LogLevel::Info,
                        std::string("Compositor paint complete windowId=") + std::to_string(paintedFrameWindowId) +
                        " frameGeneration=" + std::to_string(paintedFrameGeneration) +
                        " paintGeneration=" + std::to_string(completedPaintGeneration));
                }
#endif
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                hostedFreezeDiagnosticsOnPaintEnd(nowMs( ) - paintStartMs, vncDurationMs);
#endif
                return 0;
            }
            case WM_LBUTTONDOWN: {
                const int localX = GET_X_LPARAM(l);
                const int localY = GET_Y_LPARAM(l);
                int mx = localX;
                int my = localY;
                RECT cr; GetClientRect(h, &cr);
                const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                const DisplayRenderTarget renderTarget = hostedRenderTargetForWindow(h, desktop, cr.right - cr.left, cr.bottom - cr.top);
                const DisplayViewport viewport = renderTarget.viewportDescriptor();
                const bool syntheticExtend = syntheticExtendModeActive(desktop);
                mapHostedInputPointToVirtual(mx, my, desktop, viewport);
                g_taskbarPointerX = mx;
                g_taskbarPointerY = my;
                g_taskbarPointerKnown = true;
                if (updateHostedTaskbarAutoHide(mx, my, desktop, viewport)) requestRepaint();
                g_taskbarPress.pointerDown(mx, my);
                updateHostedTaskbarPointerVisuals(h, mx, my, true, true,
                    desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                const TaskbarRect clickReveal = TaskbarRevealRect(
                    hostedTaskbarAutoHideRect(desktop, viewport),
                    static_cast<TaskbarDock>(g_taskbarPosition));
                if (g_taskbarAutoHide && !g_taskbarAutoHideController.visible() && clickReveal.contains(mx, my)) {
                    requestRepaint();
                    return 0;
                }
                const bool taskbarVisible = hostedPrimaryTaskbarVisibleInViewport(desktop, viewport) &&
                    g_taskbarAutoHideController.visible();
                if (hostedSyntheticDualWindowOutputEnabled()) {
                    hostedDualWindowTrace(
                        std::string("WM_LBUTTONDOWN hwnd=")
                            + hostedWindowHandleString(h)
                            + " targetIndex=" + std::to_string(renderTarget.targetIndex)
                            + " local=" + std::to_string(localX) + "," + std::to_string(localY)
                            + " virtual=" + std::to_string(mx) + "," + std::to_string(my)
                            + " viewportOrigin=" + std::to_string(viewport.originX) + "," + std::to_string(viewport.originY)
                            + " taskbarVisible=" + hostedBoolText(taskbarVisible));
                }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                if (hostedInputDiagnosticsEnabled( )) {
                    std::ostringstream oss;
                    oss << "WM_LBUTTONDOWN entry " << hostedInputWindowContext(h)
                        << " x=" << localX << " y=" << localY
                        << " captureBefore=" << hostedInputHandle(GetCapture( ));
                    hostedInputDiagnostic(oss.str( ));
                }
#endif
                if (Compositor::isDesktopFolderRenameActive()) {
                    // Click-away is treated as cancel for safety; Enter commits the rename explicitly.
                    if (!Compositor::desktopFolderRenameContainsPoint(mx, my)) {
                        Compositor::cancelDesktopFolderRename();
                    }
                    requestRepaint();
                    return 0;
                }
                { std::lock_guard<std::mutex> lk(g_lock); if (blockInputBehindModal(mx, my)) { requestRepaint( ); return 0; } }
                if (g_taskbarSettingsVisible) {
                    const bool insideSettings = mx >= g_taskbarSettingsRect.left && mx < g_taskbarSettingsRect.right &&
                        my >= g_taskbarSettingsRect.top && my < g_taskbarSettingsRect.bottom;
                    if (insideSettings) {
                        const int rowOffset = my - g_taskbarSettingsRect.top - kTaskbarSettingsHeaderHeight;
                        const int row = rowOffset < 0 ? -1 : rowOffset / kTaskbarSettingsRowHeight;
                        if (row >= 0 && row < kTaskbarSettingsRowCount) {
                            if (row == 0) {
                                g_taskbarPosition = static_cast<TaskbarPosition>(
                                    (static_cast<int>(g_taskbarPosition) + 1) % 4);
                            } else if (row == 1) {
                                g_taskbarSizeMode = static_cast<TaskbarSizeMode>(
                                    (static_cast<int>(g_taskbarSizeMode) + 1) % 3);
                            } else if (row == 2) {
                                g_taskbarAutoHide = !g_taskbarAutoHide;
                            } else if (row == 3) {
                                g_taskbarPresentation = g_taskbarPresentation == TaskbarPresentation::IconsAndLabels
                                    ? TaskbarPresentation::IconsOnly : TaskbarPresentation::IconsAndLabels;
                            } else if (row == 4) {
                                g_taskbarShowPreviews = !g_taskbarShowPreviews;
                            } else if (row == 5) {
                                g_taskbarShowActivity = !g_taskbarShowActivity;
                            }
                            g_taskbarSettingsVisible = false;
                            saveDesktopConfig();
                            syncTaskbarPreferencesFromConfig();
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                for (auto& item : g_windows) {
                                    WinInfo& wi = item.second;
                                    if (!wi.maximized || wi.minimized || wi.tombstoned) continue;
                                    const DisplayRect oldRect{wi.x, wi.y, wi.x + wi.w, wi.y + wi.h};
                                    const DisplayRect work = monitorWorkAreaForWindow(desktop, viewport, oldRect);
                                    wi.x = work.left;
                                    wi.y = work.top;
                                    wi.w = work.width();
                                    wi.h = work.height();
                                    wi.dirty = true;
                                }
                            }
                        } else {
                            g_taskbarSettingsVisible = false;
                        }
                        requestRepaint();
                        return 0;
                    }
                    g_taskbarSettingsVisible = false;
                }
                // Dismiss right-click menu on any left click
                if (RightClickMenu::IsVisible( )) { RightClickMenu::HandleClick(mx, my); requestRepaint( ); return 0; }
                // Handle taskbar right-click menu click
                if (g_taskbarMenuVisible) {
                    const int tmItemH = 28; const int tmPad = 6;
                    const int tmItemCount = 4;
                    if (mx >= g_taskbarMenuRect.left && mx <= g_taskbarMenuRect.right &&
                        my >= g_taskbarMenuRect.top && my <= g_taskbarMenuRect.bottom) {
                        const int itemOffset = my - g_taskbarMenuRect.top - tmPad;
                        const int idx = itemOffset < 0 ? -1 : itemOffset / tmItemH;
                        if (idx >= 0 && idx < tmItemCount) {
                            g_taskbarMenuVisible = false;
                            if (idx == 0) { launchAction("TaskManager"); }
                            else if (idx == 1) { publishOut(MsgType::MT_WidgetEvt, "REBOOT"); }
                            else if (idx == 2) { publishOut(MsgType::MT_WidgetEvt, "LOGOFF"); }
                            else openHostedTaskbarSettingsMenu(g_taskbarMenuRect.left, g_taskbarMenuRect.top, viewport);
                            requestRepaint( ); return 0;
                        }
                    }
                    g_taskbarMenuVisible = false;
                    requestRepaint( ); return 0;
                }
                if (!g_taskbarPreviewAppId.empty() || g_taskbarPreviewWindowId != 0) {
                    const DesktopTheme& previewTheme = GetCurrentDesktopTheme();
                    const WorkRect previewTaskbar = taskbarWorkRectForViewport(
                        desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                    const std::vector<TaskbarApplicationEntry> previewEntries = Compositor::taskbarApplications();
                    const std::vector<TaskbarButtonRect> previewButtons = hostedTaskbarButtonLayout(
                        previewEntries, previewTaskbar, previewTheme);
                    const TaskbarRect previewDisplay = hostedTaskbarDisplayBounds(viewport);
                    uint64_t previewWindowId = 0;
                    if (hostedTaskbarPreviewCardAt(mx, my, previewEntries, previewButtons,
                        previewDisplay, previewWindowId)) {
                        g_taskbarPreviewAppId.clear();
                        g_taskbarPreviewWindowId = 0;
                        Compositor::dispatchTaskbarWindowAction(TaskbarWindowAction::Activate, previewWindowId);
                        requestRepaint();
                        return 0;
                    }
                    if (hostedTaskbarPointInPreview(mx, my, previewEntries, previewButtons, previewDisplay)) {
                        requestRepaint();
                        return 0;
                    }
                    g_taskbarPreviewAppId.clear();
                    g_taskbarPreviewWindowId = 0;
                }
                // Show Desktop button (thin sliver on far right of taskbar)
                if (taskbarVisible) {
                    WorkRect tbWork = syntheticExtend
                        ? displayRectToWorkRect(primaryTaskbarDisplayRect(desktop))
                        : taskbarRectForBounds(cr.right - cr.left, cr.bottom - cr.top);
                    bool taskbarVertical = (g_taskbarPosition == TaskbarPosition::Left || g_taskbarPosition == TaskbarPosition::Right);
                    const DesktopTheme& theme = GetCurrentDesktopTheme();
                    { int sdW = 6; RECT sdRect = taskbarVertical ? RECT{ tbWork.left, tbWork.bottom - sdW, tbWork.right, tbWork.bottom } : RECT{ tbWork.right - sdW, tbWork.top, tbWork.right, tbWork.bottom }; if (mx >= sdRect.left && my >= sdRect.top && mx <= sdRect.right && my <= sdRect.bottom) { ipc::Message sdm; sdm.type = static_cast<uint32_t>(gui::MsgType::MT_ShowDesktopToggle); handleMessage(sdm); requestRepaint( ); return 0; } }
                    RECT startBtn = hostedStartButtonRect(theme, tbWork); // Start button toggle
                    if (mx >= startBtn.left && mx <= startBtn.right && my >= startBtn.top && my <= startBtn.bottom) {
                        g_startMenuVisible = !g_startMenuVisible;
                        if (g_startMenuVisible) {
                            g_startMenuSel = 0;
                            g_startMenuScroll = 0;
                            g_startMenuAllProgs = false; // reset to recent view
                            refreshAllProgramsList( ); // ensure sorted list is ready
                        }
                        requestRepaint( );
                        return 0;
                    }
                    // Start menu click
                    if (handleStartMenuLeftClick(mx, my)) {
                        return 0;
                    }
                }
                // Desktop icon click (selection / double / drag initiation)
                // Skip if a visible window is at the click position (windows are above desktop icons)
                {
                    bool windowAtClick = false;
                    { std::lock_guard<std::mutex> lk(g_lock); windowAtClick = (hitWindowAt(mx, my) != nullptr); }
                    WorkRect work = syntheticExtend
                        ? displayRectToWorkRect(desktopBoundsRect(desktop))
                        : desktopWorkAreaForBounds(cr.right - cr.left, cr.bottom - cr.top);
                    if (!windowAtClick && mx >= work.left && mx < work.right && my >= work.top && my < work.bottom) {
                        int hitIdx = HitTestDesktopIcon(mx, my);
                        bool ctrlDown = IsCtrlDown( );
                        bool shiftDown = IsShiftDown( );
                        if (hitIdx >= 0) {
                            uint64_t now = nowMs( );
                            if (g_lastItemIndex == hitIdx && (now - g_lastItemClickTicks) < 450) {
                                openDesktopItem(hitIdx);
                                g_lastItemIndex = -1;
                                g_lastItemClickTicks = 0;
                            } else {
                                if (shiftDown) SelectDesktopIconRange(g_lastSelectedDesktopIconIndex, hitIdx);
                                else if (ctrlDown) ToggleDesktopIconSelection(hitIdx);
                                else SelectDesktopIcon(hitIdx, false);
                                g_lastItemIndex = hitIdx;
                                g_lastItemClickTicks = now;
                                if (g_items[hitIdx].selected) {
                                    g_iconDragPending = true;
                                    g_iconDragIndex = hitIdx;
                                    g_iconDragStartX = mx;
                                    g_iconDragStartY = my;
                                    g_iconDragOffX = mx - g_items[hitIdx].ix;
                                    g_iconDragOffY = my - g_items[hitIdx].iy;
                                    SetCapture(h);
                                }
                            }
                            requestRepaint( );
                            return 0;
                        }

                        if (!ctrlDown) ClearDesktopIconSelection( );
                        g_iconSelectionDragPending = true;
                        g_iconSelectionDragActive = false;
                        g_iconSelectionStartX = mx;
                        g_iconSelectionStartY = my;
                        g_iconSelectionCurrentX = mx;
                        g_iconSelectionCurrentY = my;
                        g_iconSelectionAdditive = ctrlDown;
                        SetCapture(h);
                        requestRepaint( );
                        return 0;
                    }
                }
                if (taskbarVisible) {
                    const size_t entryIndex = hitTestTaskbarButton(mx, my, desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                    const std::vector<TaskbarApplicationEntry> entries = Compositor::taskbarApplications();
                    if (entryIndex == kTaskbarOverflowEntry) {
                        const DesktopTheme& theme = GetCurrentDesktopTheme();
                        const WorkRect taskbar = taskbarWorkRectForViewport(
                            desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                        const std::vector<TaskbarButtonRect> buttons = hostedTaskbarButtonLayout(entries, taskbar, theme);
                        const size_t firstOverflow = static_cast<size_t>(std::count_if(
                            buttons.begin(), buttons.end(), [](const TaskbarButtonRect& item) {
                                return item.entryIndex != kTaskbarOverflowEntry;
                            }));
                        g_taskbarPreviewAppId.clear();
                        g_taskbarPreviewWindowId = 0;
                        RightClickMenu::ShowForTaskbarOverflow(mx, my, entries, firstOverflow);
                        requestRepaint();
                        return 0;
                    }
                    if (entryIndex < entries.size()) {
                        const TaskbarApplicationEntry& entry = entries[entryIndex];
                        const TaskbarClickDecision decision = DecideTaskbarEntryClick(entry);
                        if (decision.action == TaskbarClickAction::ShowWindowChooser) {
                            RightClickMenu::ShowForTaskbarApp(mx, my, entry);
                        } else if (decision.action == TaskbarClickAction::Launch) {
                            std::string error;
                            if (!Compositor::launchTaskbarApp(entry.appId, error)) {
                                Logger::write(LogLevel::Warn, "Taskbar launch failed appId=" + entry.appId + " reason=" + error);
                            }
                        } else if (decision.action == TaskbarClickAction::Activate) {
                            Compositor::dispatchTaskbarWindowAction(TaskbarWindowAction::Activate, decision.windowId);
                        } else if (decision.action == TaskbarClickAction::Minimize) {
                            Compositor::dispatchTaskbarWindowAction(TaskbarWindowAction::Minimize, decision.windowId);
                        }
                        requestRepaint();
                        return 0;
                    }
                }
                // pass to widget handling and general mouse handling
                uint64_t ownerPid = 0; uint64_t targetWindow = 0; { std::lock_guard<std::mutex> lk(g_lock); WinInfo* hitWin = hitWindowAt(mx, my); if (hitWin) { ownerPid = hitWin->ownerPid; targetWindow = hitWin->id; } else { ownerPid = inputOwnerPid( ); targetWindow = g_modalWindow ? g_modalWindow : g_focus; } }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                hostedInputDiagnostic(std::string("WM_LBUTTONDOWN before compositor handleMouse ") + hostedInputWindowContext(h) +
                    " x=" + std::to_string(mx) + " y=" + std::to_string(my));
#endif
                const bool capture = Compositor::handleMouse(mx, my, true, false, &viewport);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                hostedInputDiagnostic(std::string("WM_LBUTTONDOWN after compositor handleMouse captureRequested=") +
                    (capture ? "1 " : "0 ") + hostedInputWindowContext(h));
                if (capture) {
                    hostedInputDiagnostic(std::string("WM_LBUTTONDOWN before SetCapture ") + hostedInputWindowContext(h));
                    SetCapture(h);
                    hostedInputDiagnostic(std::string("WM_LBUTTONDOWN after SetCapture ") + hostedInputWindowContext(h));
                }
#else
                (void)capture;
#endif
                { std::lock_guard<std::mutex> lk(g_lock); gxos::gui::pointerbuttons::OnDown(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonLeft); }
                publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 1, "down", ownerPid, targetWindow), ownerPid);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                hostedInputDiagnostic(std::string("WM_LBUTTONDOWN return ") + hostedInputWindowContext(h) +
                    " captureAtReturn=" + hostedInputHandle(GetCapture( )));
#endif
                return 0;
            }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            case WM_CAPTURECHANGED:
                if (hostedInputDiagnosticsEnabled( )) {
                    hostedInputDiagnostic(std::string("WM_CAPTURECHANGED ") + hostedInputWindowContext(h) +
                        " newCapture=" + hostedInputHandle(reinterpret_cast<HWND>(l)) +
                        " state=" + Compositor::hostedTitleInputStateDiagnostic(0, 0));
                }
                Compositor::handleMouseCaptureLost( );
                return 0;
            case WM_CANCELMODE:
                if (hostedInputDiagnosticsEnabled( )) {
                    hostedInputDiagnostic(std::string("WM_CANCELMODE ") + hostedInputWindowContext(h) +
                        " state=" + Compositor::hostedTitleInputStateDiagnostic(0, 0));
                }
                Compositor::handleMouseCaptureLost( );
                if (GetCapture( ) == h) ReleaseCapture( );
                return 0;
#endif
            case WM_RBUTTONDOWN: {
                int mx = GET_X_LPARAM(l); int my = GET_Y_LPARAM(l);
                RECT cr; GetClientRect(h, &cr);
                const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                const DisplayViewport viewport = hostedViewportForWindow(h, desktop, cr.right - cr.left, cr.bottom - cr.top);
                const bool syntheticExtend = syntheticExtendModeActive(desktop);
                mapHostedInputPointToVirtual(mx, my, desktop, viewport);
                g_taskbarPointerX = mx;
                g_taskbarPointerY = my;
                g_taskbarPointerKnown = true;
                if (updateHostedTaskbarAutoHide(mx, my, desktop, viewport)) requestRepaint();
                const TaskbarRect clickReveal = TaskbarRevealRect(
                    hostedTaskbarAutoHideRect(desktop, viewport),
                    static_cast<TaskbarDock>(g_taskbarPosition));
                if (g_taskbarAutoHide && !g_taskbarAutoHideController.visible() && clickReveal.contains(mx, my)) {
                    requestRepaint();
                    return 0;
                }
                if (Compositor::isDesktopFolderRenameActive()) {
                    // Keep the editor exclusive while rename mode is active; cancel only if the click leaves the target.
                    if (!Compositor::desktopFolderRenameContainsPoint(mx, my)) {
                        Compositor::cancelDesktopFolderRename();
                    }
                    requestRepaint();
                    return 0;
                }
                { std::lock_guard<std::mutex> lk(g_lock); if (blockInputBehindModal(mx, my)) { requestRepaint( ); return 0; } } if (g_startMenuVisible && mx >= g_startMenuRect.left && mx <= g_startMenuRect.right && my >= g_startMenuRect.top && my <= g_startMenuRect.bottom) {
                    const int leftColW = 260;
                    const int rowH = kStartMenuRowH;
                    const int listTop = g_startMenuRect.top + 4;
                    const int btnY = g_startMenuRect.bottom - 30;
                    if (mx >= g_startMenuRect.left && mx <= g_startMenuRect.left + leftColW && my >= listTop && my <= btnY - 4) {
                        int idx = (my - listTop) / rowH + g_startMenuScroll;
                        int itemCount = g_startMenuAllProgs ? (int)g_startMenuAllProgsSorted.size() : (int)g_startMenuPinnedRecent.size();
                        if (idx >= 0 && idx < itemCount) {
                            std::string action = g_startMenuAllProgs
                                ? startMenuActionAt(g_startMenuAllProgsSorted, g_startMenuAllProgsTargetIds, idx)
                                : startMenuActionAt(g_startMenuPinnedRecent, g_startMenuPinnedRecentTargetIds, idx);
                            const std::string canonicalAppId = g_startMenuAllProgs
                                ? startMenuCanonicalAppIdAt(g_startMenuAllProgsSorted, g_startMenuAllProgsTargetIds, idx)
                                : startMenuCanonicalAppIdAt(g_startMenuPinnedRecent, g_startMenuPinnedRecentTargetIds, idx);
                            Logger::write(LogLevel::Info, "Start Menu context menu creation requested for app: " + action);
                            g_startMenuSel = idx;
                            RightClickMenu::ShowForStartMenuApp(mx, my, action, canonicalAppId);
                            requestRepaint();
                            return 0;
                        }
                    }
                }
                // Desktop icon right-click pin/unpin or taskbar right-click menu
                WorkRect tbWork = syntheticExtend
                    ? displayRectToWorkRect(primaryTaskbarDisplayRect(desktop))
                    : taskbarRectForBounds(cr.right - cr.left, cr.bottom - cr.top);
                WorkRect work = syntheticExtend
                    ? displayRectToWorkRect(desktopBoundsRect(desktop))
                    : desktopWorkAreaForBounds(cr.right - cr.left, cr.bottom - cr.top);
                bool inTaskbar = mx >= tbWork.left && mx < tbWork.right && my >= tbWork.top && my < tbWork.bottom;
                bool inWorkArea = mx >= work.left && mx < work.right && my >= work.top && my < work.bottom;
                // Taskbar right-click: show context menu
                if (inTaskbar) {
                    const size_t entryIndex = hitTestTaskbarButton(mx, my, desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                    const std::vector<TaskbarApplicationEntry> entries = Compositor::taskbarApplications();
                    if (entryIndex < entries.size()) {
                        RightClickMenu::ShowForTaskbarApp(mx, my, entries[entryIndex]);
                    } else {
                        const int tmItemH = 28; const int tmItemCount = 4; const int tmPad = 6;
                        int tmH = tmItemH * tmItemCount + tmPad * 2;
                        int tmW = 180;
                        const TaskbarRect displayBounds = hostedTaskbarDisplayBounds(viewport);
                        tmW = std::min(tmW, displayBounds.width());
                        tmH = std::min(tmH, displayBounds.height());
                        const bool verticalTaskbar = g_taskbarPosition == TaskbarPosition::Left ||
                            g_taskbarPosition == TaskbarPosition::Right;
                        int tmX = verticalTaskbar
                            ? (g_taskbarPosition == TaskbarPosition::Left ? tbWork.right + 4 : tbWork.left - tmW - 4)
                            : mx;
                        int tmY = verticalTaskbar ? my :
                            (g_taskbarPosition == TaskbarPosition::Top ? tbWork.bottom + 4 : tbWork.top - tmH);
                        tmX = std::clamp(tmX, displayBounds.left, displayBounds.right - tmW);
                        tmY = std::clamp(tmY, displayBounds.top, displayBounds.bottom - tmH);
                        g_taskbarMenuRect = { tmX, tmY, tmX + tmW, tmY + tmH };
                        g_taskbarMenuVisible = true;
                        g_taskbarMenuSel = -1;
                        g_startMenuVisible = false;
                    }
                    requestRepaint( ); return 0;
                }
                if (inWorkArea) {
                    // Check if right-click is on a window
                    WinInfo* hitWin = nullptr;
                    uint64_t ownerPid = 0;
                    {
                        std::lock_guard<std::mutex> lk(g_lock);
                        hitWin = hitWindowAt(mx, my);
                        if (hitWin) {
                            ownerPid = hitWin->ownerPid;
                            // Set focus to the clicked window
                            if (g_focus != hitWin->id) {
                                g_focus = hitWin->id;
                                auto it2 = std::find(g_z.begin(), g_z.end(), hitWin->id);
                                if (it2 != g_z.end()) {
                                    g_z.erase(it2);
                                    g_z.push_back(hitWin->id);
                                }
                            }
                        }
                    }
                    
                    // If right-click is on a window, forward the event to the application
                    if (hitWin) {
                        { std::lock_guard<std::mutex> lk(g_lock); gxos::gui::pointerbuttons::OnDown(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonRight); }
                        publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 2, "down", ownerPid, hitWin->id), ownerPid);
                        requestRepaint();
                        return 0;
                    }
                    
                    // Otherwise, handle desktop icon right-click or show desktop context menu
                    int hitIdx = HitTestDesktopIcon(mx, my); if (hitIdx >= 0) { SelectDesktopIcon(hitIdx, false); Logger::write(LogLevel::Info, std::string("Desktop item context requested: ") + desktopLayoutKey(g_items[hitIdx])); RightClickMenu::ShowForDesktopItem(mx, my, hitIdx); requestRepaint( ); return 0; }
                    // Desktop right-click context menu (no icon hit)
                    RightClickMenu::Show(mx, my);
                    requestRepaint( );
                    return 0;
                }
            } break;
            case WM_RBUTTONUP: {
                int mx = GET_X_LPARAM(l); int my = GET_Y_LPARAM(l);
                RECT cr; GetClientRect(h, &cr);
                const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                const DisplayViewport viewport = hostedViewportForWindow(h, desktop, cr.right - cr.left, cr.bottom - cr.top);
                mapHostedInputPointToVirtual(mx, my, desktop, viewport);
                { std::lock_guard<std::mutex> lk(g_lock); if (blockInputBehindModal(mx, my)) { requestRepaint( ); return 0; } }
                uint64_t ownerPid = 0; uint64_t targetWindow = 0; { std::lock_guard<std::mutex> lk(g_lock); WinInfo* hitWin = hitWindowAt(mx, my); if (hitWin) { ownerPid = hitWin->ownerPid; targetWindow = hitWin->id; } else { ownerPid = inputOwnerPid( ); targetWindow = g_modalWindow ? g_modalWindow : g_focus; } }
                Compositor::handleMouse(mx, my, false, true, &viewport);
                { std::lock_guard<std::mutex> lk(g_lock); gxos::gui::pointerbuttons::OnUp(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonRight); }
                publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 2, "up", ownerPid, targetWindow), ownerPid);
                requestRepaint( );
                return 0;
            } break;
            case WM_LBUTTONUP: {
                int mx = GET_X_LPARAM(l); int my = GET_Y_LPARAM(l);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                const bool titleInputDiagnostics = hostedInputDiagnosticsEnabled( );
                if (titleInputDiagnostics) {
                    hostedInputDiagnostic(std::string("WM_LBUTTONUP entry ") + hostedInputWindowContext(h) +
                        " x=" + std::to_string(mx) + " y=" + std::to_string(my) +
                        " state=" + Compositor::hostedTitleInputStateDiagnostic(mx, my));
                }
#endif
                if (Compositor::isDesktopFolderRenameActive()) {
                    requestRepaint();
                    return 0;
                }
                RECT cr; GetClientRect(h, &cr);
                const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                const DisplayViewport viewport = hostedViewportForWindow(h, desktop, cr.right - cr.left, cr.bottom - cr.top);
                mapHostedInputPointToVirtual(mx, my, desktop, viewport);
                updateHostedTaskbarPointerVisuals(h, mx, my, true, false,
                    desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                if (g_iconSelectionDragActive || g_iconSelectionDragPending) {
                    if (g_iconSelectionDragActive) {
                        RECT selectionRect = normalizedRect(g_iconSelectionStartX, g_iconSelectionStartY, mx, my);
                        SelectIconsInRectangle(selectionRect, g_iconSelectionAdditive);
                    }
                    g_iconSelectionDragActive = false;
                    g_iconSelectionDragPending = false;
                    ReleaseCapture( );
                    requestRepaint( );
                    break;
                }
                if (g_iconDragActive || g_iconDragPending) {
                    ReleaseCapture( );
                    if (g_iconDragActive) {
                        // Save icon positions to config
                        g_cfg.iconPositions.clear( ); for (const auto& di : g_items) { DesktopIconPos ip; ip.name = desktopLayoutKey(di); ip.x = di.ix; ip.y = di.iy; g_cfg.iconPositions.push_back(ip); } saveDesktopConfig( );
                    }
                    g_iconDragActive = false; g_iconDragPending = false; requestRepaint( ); break;
                }
                uint64_t ownerPid = 0; uint64_t targetWindow = 0; { std::lock_guard<std::mutex> lk(g_lock); ownerPid = inputOwnerPid( ); targetWindow = g_modalWindow ? g_modalWindow : g_focus; }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                if (titleInputDiagnostics) {
                    hostedInputDiagnostic(std::string("WM_LBUTTONUP before compositor handleMouse ") + hostedInputWindowContext(h));
                }
#endif
                const bool captureAfterUp = Compositor::handleMouse(mx, my, false, true, &viewport);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                if (titleInputDiagnostics) {
                    hostedInputDiagnostic(std::string("WM_LBUTTONUP after compositor handleMouse captureRequested=") +
                        (captureAfterUp ? "1 " : "0 ") + hostedInputWindowContext(h) +
                        " state=" + Compositor::hostedTitleInputStateDiagnostic(mx, my));
                }
#else
                (void)captureAfterUp;
#endif
                { std::lock_guard<std::mutex> lk(g_lock); gxos::gui::pointerbuttons::OnUp(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonLeft); }
                publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 1, "up", ownerPid, targetWindow), ownerPid);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                if (GetCapture( ) == h) {
                    if (titleInputDiagnostics) hostedInputDiagnostic(std::string("WM_LBUTTONUP before ReleaseCapture ") + hostedInputWindowContext(h));
                    ReleaseCapture( );
                }
                if (titleInputDiagnostics) {
                    hostedInputDiagnostic(std::string("WM_LBUTTONUP return ") + hostedInputWindowContext(h));
                }
#endif
            } break;
            case WM_MOUSEMOVE: {
                int mx = GET_X_LPARAM(l); int my = GET_Y_LPARAM(l);
                if (Compositor::isDesktopFolderRenameActive()) {
                    requestRepaint();
                    return 0;
                }
                RECT cr; GetClientRect(h, &cr);
                const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                const DisplayViewport viewport = hostedViewportForWindow(h, desktop, cr.right - cr.left, cr.bottom - cr.top);
                mapHostedInputPointToVirtual(mx, my, desktop, viewport);
                g_taskbarPointerX = mx;
                g_taskbarPointerY = my;
                g_taskbarPointerKnown = true;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                TRACKMOUSEEVENT trackMouse{sizeof(TRACKMOUSEEVENT), TME_LEAVE, h, 0};
                TrackMouseEvent(&trackMouse);
#endif
                if (updateHostedTaskbarAutoHide(mx, my, desktop, viewport)) requestRepaint();
                updateHostedTaskbarPointerVisuals(h, mx, my, true, (w & MK_LBUTTON) != 0,
                    desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                { std::lock_guard<std::mutex> lk(g_lock); if (blockInputBehindModal(mx, my)) { requestRepaint( ); return 0; } }
                if (RightClickMenu::IsVisible()) {
                    if (RightClickMenu::ContainsPoint(mx, my) || RightClickMenu::IsStartMenuAppMenuVisible()) {
                        requestRepaint();
                        return 0;
                    }
                }
                bool pointerOverTaskbarPreview = false;
                const bool taskbarPreviewChanged = updateHostedTaskbarPreviewHover(
                    mx, my, desktop, viewport, cr.right - cr.left, cr.bottom - cr.top,
                    g_startMenuVisible || g_taskbarMenuVisible, pointerOverTaskbarPreview);
                if (taskbarPreviewChanged) requestRepaint();
                if (pointerOverTaskbarPreview) return 0;
                if (g_iconSelectionDragPending || g_iconSelectionDragActive) {
                    g_iconSelectionCurrentX = mx;
                    g_iconSelectionCurrentY = my;
                    if (!g_iconSelectionDragActive) {
                        if (std::abs(mx - g_iconSelectionStartX) >= 4 || std::abs(my - g_iconSelectionStartY) >= 4) {
                            g_iconSelectionDragActive = true;
                        }
                    }
                    if (g_iconSelectionDragActive) {
                        RECT selectionRect = normalizedRect(g_iconSelectionStartX, g_iconSelectionStartY, mx, my);
                        SelectIconsInRectangle(selectionRect, g_iconSelectionAdditive);
                    }
                    requestRepaint( );
                    break;
                }
                if (g_iconDragPending && !g_iconDragActive) { if (std::abs(mx - g_iconDragStartX) >= 4 || std::abs(my - g_iconDragStartY) >= 4) { g_iconDragActive = true; } }
                if (g_iconDragActive && g_iconDragIndex >= 0 && g_iconDragIndex < (int)g_items.size( )) { int nx = mx - g_iconDragOffX; int ny = my - g_iconDragOffY; clampDesktopIconPosition(nx, ny); g_items[g_iconDragIndex].ix = nx; g_items[g_iconDragIndex].iy = ny; requestRepaint( ); break; }
                if (g_iconDragPending) { break; } // Skip handleMouse while drag is pending
                uint64_t ownerPid = 0; uint64_t targetWindow = 0; { std::lock_guard<std::mutex> lk(g_lock); WinInfo* hitWin = hitWindowAt(mx, my); if (hitWin) { ownerPid = hitWin->ownerPid; targetWindow = hitWin->id; } else { ownerPid = inputOwnerPid( ); targetWindow = g_modalWindow ? g_modalWindow : g_focus; } }
                Compositor::handleMouse(mx, my, false, false, &viewport);
                // MC3 fix: expose held buttons on move. wParam carries the
                // Win32 button state (MK_LBUTTON/MK_RBUTTON/MK_MBUTTON); it
                // is the source of truth for hosted drags and resyncs the
                // tracked mask so a missed down/up cannot stick forever.
                {
                    const bool leftHeld = (w & MK_LBUTTON) != 0;
                    const bool rightHeld = (w & MK_RBUTTON) != 0;
                    const bool middleHeld = (w & MK_MBUTTON) != 0;
                    int buttons[3];
                    int count = 0;
                    {
                        std::lock_guard<std::mutex> lk(g_lock);
                        g_pointerHeldMask = 0;
                        if (leftHeld) g_pointerHeldMask |= gxos::gui::pointerbuttons::kHeldLeft;
                        if (rightHeld) g_pointerHeldMask |= gxos::gui::pointerbuttons::kHeldRight;
                        if (middleHeld) g_pointerHeldMask |= gxos::gui::pointerbuttons::kHeldMiddle;
                        count = gxos::gui::pointerbuttons::MoveButtonsForMask(g_pointerHeldMask, buttons, 3);
                    }
                    for (int i = 0; i < count; ++i) {
                        publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, buttons[i], "move", ownerPid, targetWindow), ownerPid);
                    }
                }
            } break;
            case WM_MOUSEWHEEL: {
                int mx = GET_X_LPARAM(l);
                int my = GET_Y_LPARAM(l);
                if (Compositor::isDesktopFolderRenameActive()) {
                    requestRepaint();
                    return 0;
                }
                short wheelDelta = GET_WHEEL_DELTA_WPARAM(w);
                if (wheelDelta == 0) return 0;
                RECT cr; GetClientRect(h, &cr);
                const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                const DisplayViewport viewport = hostedViewportForWindow(h, desktop, cr.right - cr.left, cr.bottom - cr.top);
                mapHostedInputPointToVirtual(mx, my, desktop, viewport);
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    if (blockInputBehindModal(mx, my)) {
                        requestRepaint( );
                        return 0;
                    }
                }

                int wheelSteps = wheelDelta / WHEEL_DELTA;
                if (wheelSteps == 0) wheelSteps = wheelDelta > 0 ? 1 : -1;

                uint64_t ownerPid = 0;
                uint64_t targetWindow = 0;
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    WinInfo* hitWin = hitWindowAt(mx, my);
                    if (hitWin) {
                        ownerPid = hitWin->ownerPid;
                        targetWindow = hitWin->id;
                    } else {
                        ownerPid = inputOwnerPid( );
                        targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                    }
                }

                if (targetWindow != 0) {
                    Compositor::handleMouse(mx, my, false, false, &viewport);
                    publishOut(MsgType::MT_InputMouse,
                        Compositor::packMousePayloadForTarget(mx, my, 0, std::string("wheel:") + std::to_string(wheelSteps), ownerPid, targetWindow),
                        ownerPid);
                }
                return 0;
            }
            case WM_CHAR: {
                if (Compositor::isDesktopFolderRenameActive()) {
                    Compositor::handleDesktopFolderRenameChar(static_cast<char32_t>(w));
                    requestRepaint();
                    return 0;
                }
                break;
            }
            case WM_MOUSELEAVE:
                g_taskbarPointerKnown = false;
                {
                    RECT cr{};
                    GetClientRect(h, &cr);
                    const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                    const DisplayViewport viewport = hostedViewportForWindow(
                        h, desktop, cr.right - cr.left, cr.bottom - cr.top);
                    if (updateHostedTaskbarAutoHide(
                            g_taskbarPointerX, g_taskbarPointerY, desktop, viewport)) requestRepaint();
                    // Pointer left the window: clear hover/pressed feedback. A
                    // running spin still finishes upright on its own timer.
                    updateHostedTaskbarPointerVisuals(h, g_taskbarPointerX, g_taskbarPointerY, false, false,
                        desktop, viewport, cr.right - cr.left, cr.bottom - cr.top);
                }
                return 0;
            case WM_KEYDOWN: case WM_SYSKEYDOWN: {
                int key = (int)w;
                uint64_t traceOwnerPid = 0;
                uint64_t traceTargetWindow = 0;
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    traceOwnerPid = inputOwnerPid( );
                    traceTargetWindow = g_modalWindow ? g_modalWindow : g_focus;
                }
                hostedInputKeyDiagnostic("wm=" + std::to_string(msg) +
                    " action=down key=" + std::to_string(key) +
                    " ownerPid=" + std::to_string(traceOwnerPid) +
                    " targetWindow=" + std::to_string(traceTargetWindow) +
                    " " + hostedInputWindowContext(h));
                if (Compositor::isDesktopFolderRenameActive()) {
                    Compositor::handleDesktopFolderRenameKeyDown(static_cast<uint32_t>(key));
                    requestRepaint();
                    return 0;
                }
                // Taskbar menu keyboard handling
                if (g_taskbarMenuVisible) {
                    if (key == VK_ESCAPE) { g_taskbarMenuVisible = false; requestRepaint( ); return 0; }
                    const int tmItemCount = 4;
                    if (key == VK_UP) { if (g_taskbarMenuSel > 0) g_taskbarMenuSel--; else g_taskbarMenuSel = tmItemCount - 1; requestRepaint( ); return 0; }
                    if (key == VK_DOWN) { if (g_taskbarMenuSel < tmItemCount - 1) g_taskbarMenuSel++; else g_taskbarMenuSel = 0; requestRepaint( ); return 0; }
                    if (key == VK_RETURN && g_taskbarMenuSel >= 0) {
                        int sel = g_taskbarMenuSel; g_taskbarMenuVisible = false;
                        if (sel == 0) launchAction("TaskManager");
                        else if (sel == 1) publishOut(MsgType::MT_WidgetEvt, "REBOOT");
                        else if (sel == 2) publishOut(MsgType::MT_WidgetEvt, "LOGOFF");
                        else if (sel == 3) {
                            RECT client{};
                            GetClientRect(g_hwnd, &client);
                            const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                            const DisplayViewport viewport = hostedViewportForWindow(
                                g_hwnd, desktop, client.right - client.left, client.bottom - client.top);
                            openHostedTaskbarSettingsMenu(g_taskbarMenuRect.left, g_taskbarMenuRect.top, viewport);
                        }
                        requestRepaint( ); return 0;
                    }
                }
                if (key == VK_ESCAPE && (!g_taskbarPreviewAppId.empty() || g_taskbarPreviewWindowId != 0)) {
                    g_taskbarPreviewAppId.clear();
                    g_taskbarPreviewWindowId = 0;
                    requestRepaint();
                    return 0;
                }
                // start-menu navigation handled here
                if (g_startMenuVisible) {
                    int maxItems = g_startMenuAllProgs ? (int)g_startMenuAllProgsSorted.size( ) : (int)g_startMenuPinnedRecent.size( );
                    if (key == VK_UP) {
                        if (g_startMenuSel > 0) g_startMenuSel--;
                        if (g_startMenuSel < g_startMenuScroll) g_startMenuScroll = g_startMenuSel;
                        requestRepaint( );
                        return 0;
                    }
                    if (key == VK_DOWN) {
                        if (maxItems > 0 && g_startMenuSel < maxItems - 1) g_startMenuSel++;
                        const int maxRows = 14;
                        if (g_startMenuSel >= g_startMenuScroll + maxRows) g_startMenuScroll = g_startMenuSel - maxRows + 1;
                        requestRepaint( );
                        return 0;
                    }
                    if (key == VK_RETURN) {
                        if (g_startMenuSel >= 0 && g_startMenuSel < maxItems) {
                            std::string action = g_startMenuAllProgs
                                ? startMenuActionAt(g_startMenuAllProgsSorted, g_startMenuAllProgsTargetIds, g_startMenuSel)
                                : startMenuActionAt(g_startMenuPinnedRecent, g_startMenuPinnedRecentTargetIds, g_startMenuSel);
                            logStartMenuLaunchTargetShadowDiagnostic(action);
                            // Keyboard activation follows the same canonical-ID path as a
                            // mouse activation; ambiguous labels remain non-launchable.
                            launchAction(action);
                            g_startMenuVisible = false;
                            requestRepaint( );
                        }
                        return 0;
                    }
                    if (key == VK_ESCAPE) {
                        g_startMenuVisible = false;
                        requestRepaint( );
                        return 0;
                    }
                    if (key == VK_TAB) {
                        // Toggle between Recent and All Programs
                        g_startMenuAllProgs = !g_startMenuAllProgs;
                        g_startMenuSel = 0;
                        g_startMenuScroll = 0;
                        requestRepaint( );
                        return 0;
                    }
                }

                bool appModelDemoFocused = false;
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    auto it = g_windows.find(g_focus);
                    appModelDemoFocused = it != g_windows.end() && it->second.title == "App Model Demo";
                }
                if (appModelDemoFocused && handleAppModelDemoKey(key)) {
                    requestRepaint();
                    return 0;
                }

                if (key == VK_F2 && g_focus == 0 && !g_startMenuVisible && !g_taskbarMenuVisible) {
                    int selectedIndex = -1;
                    if (g_selectedDesktopIconIndices.size() == 1) {
                        selectedIndex = *g_selectedDesktopIconIndices.begin();
                    }
                    if (selectedIndex >= 0 && selectedIndex < (int)g_items.size() && desktopFolderRenameable(g_items[selectedIndex])) {
                        Compositor::beginDesktopFolderRename(selectedIndex);
                        return 0;
                    }
                }

                uint64_t ownerPid = 0; { std::lock_guard<std::mutex> lk(g_lock); ownerPid = inputOwnerPid( ); }
                int modifiers = 0;
                if (IsCtrlDown( )) modifiers |= 2;
                if (IsShiftDown( )) modifiers |= 1;
                if ((GetKeyState(VK_MENU) & 0x8000) != 0) modifiers |= 4;
                publishOut(MsgType::MT_InputKey, std::to_string(key) + "|down|" + std::to_string(modifiers), ownerPid);
                hostedInputKeyDiagnostic("routed action=down key=" + std::to_string(key) +
                    " modifiers=" + std::to_string(modifiers) +
                    " ownerPid=" + std::to_string(ownerPid));
            } break;
            case WM_KEYUP: case WM_SYSKEYUP: {
                int key = (int)w;
                uint64_t ownerPid = 0;
                { std::lock_guard<std::mutex> lk(g_lock); ownerPid = inputOwnerPid( ); }
                hostedInputKeyDiagnostic("wm=" + std::to_string(msg) +
                    " action=up key=" + std::to_string(key) +
                    " ownerPid=" + std::to_string(ownerPid) +
                    " " + hostedInputWindowContext(h));
                int modifiers = 0;
                if (IsCtrlDown( )) modifiers |= 2;
                if (IsShiftDown( )) modifiers |= 1;
                if ((GetKeyState(VK_MENU) & 0x8000) != 0) modifiers |= 4;
                publishOut(MsgType::MT_InputKey, std::to_string(key) + "|up|" + std::to_string(modifiers), ownerPid);
                hostedInputKeyDiagnostic("routed action=up key=" + std::to_string(key) +
                    " modifiers=" + std::to_string(modifiers) +
                    " ownerPid=" + std::to_string(ownerPid));
            } break;
            }
            return DefWindowProcA(h, msg, w, l);
        }
#endif

        void Compositor::sendFocusChange(uint64_t previousWindow, uint64_t nextWindow) {
            if (previousWindow == nextWindow) return;
            uint64_t previousOwnerPid = 0;
            uint64_t nextOwnerPid = 0;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                auto previous = g_windows.find(previousWindow);
                if (previous != g_windows.end()) previousOwnerPid = previous->second.ownerPid;
                auto next = g_windows.find(nextWindow);
                if (next != g_windows.end()) nextOwnerPid = next->second.ownerPid;
                // Focus loss must not leave a stuck drag button behind.
                gxos::gui::pointerbuttons::Clear(g_pointerHeldMask);
            }
            if (previousWindow != 0 && previousOwnerPid != 0) {
                publishOut(MsgType::MT_ClearFocus, std::to_string(previousWindow), previousOwnerPid);
            }
            if (nextWindow != 0 && nextOwnerPid != 0) {
                publishOut(MsgType::MT_SetFocus, std::to_string(nextWindow), nextOwnerPid);
            }
        }

        static int usableWidth(const WorkRect& work) { return std::max(1, work.right - work.left); }
        static int usableHeight(const WorkRect& work) { return std::max(1, work.bottom - work.top); }

        static void clampNormalBounds(WinInfo& window, const WorkRect& work) {
            NormalWindowBounds bounds{window.x, window.y, window.w, window.h};
            ClampNormalWindowBounds(bounds, WindowWorkArea{work.left, work.top, work.right, work.bottom});
            window.x = bounds.x;
            window.y = bounds.y;
            window.w = bounds.w;
            window.h = bounds.h;
        }

        static void rememberNormalBounds(WinInfo& window) {
            window.normalX = window.x;
            window.normalY = window.y;
            window.normalW = window.w;
            window.normalH = window.h;
            window.hasNormalBounds = true;
            window.prevX = window.x;
            window.prevY = window.y;
            window.prevW = window.w;
            window.prevH = window.h;
            window.animState.normX = window.x;
            window.animState.normY = window.y;
            window.animState.normW = window.w;
            window.animState.normH = window.h;
        }

        static void maximizeWindow(WinInfo& window, const WorkRect& work) {
            if (window.maximized || !window.resizable) return;
            rememberNormalBounds(window);
            window.x = work.left;
            window.y = work.top;
            window.w = usableWidth(work);
            window.h = usableHeight(work);
            window.maximized = true;
            window.snapState = 0;
            window.dirty = true;
        }

        static void restoreWindow(WinInfo& window, const WorkRect& work, int titleBarHeight) {
            if (!window.maximized) return;
            if (window.hasNormalBounds) {
                window.x = window.normalX;
                window.y = window.normalY;
                window.w = window.normalW;
                window.h = window.normalH;
            } else {
                window.x = window.prevX;
                window.y = window.prevY;
                window.w = window.prevW;
                window.h = window.prevH;
            }
            clampNormalBounds(window, work);
            rememberNormalBounds(window);
            window.maximized = false;
            window.snapState = 0;
            window.dirty = true;
        }

        static void toggleMaximizeWindow(WinInfo& window, const WorkRect& work, int titleBarHeight) {
            if (!window.resizable || window.minimized || window.tombstoned) return;
            if (window.maximized) restoreWindow(window, work, titleBarHeight);
            else maximizeWindow(window, work);
        }

        static void persistNormalBounds(const WinInfo& window);

        bool Compositor::dispatchTaskbarWindowAction(TaskbarWindowAction action, uint64_t windowId) {
            if (windowId == 0) return false;
            uint64_t previousFocus = 0;
            uint64_t nextFocus = 0;
            uint64_t ownerPid = 0;
            std::string activityAppId;
            bool boundsChanged = false;
            bool foundWindow = false;
            const DesktopTheme& theme = GetCurrentDesktopTheme();
            const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
            const DisplayViewport viewport{};
            {
                std::lock_guard<std::mutex> lk(g_lock);
                auto found = g_windows.find(windowId);
                if (found == g_windows.end()) return false;
                WinInfo& window = found->second;
                if (g_modalWindow != 0 && windowId != g_modalWindow && action != TaskbarWindowAction::Close) return false;
                foundWindow = true;
                previousFocus = g_focus;
                ownerPid = window.ownerPid;
                activityAppId = window.appId;
                if (action == TaskbarWindowAction::Activate) {
                    window.minimized = false;
                    window.tombstoned = false;
                    window.visible = true;
                    const auto z = std::find(g_z.begin(), g_z.end(), windowId);
                    if (z != g_z.end()) g_z.erase(z);
                    g_z.push_back(windowId);
                    g_focus = windowId;
                } else if (action == TaskbarWindowAction::Minimize) {
                    window.minimized = true;
                    window.tombstoned = false;
                    if (g_modalWindow == windowId) g_modalWindow = 0;
                    if (g_focus == windowId) {
                        g_focus = 0;
                        for (auto it = g_z.rbegin(); it != g_z.rend(); ++it) {
                            auto candidate = g_windows.find(*it);
                            if (candidate != g_windows.end() && candidate->first != windowId &&
                                !candidate->second.minimized && !candidate->second.tombstoned) {
                                g_focus = candidate->first;
                                break;
                            }
                        }
                    }
                } else if (action == TaskbarWindowAction::ToggleMaximize) {
                    window.minimized = false;
                    window.tombstoned = false;
                    window.visible = true;
                    const auto z = std::find(g_z.begin(), g_z.end(), windowId);
                    if (z != g_z.end()) g_z.erase(z);
                    g_z.push_back(windowId);
                    g_focus = windowId;
                    const DisplayRect windowRect{window.x, window.y, window.x + window.w, window.y + window.h};
                    const DisplayRect displayWork = monitorWorkAreaForWindow(desktop, viewport, windowRect);
                    const WorkRect work{displayWork.left, displayWork.top, displayWork.right, displayWork.bottom};
                    toggleMaximizeWindow(window, work, theme.titleBarHeight);
                } else if (action == TaskbarWindowAction::Close) {
                    persistNormalBounds(window);
                    boundsChanged = window.resizable && !window.modal;
                    g_windows.erase(found);
                    g_pendingFrameSync.erase(windowId);
                    const auto z = std::find(g_z.begin(), g_z.end(), windowId);
                    if (z != g_z.end()) g_z.erase(z);
                    if (g_modalWindow == windowId) g_modalWindow = 0;
                    if (g_focus == windowId) {
                        g_focus = 0;
                        for (auto it = g_z.rbegin(); it != g_z.rend(); ++it) {
                            auto candidate = g_windows.find(*it);
                            if (candidate != g_windows.end() && !candidate->second.minimized && !candidate->second.tombstoned) {
                                g_focus = candidate->first;
                                break;
                            }
                        }
                    }
                    gxos::gui::pointerbuttons::Clear(g_pointerHeldMask);
                }
                nextFocus = g_focus;
            }
            if (!foundWindow) return false;
            {
                std::lock_guard<std::mutex> activityLock(g_taskbarActivityLock);
                if (action == TaskbarWindowAction::Activate)
                    g_taskbarActivityStore.acknowledgeWindow(activityAppId.empty() ? nullptr : activityAppId.c_str(), windowId);
                else if (action == TaskbarWindowAction::Close) {
                    g_taskbarActivityStore.removeWindow(windowId);
                }
            }
            if (action == TaskbarWindowAction::Close) invalidateHostedTaskbarThumbnail(windowId);
            if (boundsChanged) saveDesktopConfig();
            sendFocusChange(previousFocus, nextFocus);
            if (action == TaskbarWindowAction::Close && ownerPid != 0) {
                publishOut(MsgType::MT_Close, std::to_string(windowId), ownerPid);
            }
            invalidate(windowId);
            if (action == TaskbarWindowAction::Close) invalidate(0);
            return true;
        }

        bool Compositor::dispatchTaskbarCloseAll(const std::string& canonicalAppId) {
            if (canonicalAppId.empty()) return false;
            std::vector<uint64_t> windows;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                for (uint64_t id : g_z) {
                    const auto found = g_windows.find(id);
                    if (found != g_windows.end() && found->second.appId == canonicalAppId) windows.push_back(id);
                }
            }
            bool closed = false;
            for (uint64_t id : windows) closed = dispatchTaskbarWindowAction(TaskbarWindowAction::Close, id) || closed;
            return closed;
        }

        static bool titleBarControlAt(const WinInfo& window, int mx, int my, const DesktopTheme& theme) {
            return IsTitleBarControlAt(window.x, window.y, window.w, window.resizable,
                theme.titleBarHeight, theme.controlPadding, theme.titleButtonGap, mx, my);
        }

        static std::string windowPersistenceKey(uint64_t pid) {
            std::string processName;
            std::string appId;
            if (!ProcessTable::getIdentity(pid, processName, appId)) return std::string();
            if (!appId.empty()) return "app:" + appId;
            if (!processName.empty()) return "process:" + processName;
            return std::string();
        }

        static void persistNormalBounds(const WinInfo& window) {
            if (window.persistenceKey.empty() || !window.resizable || window.modal || !window.hasNormalBounds) return;
            const NormalWindowBounds bounds{window.normalX, window.normalY, window.normalW, window.normalH};
            std::string error;
            if (!WindowBoundsStore::Save(window.persistenceKey, bounds, error)) {
                Logger::write(LogLevel::Warn, "Window bounds persistence failed: " + error);
            }
        }

        void Compositor::sendFocus(uint64_t winId) { sendFocusChange(0, winId); }
        void Compositor::loadWallpaper(const std::string& idOrPath) {
            const BackgroundEntry* entry = resolveConfiguredBackground(idOrPath);
            if (!entry) {
                Logger::write(LogLevel::Warn, std::string("Compositor background fallback: invalid id/path '") + idOrPath + "'");
                entry = &WallpaperRegistry::DefaultBackground();
            }

            Logger::write(LogLevel::Info, std::string("Compositor background select id=") + entry->id +
                " kind=" + WallpaperRegistry::KindName(entry->kind) +
                " scale=" + WallpaperRegistry::NormalizeScaleModeOrDefault(g_backgroundScaleMode));

            if (entry->kind == BackgroundKind::Gradient) {
                g_wallpaperId = entry->id;
                g_wallpaperPath.clear();
                g_wallpaperImage.reset();
                g_gradientTopColor = entry->topColor;
                g_gradientBottomColor = entry->bottomColor;
                g_gradientAccentColor = entry->accentColor;
                Logger::write(LogLevel::Info, std::string("Compositor gradient select id=") + g_wallpaperId);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                if (g_wallpaperBmp) { DeleteObject(g_wallpaperBmp); g_wallpaperBmp = nullptr; }
                g_wallpaperW = 0;
                g_wallpaperH = 0;
#endif
                return;
            }

            if (entry->kind == BackgroundKind::SolidColor) {
                g_wallpaperId = entry->id;
                g_wallpaperPath.clear();
                g_wallpaperImage.reset();
                g_gradientTopColor = entry->solidColor;
                g_gradientBottomColor = entry->solidColor;
                g_gradientAccentColor = entry->accentColor;
                Logger::write(LogLevel::Info, std::string("Compositor solid background select id=") + g_wallpaperId);
                return;
            }

            g_wallpaperId = entry->id;
            g_wallpaperPath = entry->fullImagePath;
            g_gradientTopColor = entry->topColor;
            g_gradientBottomColor = entry->bottomColor;
            g_gradientAccentColor = entry->accentColor;
            const bool wasUserImported = entry->owner == BackgroundOwner::UserImported;
            Logger::write(LogLevel::Info, std::string("Compositor wallpaper select id=") + g_wallpaperId + " full=" + g_wallpaperPath + " thumb=" + entry->thumbnailPath);
            g_wallpaperImage = ImageAdapter::LoadFromFile(g_wallpaperPath).image;
            if (!g_wallpaperImage) {
                Logger::write(LogLevel::Warn, std::string("Compositor wallpaper decode failed, trying default: ") + g_wallpaperPath);
                const BackgroundEntry& fallback = WallpaperRegistry::DefaultBackground();
                if (entry->id != fallback.id && fallback.kind == BackgroundKind::Image) {
                    Logger::write(LogLevel::Warn, std::string("Compositor wallpaper retrying default id=") + fallback.id + " full=" + fallback.fullImagePath);
                    g_wallpaperId = fallback.id;
                    g_wallpaperPath = fallback.fullImagePath;
                    g_gradientTopColor = fallback.topColor;
                    g_gradientBottomColor = fallback.bottomColor;
                    g_gradientAccentColor = fallback.accentColor;
                    g_wallpaperImage = ImageAdapter::LoadFromFile(g_wallpaperPath).image;
                    if (g_wallpaperImage) {
                        Logger::write(LogLevel::Info, std::string("Compositor wallpaper default decode succeeded id=") + g_wallpaperId + " full=" + g_wallpaperPath);
                    }
                }
                if (!g_wallpaperImage) {
                    Logger::write(LogLevel::Warn, std::string("Compositor wallpaper default failed, using gradient fallback for id=") + g_wallpaperId);
                }
            } else {
                Logger::write(LogLevel::Info, std::string("Compositor wallpaper decode succeeded id=") + g_wallpaperId + " full=" + g_wallpaperPath);
            }
            if (wasUserImported && g_wallpaperId != entry->id) {
                Logger::write(LogLevel::Warn, std::string("[UserBackground] marker=active-fallback missing-id=") + entry->id + " fallback-id=" + g_wallpaperId);
                g_cfg.wallpaperId = g_wallpaperId;
                g_cfg.wallpaperPath = g_wallpaperImage ? g_wallpaperPath : std::string();
                saveDesktopConfig();
            }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (g_wallpaperBmp) { DeleteObject(g_wallpaperBmp); g_wallpaperBmp = nullptr; }
            g_wallpaperW = 0;
            g_wallpaperH = 0;
#endif
        }

        void Compositor::freeWallpaper() {
            g_wallpaperImage.reset();
            g_wallpaperPath.clear();
            g_wallpaperId.clear();
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (g_wallpaperBmp) { DeleteObject(g_wallpaperBmp); g_wallpaperBmp = nullptr; }
            g_wallpaperW = 0;
            g_wallpaperH = 0;
#endif
        }

        void Compositor::invalidate(uint64_t winId) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint( );
#else
            g_needsRedraw = true;
            Logger::write(LogLevel::Info, std::string("invalidate called for window ") + std::to_string(winId) + ", g_needsRedraw=true");
#endif
        }
        void Compositor::emitWidgetEvt(uint64_t winId, uint64_t ownerPid, int wid, const std::string& evt, const std::string& value) {
            publishOut(MsgType::MT_WidgetEvt, std::to_string(winId) + "|" + std::to_string(wid) + "|" + evt + "|" + value, ownerPid);
        }

        std::string Compositor::hostedTitleInputStateDiagnostic(int mx, int my) {
            std::lock_guard<std::mutex> lk(g_lock);
            WinInfo* target = nullptr;
            std::string pressedControl = "none";
            for (int idx = static_cast<int>(g_z.size( )) - 1; idx >= 0; --idx) {
                auto it = g_windows.find(g_z[idx]);
                if (it == g_windows.end( )) continue;
                WinInfo& candidate = it->second;
                if (candidate.titleBtnClosePressed || candidate.titleBtnTombPressed ||
                    candidate.titleBtnMaxPressed || candidate.titleBtnMinPressed) {
                    target = &candidate;
                    if (candidate.titleBtnClosePressed) pressedControl = "close";
                    else if (candidate.titleBtnTombPressed) pressedControl = "tomb";
                    else if (candidate.titleBtnMaxPressed) pressedControl = "max";
                    else if (candidate.titleBtnMinPressed) pressedControl = "min";
                    break;
                }
            }
            if (!target) target = hitWindowAt(mx, my);

            bool overPressedControl = false;
            if (target && pressedControl != "none") {
                const DesktopTheme& theme = GetCurrentDesktopTheme( );
                const int titleBarH = theme.titleBarHeight;
                const int btnSize = std::max(12, titleBarH - theme.controlPadding * 2);
                const int btnGap = theme.titleButtonGap;
                const int btnY = target->y + theme.controlPadding;
                const int closeLeft = target->x + target->w - theme.controlPadding - btnSize;
                const int tombLeft = closeLeft - btnGap - btnSize;
                const int maxLeft = tombLeft - btnGap - btnSize;
                const int minLeft = maxLeft - btnGap - btnSize;
                const bool overClose = mx >= closeLeft && mx < closeLeft + btnSize && my >= btnY && my < btnY + btnSize;
                const bool overTomb = mx >= tombLeft && mx < tombLeft + btnSize && my >= btnY && my < btnY + btnSize;
                const bool overMax = target->resizable && mx >= maxLeft && mx < maxLeft + btnSize && my >= btnY && my < btnY + btnSize;
                const bool overMin = mx >= minLeft && mx < minLeft + btnSize && my >= btnY && my < btnY + btnSize;
                overPressedControl = pressedControl == "close" ? overClose :
                    (pressedControl == "tomb" ? overTomb :
                    (pressedControl == "max" ? overMax : overMin));
            }

            std::ostringstream oss;
            oss << "targetWindow=" << (target ? std::to_string(target->id) : "0")
                << " pressedClose=" << (target && target->titleBtnClosePressed ? "1" : "0")
                << " pressedTomb=" << (target && target->titleBtnTombPressed ? "1" : "0")
                << " pressedMax=" << (target && target->titleBtnMaxPressed ? "1" : "0")
                << " pressedMin=" << (target && target->titleBtnMinPressed ? "1" : "0")
                << " pressedControl=" << pressedControl
                << " releaseOverPressedControl=" << (pressedControl == "none" ? "n/a" : (overPressedControl ? "1" : "0"))
                << " action=" << (pressedControl == "none" ? "none" : (overPressedControl ? "activate" : "cancel"));
            return oss.str( );
        }

        bool Compositor::handleMouse(int mx, int my, bool down, bool up, const DisplayViewport* viewportOverride) {
            std::lock_guard<std::mutex> lk(g_lock);
            const DesktopTheme& theme = GetCurrentDesktopTheme();
            const int titleBarH = theme.titleBarHeight;
            const int gripSize = 12;
            const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
            const DisplayViewport viewport = viewportOverride
                ? *viewportOverride
                : hostedViewportForDesktop(desktop, hostedSurfaceWidth(), hostedSurfaceHeight());
            desktop.clampPointToBounds(mx, my);
            g_virtualMouseX = mx;
            g_virtualMouseY = my;
            const bool virtualExtendMode = desktop.mode == DisplayModeKind::Extend && desktop.activeMonitorCount() > 1;
            const DisplayRect desktopBoundsRect{ desktop.left, desktop.top, desktop.right, desktop.bottom };
            bool captureRequested = false;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (down || up) {
                hostedInputDiagnostic(std::string("handleMouse entry action=") + (down ? "down" : "up") +
                    " x=" + std::to_string(mx) + " y=" + std::to_string(my));
            }
#endif
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            RECT cr{ desktop.left, desktop.top, virtualExtendMode ? desktop.right : viewport.width, virtualExtendMode ? desktop.bottom : viewport.height };
            if (g_hwnd) GetClientRect(g_hwnd, &cr);
            if (virtualExtendMode) {
                cr.left = desktop.left;
                cr.top = desktop.top;
                cr.right = desktop.right;
                cr.bottom = desktop.bottom;
            } else {
                cr.left = viewport.originX;
                cr.top = viewport.originY;
                cr.right = viewport.originX + viewport.width;
                cr.bottom = viewport.originY + viewport.height;
            }
#else
            // On bare-metal, use video backend dimensions
            struct { int left; int top; int right; int bottom; } cr{ virtualExtendMode ? desktop.left : viewport.originX, virtualExtendMode ? desktop.top : viewport.originY, virtualExtendMode ? desktop.right : (viewport.originX + viewport.width), virtualExtendMode ? desktop.bottom : (viewport.originY + viewport.height) };
            if (g_videoBackend) {
                cr.right = cr.left + g_videoBackend->getWidth();
                cr.bottom = cr.top + g_videoBackend->getHeight();
            }
#endif
            const WorkRect moveClamp = virtualExtendMode
                ? displayRectToWorkRect(desktopBoundsRect)
                : desktopWorkAreaForBounds(viewport.width, viewport.height);
            const WorkRect work = moveClamp;
            // On mouse down, record start position and check if we're in a title bar (pending drag)
            if (down) {
                g_dragStartX = mx; g_dragStartY = my; g_dragPending = false; g_dragPendingWin = 0;
                for (int idx = (int)g_z.size( ) - 1; idx >= 0; --idx) { WinInfo& w = g_windows[g_z[idx]]; if (w.minimized || w.maximized || w.tombstoned) continue; if (mx >= w.x && mx < w.x + w.w && my >= w.y && my < w.y + titleBarH) { g_dragPending = true; g_dragPendingWin = w.id; g_dragOffX = mx - w.x; g_dragOffY = my - w.y; break; } }
            }
            // On mouse move with pending drag, check if we moved enough to initiate actual drag
            if (!down && !up && g_dragPending && !g_dragActive) { if (std::abs(mx - g_dragStartX) >= 4 || std::abs(my - g_dragStartY) >= 4) { auto it = g_windows.find(g_dragPendingWin); if (it != g_windows.end( )) { WinInfo& w = it->second; if (!w.minimized && !w.maximized && !w.tombstoned) { g_dragActive = true; g_dragWin = g_dragPendingWin; g_titleBarDoubleClick.reset(); g_dragPending = false; if (hostedSyntheticDualWindowOutputEnabled()) { hostedDualWindowTrace(std::string("drag active viewport=") + viewport.summary() + " win=" + std::to_string(w.id) + " start=" + std::to_string(g_dragStartX) + "," + std::to_string(g_dragStartY) + " current=" + std::to_string(mx) + "," + std::to_string(my)); } } } } }
            // On mouse up, clear pending drag state
            if (up) { g_dragPending = false; g_dragPendingWin = 0; }
            // find topmost window under cursor
            WinInfo* topW = nullptr; for (int idx = (int)g_z.size( ) - 1; idx >= 0; --idx) { auto it = g_windows.find(g_z[idx]); if (it == g_windows.end( )) continue; WinInfo& w = it->second; if (w.minimized || w.tombstoned) continue; if (mx >= w.x && mx < w.x + w.w && my >= w.y && my < w.y + w.h) { topW = &w; break; } }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (down || up) {
                hostedInputDiagnostic(std::string("handleMouse hit=") + (topW ? std::to_string(topW->id) : "none"));
            }
#endif
            // A captured title-bar release may be outside the window that was
            // pressed. Continue the interaction against that window so the
            // pressed state is cleared and release hit-testing remains stable.
            if (up) {
                for (int idx = (int)g_z.size( ) - 1; idx >= 0; --idx) {
                    auto it = g_windows.find(g_z[idx]);
                    if (it == g_windows.end( )) continue;
                    WinInfo& candidate = it->second;
                    if (candidate.titleBtnClosePressed || candidate.titleBtnTombPressed ||
                        candidate.titleBtnMaxPressed || candidate.titleBtnMinPressed) {
                        topW = &candidate;
                        break;
                    }
                }
            }
            // Titlebar button handling (hover/press/click) - matching Legacy layout
            // Button layout right-to-left: close, tombstone, maximize, minimize
            if (topW) { // compute button rects for this window
                const int btnSize = std::max(12, titleBarH - theme.controlPadding * 2);
                const int btnGap = theme.titleButtonGap;
                int btnY = topW->y + theme.controlPadding;
                int closeLeft = topW->x + topW->w - theme.controlPadding - btnSize;
                int tombLeft = closeLeft - btnGap - btnSize;
                int maxLeft = tombLeft - btnGap - btnSize;
                int minLeft = maxLeft - btnGap - btnSize;
                bool overClose = (mx >= closeLeft && mx < closeLeft + btnSize && my >= btnY && my < btnY + btnSize);
                bool overTomb = (mx >= tombLeft && mx < tombLeft + btnSize && my >= btnY && my < btnY + btnSize);
                bool overMax = topW->resizable && (mx >= maxLeft && mx < maxLeft + btnSize && my >= btnY && my < btnY + btnSize);
                bool overMin = (mx >= minLeft && mx < minLeft + btnSize && my >= btnY && my < btnY + btnSize);
                bool overAnyButton = overClose || overTomb || overMax || overMin;
                // mouse move -> update hover
                if (!down && !up) { 
                    if (topW->titleBtnCloseHover != overClose) { topW->titleBtnCloseHover = overClose; invalidate(topW->id); } 
                    if (topW->titleBtnTombHover != overTomb) { topW->titleBtnTombHover = overTomb; invalidate(topW->id); }
                    if (topW->titleBtnMaxHover != overMax) { topW->titleBtnMaxHover = overMax; invalidate(topW->id); } 
                    if (topW->titleBtnMinHover != overMin) { topW->titleBtnMinHover = overMin; invalidate(topW->id); } 
                }
                // mouse down -> set pressed if over
                if (down) {
                    captureRequested = g_dragPending || overAnyButton;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    if (overAnyButton) {
                        hostedInputDiagnostic(std::string("title down window=") + std::to_string(topW->id) +
                            " close=" + (overClose ? "1" : "0") +
                            " tomb=" + (overTomb ? "1" : "0") +
                            " max=" + (overMax ? "1" : "0") +
                            " min=" + (overMin ? "1" : "0"));
                    }
#endif
                    if (overClose) { topW->titleBtnClosePressed = true; invalidate(topW->id); } 
                    if (overTomb) { topW->titleBtnTombPressed = true; invalidate(topW->id); }
                    if (overMax && topW->resizable) { topW->titleBtnMaxPressed = true; invalidate(topW->id); }
                    if (overMin) { topW->titleBtnMinPressed = true; invalidate(topW->id); } 
                }
                if (down && overAnyButton) {
                    g_dragPending = false;
                    g_dragPendingWin = 0;
                }
                // mouse up -> perform action if pressed
                if (up) {
                    if (topW->titleBtnClosePressed) {
                        uint64_t id = topW->id;
                        uint64_t ownerPid = topW->ownerPid;
                        const bool activate = overClose;
                        topW->titleBtnClosePressed = false;
                        topW->titleBtnCloseHover = overClose;
                        invalidate(id);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                        hostedInputDiagnostic(std::string("title release window=") + std::to_string(id) +
                            " control=close pressed=1 over=" + (activate ? "1" : "0") + " x=" + std::to_string(mx) + " y=" + std::to_string(my));
#endif
                        if (activate) {
                            persistNormalBounds(*topW);
                            {
                                std::lock_guard<std::mutex> activityLock(g_taskbarActivityLock);
                                g_taskbarActivityStore.removeWindow(id);
                            }
                            invalidateHostedTaskbarThumbnail(id);
                            g_windows.erase(id);
                            for (auto it = g_z.begin( ); it != g_z.end( ); ++it) { if (*it == id) { g_z.erase(it); break; } }
                            if (g_modalWindow == id) g_modalWindow = 0;
                            if (g_focus == id) g_focus = 0;
                            publishOut(MsgType::MT_Close, std::to_string(id), ownerPid);
                            return true;
                        }
                    }
                    if (topW->titleBtnTombPressed) {
                        uint64_t id = topW->id;
                        const bool activate = overTomb;
                        topW->titleBtnTombPressed = false;
                        topW->titleBtnTombHover = overTomb;
                        invalidate(id);
                        if (activate) {
                            topW->tombstoned = true;
                            topW->visible = false;
                            if (g_focus == id) g_focus = 0;
                            return true;
                        }
                    }
                    if (topW->titleBtnMinPressed) {
                        uint64_t id = topW->id;
                        const bool activate = overMin;
                        topW->titleBtnMinPressed = false;
                        topW->titleBtnMinHover = overMin;
                        if (activate) {
                            topW->minimized = true;
                            if (g_focus == id) g_focus = 0;
                        }
                        invalidate(id);
                        if (activate) return true;
                    }
                    if (topW->titleBtnMaxPressed) {
                        uint64_t id = topW->id;
                        const bool activate = overMax && topW->resizable;
                        topW->titleBtnMaxPressed = false;
                        topW->titleBtnMaxHover = overMax;
                        if (activate) toggleMaximizeWindow(*topW, work, titleBarH);
                        invalidate(id);
                        if (activate) return true;
                    }
                }
            }

            if (topW) { int wx = mx - topW->x - theme.windowPadding; int wy = my - topW->y - titleBarH - theme.windowPadding; for (auto& wd : topW->widgets) { bool over = (wx >= wd.x && wx < wd.x + wd.w && wy >= wd.y && wy < wd.y + wd.h); if (!down && !up) { if (wd.hover != over) { wd.hover = over; invalidate(topW->id); } } else if (down) { if (over) { wd.pressed = true; wd.hover = true; invalidate(topW->id); } } else if (up) { if (wd.pressed) { if (over) { emitWidgetEvt(topW->id, topW->ownerPid, wd.id, "click", ""); Logger::write(LogLevel::Info, std::string("Widget clicked: ") + std::to_string(topW->id) + "/" + std::to_string(wd.id)); } wd.pressed = false; wd.hover = false; invalidate(topW->id); } } } }
            // move while dragging
            if (g_dragActive && !up) { auto it = g_windows.find(g_dragWin); if (it != g_windows.end( )) { WinInfo& w = it->second; if (!w.maximized && !w.minimized && !w.tombstoned) { int nx = mx - g_dragOffX; int ny = my - g_dragOffY; if (nx < work.left) nx = work.left; if (ny < work.top) ny = work.top; if (nx + w.w > work.right) nx = work.right - w.w; if (ny + w.h > work.bottom) ny = work.bottom - w.h; if (nx != w.x || ny != w.y) { w.x = nx; w.y = ny; w.normalX = nx; w.normalY = ny; w.hasNormalBounds = true; w.animState.normX = nx; w.animState.normY = ny; w.dirty = true; invalidate(w.id); } } } }
            if (down) {
                uint64_t t = nowMs();
                bool titleBarClick = false;
                for (int idx = static_cast<int>(g_z.size()) - 1; idx >= 0; --idx) {
                    auto it = g_windows.find(g_z[idx]);
                    if (it == g_windows.end()) continue;
                    WinInfo& w = it->second;
                    if (w.minimized || w.tombstoned) continue;
                    const bool insideWindow = mx >= w.x && mx < w.x + w.w && my >= w.y && my < w.y + w.h;
                    if (!insideWindow) continue;
                    titleBarClick = mx >= w.x && mx < w.x + w.w && my >= w.y && my < w.y + titleBarH;
                    const bool titleBarControl = titleBarControlAt(w, mx, my, theme);
                    if (g_titleBarDoubleClick.onDown(w.id, t, titleBarClick, titleBarControl, g_dragActive)) {
                        toggleMaximizeWindow(w, work, titleBarH);
                        g_dragPending = false;
                        g_dragPendingWin = 0;
                        invalidate(w.id);
                        return captureRequested;
                    }
                    break;
                }
                if (!titleBarClick) {
                    g_titleBarDoubleClick.reset();
                }
            }
            if (down) { for (int idx = (int)g_z.size( ) - 1; idx >= 0; --idx) { WinInfo& w = g_windows[g_z[idx]]; if (!w.resizable || w.minimized || w.maximized || w.tombstoned) continue; if (mx >= w.x + w.w - gripSize && mx < w.x + w.w && my >= w.y + w.h - gripSize && my < w.y + w.h) { g_resizeActive = true; g_resizeWin = w.id; g_resizeStartW = w.w; g_resizeStartH = w.h; g_resizeStartMX = mx; g_resizeStartMY = my; break; } } }
            if (g_dragActive && up) { auto it = g_windows.find(g_dragWin); if (it != g_windows.end( )) { WinInfo& w = it->second; const int snap = 16; bool nearLeft = mx <= snap, nearRight = mx >= cr.right - snap, nearTop = my <= snap; if (nearTop && !(nearLeft || nearRight)) { maximizeWindow(w, work); } else if (nearLeft) { w.maximized = false; w.x = work.left; w.y = work.top; w.w = (work.right - work.left) / 2; w.h = work.bottom - work.top; w.snapState = 1; w.dirty = true; } else if (nearRight) { w.maximized = false; w.x = work.left + (work.right - work.left) / 2; w.y = work.top; w.w = (work.right - work.left) / 2; w.h = work.bottom - work.top; w.snapState = 2; w.dirty = true; } } g_dragActive = false; g_dragWin = 0; g_snapPreviewActive = false; invalidate(0); }
            if (g_resizeActive && !up) { auto it = g_windows.find(g_resizeWin); if (it != g_windows.end( )) { int dw = mx - g_resizeStartMX; int dh = my - g_resizeStartMY; int newW = g_resizeStartW + dw; if (newW < 160) newW = 160; int newH = g_resizeStartH + dh; if (newH < 120) newH = 120; g_resizePreviewActive = true; g_resizePreviewW = newW; g_resizePreviewH = newH; } }
            if (g_resizeActive && up) {
                auto it = g_windows.find(g_resizeWin);
                if (it != g_windows.end( )) {
                    int dw = mx - g_resizeStartMX;
                    int dh = my - g_resizeStartMY;
                    int newW = std::max(160, g_resizeStartW + dw);
                    int newH = std::max(120, g_resizeStartH + dh);
                    WinInfo& resized = it->second;
                    const int previousW = resized.w;
                    const int previousH = resized.h;
                    resized.w = newW;
                    resized.h = newH;
                    clampNormalBounds(resized, work);
                    rememberNormalBounds(resized);
                    resized.dirty = true;
                    if ((resized.w != previousW || resized.h != previousH) && resized.ownerPid != 0) {
                        publishOut(MsgType::MT_Resize,
                            gxos::gui::resizenotice::payload(resized.id, resized.w, resized.h),
                            resized.ownerPid);
                    }
                }
                g_resizeActive = false;
                g_resizeWin = 0;
                g_resizePreviewActive = false;
            }
            if (down) { for (int idx = (int)g_z.size( ) - 1; idx >= 0; --idx) { WinInfo& w = g_windows[g_z[idx]]; if (w.minimized || w.tombstoned) continue; if (g_modalWindow != 0 && w.id != g_modalWindow) continue; if (mx >= w.x && mx < w.x + w.w && my >= w.y && my < w.y + w.h) { g_focus = w.id; { std::lock_guard<std::mutex> activityLock(g_taskbarActivityLock); g_taskbarActivityStore.acknowledgeWindow(w.appId.empty() ? nullptr : w.appId.c_str(), w.id); } for (auto itZ = g_z.begin( ); itZ != g_z.end( ); ++itZ) { if (*itZ == w.id) { g_z.erase(itZ); break; } } g_z.push_back(w.id); publishOut(MsgType::MT_SetFocus, std::to_string(w.id), w.ownerPid); break; } } }
            return captureRequested;
        }

        void Compositor::handleMouseCaptureLost( ) {
            std::lock_guard<std::mutex> lk(g_lock);
            bool changed = g_dragActive || g_dragPending || g_resizeActive || g_resizePreviewActive ||
                g_iconDragActive || g_iconDragPending || g_pointerHeldMask != 0;
            g_dragActive = false;
            g_dragWin = 0;
            g_dragPending = false;
            g_dragPendingWin = 0;
            g_resizeActive = false;
            g_resizeWin = 0;
            g_resizePreviewActive = false;
            g_snapPreviewActive = false;
            g_iconDragActive = false;
            g_iconDragPending = false;
            g_iconDragIndex = -1;
            gxos::gui::pointerbuttons::Clear(g_pointerHeldMask);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            g_iconSelectionDragPending = false;
            g_iconSelectionDragActive = false;
#endif
            for (auto& entry : g_windows) {
                WinInfo& w = entry.second;
                if (w.titleBtnClosePressed || w.titleBtnTombPressed ||
                    w.titleBtnMaxPressed || w.titleBtnMinPressed) {
                    changed = true;
                }
                w.titleBtnClosePressed = false;
                w.titleBtnTombPressed = false;
                w.titleBtnMaxPressed = false;
                w.titleBtnMinPressed = false;
                for (auto& widget : w.widgets) {
                    if (widget.pressed) changed = true;
                    widget.pressed = false;
                }
            }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (changed) {
                hostedInputDiagnostic("capture lost; cleared pressed, drag, and resize state");
            }
#endif
            if (changed) invalidate(0);
        }

        void Compositor::tryCompleteFrameSync(uint64_t windowId) {
            uint64_t expectedFrameGeneration = 0;
            uint64_t expectedFrameSequence = 0;
            uint64_t frameGeneration = 0;
            uint64_t frameSequence = 0;
            bool freezeForCapture = false;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                auto pending = g_pendingFrameSync.find(windowId);
                auto window = g_windows.find(windowId);
                if (pending == g_pendingFrameSync.end() || window == g_windows.end()) return;
                expectedFrameGeneration = pending->second.expectedFrameGeneration;
                expectedFrameSequence = pending->second.expectedFrameSequence;
                freezeForCapture = pending->second.freezeForCapture;
                frameGeneration = window->second.frameGeneration;
                frameSequence = window->second.frameSequence;
                if ((expectedFrameGeneration != 0 && frameGeneration < expectedFrameGeneration) ||
                    (expectedFrameSequence != 0 && frameSequence < expectedFrameSequence)) return;
                if (freezeForCapture) {
                    window->second.captureFrozen = true;
                    window->second.captureFrozenGeneration = frameGeneration;
                    window->second.captureFrozenSequence = frameSequence;
                    window->second.captureFrozenFrame = window->second.frame;
                }
                g_pendingFrameSync.erase(pending);
            }

            invalidate(windowId);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            if (g_hwnd) UpdateWindow(g_hwnd);
#endif

            uint64_t paintGeneration = 0;
            uint64_t captureGeneration = 0;
            std::string title;
            int width = 0;
            int height = 0;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                auto it = g_windows.find(windowId);
                if (it == g_windows.end()) return;
                frameGeneration = it->second.captureFrozen ? it->second.captureFrozenGeneration : it->second.frameGeneration;
                frameSequence = it->second.captureFrozen ? it->second.captureFrozenSequence : it->second.frameSequence;
                paintGeneration = it->second.paintGeneration;
                captureGeneration = ++it->second.captureGeneration;
                title = it->second.title;
                width = it->second.w;
                height = it->second.h;
            }
            const uint64_t requiredPaintGeneration = freezeForCapture ? frameGeneration : expectedFrameGeneration;
            const bool passed = frameGeneration >= expectedFrameGeneration &&
                frameSequence >= expectedFrameSequence &&
                paintGeneration >= requiredPaintGeneration && frameGeneration != 0 && frameSequence != 0;
            if (hostedFrameDiagnosticsEnabled()) {
                Logger::write(passed ? LogLevel::Info : LogLevel::Warn,
                    std::string("Compositor frame sync windowId=") + std::to_string(windowId) +
                    " expectedFrameGeneration=" + std::to_string(expectedFrameGeneration) +
                    " expectedFrameSequence=" + std::to_string(expectedFrameSequence) +
                    " frameSequence=" + std::to_string(frameSequence) +
                    " frameGeneration=" + std::to_string(frameGeneration) +
                    " paintGeneration=" + std::to_string(paintGeneration) +
                    " captureGeneration=" + std::to_string(captureGeneration) +
                    " captureFrozen=" + std::to_string(freezeForCapture ? 1 : 0) +
                    " title=\"" + title + "\" size=" + std::to_string(width) + "x" + std::to_string(height) +
                    " result=" + (passed ? "PASS" : "FAIL"));
            }
        }

        void Compositor::handleMessage(const ipc::Message& m) {
            std::string s(m.data.begin( ), m.data.end( )); switch ((MsgType)m.type) {
            case MsgType::MT_Create: { 
                Logger::write(LogLevel::Info, std::string("Compositor received MT_Create: ") + s + " from pid=" + std::to_string(m.srcPid));
                std::istringstream iss(s); std::string title; std::getline(iss, title, '|'); std::string wS, hS, flagsS; std::getline(iss, wS, '|'); std::getline(iss, hS, '|'); std::getline(iss, flagsS, '|'); int w = 320, h = 200; uint32_t createFlags = gui::kWindowCreateFlagResizable; try { w = std::stoi(wS); h = std::stoi(hS); if (!flagsS.empty()) createFlags = static_cast<uint32_t>(std::stoul(flagsS)); } catch (...) {} uint64_t id = s_nextWinId.fetch_add(1); uint64_t previousFocus = 0; int actualWidth = w; int actualHeight = h; const std::string persistenceKey = windowPersistenceKey(m.srcPid); std::string ownerProcessName; std::string ownerAppId; ProcessTable::getIdentity(m.srcPid, ownerProcessName, ownerAppId);
                { 
                    std::lock_guard<std::mutex> lk(g_lock); 
                    previousFocus = g_focus;
                    int winX = 60 + (int)(id % 7) * 40;
                    int winY = 60 + (int)(id % 7) * 40;
                    if ((createFlags & gui::kWindowCreateFlagCentered) != 0) {
                        int desktopWidth = 1024;
                        int desktopHeight = 768;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                        if (g_hwnd) {
                            RECT clientRect{};
                            if (GetClientRect(g_hwnd, &clientRect)) {
                                desktopWidth = clientRect.right - clientRect.left;
                                desktopHeight = clientRect.bottom - clientRect.top;
                            }
                        }
#elif !defined(GXOS_BARE_METAL)
                        if (g_videoBackend) {
                            desktopWidth = g_videoBackend->getWidth();
                            desktopHeight = g_videoBackend->getHeight();
                        }
#endif
                        const WorkRect work = desktopWorkAreaForBounds(desktopWidth, desktopHeight);
                        winX = work.left + std::max(0, (work.right - work.left - w) / 2);
                        winY = work.top + std::max(0, (work.bottom - work.top - h) / 2);
                    }
                    WinInfo wi{};
                    wi.id = id;
                    wi.title = title;
                    wi.x = winX;
                    wi.y = winY;
                    wi.w = w;
                    wi.h = h;
                    wi.minimized = false;
                    wi.maximized = false;
                    wi.dirty = true;
                    wi.visible = true;
                    wi.resizable = (createFlags & gui::kWindowCreateFlagResizable) != 0;
                    wi.modal = isDialogTitle(title);
                    wi.ownerPid = m.srcPid;
                    wi.appId = ownerAppId;
                    wi.persistenceKey = persistenceKey;
                    int desktopWidth = 1024;
                    int desktopHeight = 768;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    if (g_hwnd) {
                        RECT clientRect{};
                        if (GetClientRect(g_hwnd, &clientRect)) {
                            desktopWidth = clientRect.right - clientRect.left;
                            desktopHeight = clientRect.bottom - clientRect.top;
                        }
                    }
#elif !defined(GXOS_BARE_METAL)
                    if (g_videoBackend) {
                        desktopWidth = g_videoBackend->getWidth();
                        desktopHeight = g_videoBackend->getHeight();
                    }
#else
                    if (g_videoBackend) {
                        desktopWidth = g_videoBackend->getWidth();
                        desktopHeight = g_videoBackend->getHeight();
                    }
#endif
                    const WorkRect work = desktopWorkAreaForBounds(desktopWidth, desktopHeight);
                    NormalWindowBounds savedBounds;
                    if (wi.resizable && !wi.modal && !wi.persistenceKey.empty() &&
                        WindowBoundsStore::Load(wi.persistenceKey, savedBounds)) {
                        wi.x = savedBounds.x;
                        wi.y = savedBounds.y;
                        wi.w = savedBounds.w;
                        wi.h = savedBounds.h;
                        clampNormalBounds(wi, work);
                        Logger::write(LogLevel::Info, "Restored normal window bounds for " + wi.persistenceKey);
                    } else {
                        clampNormalBounds(wi, work);
                    }
                    rememberNormalBounds(wi);
                    actualWidth = wi.w;
                    actualHeight = wi.h;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    wi.taskbarIcon = Icons::TaskbarIcon(16);
#endif
                    // Start fade-in animation
                    WindowAnimator::BeginFadeIn(wi.animState, wi.y);
                    g_windows[id] = wi;
                    logWindowPlacementIfOutsidePrimary(buildDisplayVirtualDesktop(g_cfg), wi, "create");
                    g_z.push_back(id); 
                    g_focus = id; 
                    if (wi.modal) g_modalWindow = id;
                } 
                Logger::write(LogLevel::Info, std::string("Compositor created window id=") + std::to_string(id) + " sending ack to pid=" + std::to_string(m.srcPid));
                publishOut(MsgType::MT_Create, std::to_string(id) + "|" + title, m.srcPid);
                if (actualWidth != w || actualHeight != h) {
                    publishOut(MsgType::MT_Resize,
                        gxos::gui::resizenotice::payload(id, actualWidth, actualHeight), m.srcPid);
                }
                sendFocusChange(previousFocus, id); invalidate(id); } break;
            case MsgType::MT_RequestFrame: { uint64_t id = 0; uint64_t ownerPid = 0; int width = 0; int height = 0; try { id = std::stoull(s); } catch (...) {} { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(id); if (it != g_windows.end( ) && it->second.ownerPid == m.srcPid) { ownerPid = it->second.ownerPid; width = it->second.w; height = it->second.h; } } if (ownerPid != 0) {
                    // This is the app-side paint request/response handshake.
                    // Do not invalidate the compositor before the app has
                    // changed its content; present_frame and draw operations
                    // perform the actual retained-frame replacement and
                    // invalidation. This prevents stable windows from creating
                    // an endless hosted repaint feedback loop.
                    publishOut(MsgType::MT_RequestFrame, std::to_string(id) + "|" + std::to_string(width) + "|" + std::to_string(height), ownerPid);
                } } break;
            case MsgType::MT_DrawText: { std::istringstream iss(s); std::string idS; std::getline(iss, idS, '|'); std::string text; std::getline(iss, text); uint64_t id = 0; uint64_t ownerPid = 0; try { id = std::stoull(idS); } catch (...) {} { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(id); if (it != g_windows.end( )) { if (text == "\f") { it->second.texts.clear(); it->second.positionedTexts.clear(); it->second.rects.clear(); it->second.images.clear(); it->second.hasFrame = false; it->second.frame.pixels.clear(); } else { it->second.texts.push_back(text); } it->second.dirty = true; ownerPid = it->second.ownerPid; } } publishOut(MsgType::MT_DrawText, std::to_string(id) + "|" + text, ownerPid); invalidate(id); } break;
            case MsgType::MT_DrawTextAt: { std::istringstream iss(s); std::string idS, xs, ys; std::getline(iss, idS, '|'); std::getline(iss, xs, '|'); std::getline(iss, ys, '|'); std::string text; std::getline(iss, text); uint64_t id = 0; uint64_t ownerPid = 0; try { id = std::stoull(idS); } catch (...) {} DrawTextItem item{ std::stoi(xs), std::stoi(ys), text }; { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(id); if (it != g_windows.end( )) { it->second.positionedTexts.push_back(item); it->second.dirty = true; ownerPid = it->second.ownerPid; } } publishOut(MsgType::MT_DrawTextAt, std::to_string(id), ownerPid); invalidate(id); } break;
            case MsgType::MT_DrawTextAtColor: { std::istringstream iss(s); std::string idS, xs, ys, rs, gs, bs; std::getline(iss, idS, '|'); std::getline(iss, xs, '|'); std::getline(iss, ys, '|'); std::getline(iss, rs, '|'); std::getline(iss, gs, '|'); std::getline(iss, bs, '|'); std::string text; std::getline(iss, text); uint64_t id = 0; uint64_t ownerPid = 0; try { id = std::stoull(idS); } catch (...) {} DrawTextItem item{ std::stoi(xs), std::stoi(ys), text, true, (uint8_t)std::stoi(rs), (uint8_t)std::stoi(gs), (uint8_t)std::stoi(bs) }; { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(id); if (it != g_windows.end( )) { it->second.positionedTexts.push_back(item); it->second.dirty = true; ownerPid = it->second.ownerPid; } } publishOut(MsgType::MT_DrawTextAtColor, std::to_string(id), ownerPid); invalidate(id); } break;
            case MsgType::MT_DrawTextAtStyled: {
                DrawTextStyleSpec spec{};
                if (!unpackDrawTextAtStyled(s, spec)) break;
                uint64_t ownerPid = 0;
                DrawTextItem item{spec.x, spec.y, spec.text, true, spec.r, spec.g, spec.b,
                    static_cast<uint8_t>(spec.fontSize), static_cast<uint8_t>(spec.weight),
                    static_cast<uint8_t>(spec.slant), static_cast<uint8_t>(spec.family), true};
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    auto it = g_windows.find(spec.winId);
                    if (it != g_windows.end()) {
                        it->second.positionedTexts.push_back(item);
                        it->second.dirty = true;
                        ownerPid = it->second.ownerPid;
                    }
                }
                publishOut(MsgType::MT_DrawTextAtStyled, std::to_string(spec.winId), ownerPid);
                invalidate(spec.winId);
            } break;
            case MsgType::MT_Close: {
                uint64_t id = 0;
                uint64_t ownerPid = 0;
                bool boundsChanged = false;
                try { id = std::stoull(s); } catch (...) {}
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    auto wit = g_windows.find(id);
                    if (wit != g_windows.end()) {
                        ownerPid = wit->second.ownerPid;
                        persistNormalBounds(wit->second);
                        boundsChanged = wit->second.resizable && !wit->second.modal;
                    }
                    g_windows.erase(id);
                    g_pendingFrameSync.erase(id);
                    auto it = std::find(g_z.begin(), g_z.end(), id);
                    if (it != g_z.end()) g_z.erase(it);
                    if (g_modalWindow == id) g_modalWindow = 0;
                    if (g_focus == id) g_focus = 0;
                    // Held-button cleanup: a destroyed window must not leave
                    // a permanently stuck drag button behind.
                    gxos::gui::pointerbuttons::Clear(g_pointerHeldMask);
                }
                if (boundsChanged) saveDesktopConfig();
                {
                    std::lock_guard<std::mutex> activityLock(g_taskbarActivityLock);
                    g_taskbarActivityStore.removeWindow(id);
                }
                invalidateHostedTaskbarThumbnail(id);
                publishOut(MsgType::MT_Close, std::to_string(id), ownerPid ? ownerPid : m.srcPid);
                invalidate(0);
            } break;
            case MsgType::MT_DrawRect: { std::istringstream iss(s); std::string idS; std::getline(iss, idS, '|'); std::string xs, ys, ws, hs, rs, gs, bs; std::getline(iss, xs, '|'); std::getline(iss, ys, '|'); std::getline(iss, ws, '|'); std::getline(iss, hs, '|'); std::getline(iss, rs, '|'); std::getline(iss, gs, '|'); std::getline(iss, bs, '|'); uint64_t id = 0; uint64_t ownerPid = 0; try { id = std::stoull(idS); } catch (...) {} DrawRectItem item{ std::stoi(xs), std::stoi(ys), std::stoi(ws), std::stoi(hs), (uint8_t)std::stoi(rs),(uint8_t)std::stoi(gs),(uint8_t)std::stoi(bs) }; { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(id); if (it != g_windows.end( )) { it->second.rects.push_back(item); it->second.dirty = true; ownerPid = it->second.ownerPid; } } publishOut(MsgType::MT_DrawRect, std::to_string(id), ownerPid); invalidate(id); } break;
            case MsgType::MT_FramePresent: {
                gui::FramePresentSpec spec{};
                uint64_t ownerPid = 0;
                bool valid = gui::unpackFramePresent(m.data, spec);
                const uint64_t requiredBytes = valid ? static_cast<uint64_t>(spec.strideBytes) * static_cast<uint64_t>(spec.h) : 0;
                valid = valid && spec.pixelFormat == gui::kPixelFormatXrgb8888 && spec.x >= 0 && spec.y >= 0 &&
                    spec.w > 0 && spec.h > 0 && spec.w <= 4096 && spec.h <= 4096 &&
                    spec.strideBytes >= static_cast<uint32_t>(spec.w * 4) &&
                    requiredBytes == spec.pixels.size() && requiredBytes <= 16ull * 1024ull * 1024ull;
                if (!valid) {
                    if (hostedFrameDiagnosticsEnabled( )) {
                        Logger::write(LogLevel::Warn, "Compositor frame rejected validation=FAIL");
                    }
                    break;
                }
                uint64_t frameGeneration = 0;
                bool captureFrozen = false;
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    auto it = g_windows.find(spec.winId);
                    if (it != g_windows.end( ) && it->second.ownerPid == m.srcPid) {
                        it->second.frame.x = spec.x;
                        it->second.frame.y = spec.y;
                        it->second.frame.w = spec.w;
                        it->second.frame.h = spec.h;
                        it->second.frame.strideBytes = spec.strideBytes;
                        it->second.frame.pixelFormat = spec.pixelFormat;
                        it->second.frame.pixels = std::move(spec.pixels);
                        it->second.hasFrame = true;
                        it->second.frameByteCount = requiredBytes;
                        it->second.frameSequence = spec.frameSequence;
                        frameGeneration = ++it->second.frameGeneration;
                        captureFrozen = it->second.captureFrozen;
                        it->second.dirty = !captureFrozen;
                        ownerPid = it->second.ownerPid;
                    }
                }
                if (ownerPid != 0) {
                    invalidateHostedTaskbarThumbnail(spec.winId);
                    if (hostedFrameDiagnosticsEnabled( )) {
                        Logger::write(LogLevel::Info,
                            std::string("Compositor frame replaced windowId=") + std::to_string(spec.winId) +
                            " incomingFrameSeq=" + std::to_string(spec.frameSequence) +
                            " frameGeneration=" + std::to_string(frameGeneration) +
                            " storedBytes=" + std::to_string(requiredBytes) +
                            " width=" + std::to_string(spec.w) + " height=" + std::to_string(spec.h) +
                            " stride=" + std::to_string(spec.strideBytes) +
                            " format=" + std::to_string(spec.pixelFormat) +
                            " validation=PASS");
                    }
                    publishOut(MsgType::MT_FramePresent, std::to_string(spec.winId), ownerPid);
                    if (hostedFrameDiagnosticsEnabled( )) {
                        Logger::write(LogLevel::Info,
                            std::string("Compositor invalidation requested windowId=") + std::to_string(spec.winId) +
                            " frameGeneration=" + std::to_string(frameGeneration));
                    }
                    if (!captureFrozen) invalidate(spec.winId);
                    tryCompleteFrameSync(spec.winId);
                } else if (hostedFrameDiagnosticsEnabled( )) {
                    Logger::write(LogLevel::Warn,
                        std::string("Compositor frame rejected windowId=") + std::to_string(spec.winId) +
                        " validation=FAIL owner-mismatch-or-window-missing");
                }
            } break;
            case MsgType::MT_SyncFrame: {
                std::istringstream iss(s);
                std::string idS, expectedS, sequenceS, freezeS;
                std::getline(iss, idS, '|');
                std::getline(iss, expectedS, '|');
                std::getline(iss, sequenceS, '|');
                std::getline(iss, freezeS, '|');
                uint64_t id = 0;
                uint64_t expected = 0;
                uint64_t expectedSequence = 0;
                const bool freezeForCapture = freezeS == "1" || freezeS == "true";
                try {
                    id = std::stoull(idS);
                    expected = expectedS.empty() ? 0 : std::stoull(expectedS);
                    expectedSequence = sequenceS.empty() ? 0 : std::stoull(sequenceS);
                } catch (...) {}
                if (id == 0) break;
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    if (g_windows.find(id) != g_windows.end( )) {
                        g_pendingFrameSync[id] = PendingFrameSync{ expected, expectedSequence, freezeForCapture };
                    }
                }
                if (hostedFrameDiagnosticsEnabled( )) {
                    Logger::write(LogLevel::Info,
                        std::string("Compositor frame sync requested windowId=") + std::to_string(id) +
                        " expectedFrameGeneration=" + std::to_string(expected) +
                        " expectedFrameSequence=" + std::to_string(expectedSequence) +
                        " freezeForCapture=" + std::to_string(freezeForCapture ? 1 : 0));
                }
                tryCompleteFrameSync(id);
            } break;
            case MsgType::MT_UnfreezeFrame: {
                uint64_t id = 0;
                try { id = std::stoull(s); } catch (...) { break; }
                bool unfrozen = false;
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    auto it = g_windows.find(id);
                    if (it != g_windows.end()) {
                        unfrozen = it->second.captureFrozen;
                        it->second.captureFrozen = false;
                        it->second.captureFrozenGeneration = 0;
                        it->second.captureFrozenSequence = 0;
                        it->second.captureFrozenFrame = FrameSurfaceItem{};
                        it->second.dirty = true;
                    }
                }
                if (unfrozen) {
                    invalidate(id);
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
                    if (g_hwnd) UpdateWindow(g_hwnd);
#endif
                }
                if (hostedFrameDiagnosticsEnabled()) {
                    Logger::write(LogLevel::Info,
                        std::string("Compositor capture freeze released windowId=") + std::to_string(id) +
                        " result=" + (unfrozen ? "PASS" : "NOOP"));
                }
            } break;
            case MsgType::MT_DrawImage:
            case MsgType::MT_DrawImageAnimated: { DrawImageSpec spec{}; uint64_t ownerPid = 0; if (!unpackDrawImage(s, spec)) break; ImageBitmap image{}; std::vector<ImageBitmap> frames; if ((MsgType)m.type == MsgType::MT_DrawImageAnimated) { const size_t marker = spec.path.find("{frame}"); if (marker != std::string::npos) { for (int frame = 0; frame < 100; ++frame) { std::ostringstream frameName; frameName << std::setw(2) << std::setfill('0') << frame; std::string path = spec.path; path.replace(marker, 7, frameName.str()); ImageBitmap candidate = loadCachedUiImage(path); if (candidate.status != ImageLoadStatus::Ok) break; frames.push_back(candidate); } } if (!frames.empty()) image = frames.front(); } else { image = ImageAdapter::LoadFromFile(spec.path); } if (image.status != ImageLoadStatus::Ok) { Logger::write(LogLevel::Warn, std::string("Compositor: DrawImage skipped, image load failed: ") + spec.path + " status=" + ImageLoadStatusName(image.status)); break; } DrawImageItem item{ spec.x, spec.y, spec.w, spec.h, spec.path, image, std::move(frames) }; { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(spec.winId); if (it != g_windows.end( )) { it->second.images.push_back(std::move(item)); it->second.dirty = true; ownerPid = it->second.ownerPid; } } publishOut((MsgType)m.type, std::to_string(spec.winId), ownerPid); invalidate(spec.winId); } break;
            case MsgType::MT_SetTitle: { std::istringstream iss(s); std::string idS; std::getline(iss, idS, '|'); std::string title; std::getline(iss, title); uint64_t id = 0; uint64_t ownerPid = 0; try { id = std::stoull(idS); } catch (...) {} { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(id); if (it != g_windows.end( )) { it->second.title = title; it->second.dirty = true; ownerPid = it->second.ownerPid; } } publishOut(MsgType::MT_SetTitle, std::to_string(id) + "|" + title, ownerPid); invalidate(id); } break;
            case MsgType::MT_Move: { std::istringstream iss(s); std::string idS, xs, ys; std::getline(iss, idS, '|'); std::getline(iss, xs, '|'); std::getline(iss, ys, '|'); uint64_t id = 0; uint64_t ownerPid = 0; try { id = std::stoull(idS); } catch (...) {} int nx = std::stoi(xs), ny = std::stoi(ys); { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(id); if (it != g_windows.end( ) && !it->second.maximized) { it->second.x = nx; it->second.y = ny; it->second.normalX = nx; it->second.normalY = ny; it->second.hasNormalBounds = true; it->second.dirty = true; ownerPid = it->second.ownerPid; logWindowPlacementIfOutsidePrimary(buildDisplayVirtualDesktop(g_cfg), it->second, "move"); } } publishOut(MsgType::MT_Move, std::to_string(id) + "|" + xs + "|" + ys, ownerPid); invalidate(id); } break;
            case MsgType::MT_Resize: { std::istringstream iss(s); std::string idS, ws, hs; std::getline(iss, idS, '|'); std::getline(iss, ws, '|'); std::getline(iss, hs, '|'); uint64_t id = 0; uint64_t ownerPid = 0; try { id = std::stoull(idS); } catch (...) {} int nw = std::stoi(ws), nh = std::stoi(hs); { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(id); if (it != g_windows.end( ) && !it->second.maximized) { it->second.w = std::max(160, nw); it->second.h = std::max(120, nh); it->second.normalW = it->second.w; it->second.normalH = it->second.h; it->second.hasNormalBounds = true; it->second.dirty = true; ownerPid = it->second.ownerPid; } } publishOut(MsgType::MT_Resize, std::to_string(id) + "|" + ws + "|" + hs, ownerPid); invalidate(id); } break;
            case MsgType::MT_WidgetAdd: { // format: <winId>|<type>|<id>|<x>|<y>|<w>|<h>|<text>
                std::istringstream iss(s); std::string winS, typeS, idS, xs, ys, ws2, hs2; std::getline(iss, winS, '|'); std::getline(iss, typeS, '|'); std::getline(iss, idS, '|'); std::getline(iss, xs, '|'); std::getline(iss, ys, '|'); std::getline(iss, ws2, '|'); std::getline(iss, hs2, '|'); std::string rest; std::getline(iss, rest); uint64_t winId = 0; try { winId = std::stoull(winS); } catch (...) {} int wtype = 0; try { wtype = std::stoi(typeS); } catch (...) {} int wid = 0; try { wid = std::stoi(idS); } catch (...) {} int wx = 0, wy = 0, ww = 0, wh = 0; try { wx = std::stoi(xs); wy = std::stoi(ys); ww = std::stoi(ws2); wh = std::stoi(hs2); } catch (...) {}
                Widget wd; wd.type = (WidgetType)wtype; wd.id = wid; wd.x = wx; wd.y = wy; wd.w = ww; wd.h = wh; wd.text = rest;
                uint64_t ownerPid = 0; { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(winId); if (it != g_windows.end( )) { auto existing = std::find_if(it->second.widgets.begin(), it->second.widgets.end(), [wid](const Widget& widget) { return widget.id == wid; }); if (existing != it->second.widgets.end()) { *existing = wd; } else { it->second.widgets.push_back(wd); } it->second.dirty = true; ownerPid = it->second.ownerPid; Logger::write(LogLevel::Info, std::string("Widget added to ") + std::to_string(winId) + " id=" + std::to_string(wid)); } }
                publishOut(MsgType::MT_WidgetAdd, std::to_string(winId) + "|" + std::to_string(wid), ownerPid); invalidate(winId);
            } break;
            case MsgType::MT_WidgetSetIcon: {
                std::istringstream iss(s); std::string winS, idS, path; std::getline(iss, winS, '|'); std::getline(iss, idS, '|'); std::getline(iss, path);
                uint64_t winId = 0; int wid = -1; try { winId = std::stoull(winS); wid = std::stoi(idS); } catch (...) {}
                ImageBitmap icon = loadCachedUiImage(path); uint64_t ownerPid = 0;
                if (icon.status == ImageLoadStatus::Ok) { std::lock_guard<std::mutex> lk(g_lock); auto it = g_windows.find(winId); if (it != g_windows.end()) { auto widget = std::find_if(it->second.widgets.begin(), it->second.widgets.end(), [wid](const Widget& item) { return item.id == wid; }); if (widget != it->second.widgets.end()) { widget->iconPath = path; widget->icon = icon; it->second.dirty = true; ownerPid = it->second.ownerPid; } } }
                publishOut(MsgType::MT_WidgetSetIcon, std::to_string(winId) + "|" + std::to_string(wid), ownerPid); invalidate(winId);
            } break;
            case MsgType::MT_WindowList: { std::ostringstream oss; bool first = true; { std::lock_guard<std::mutex> lk(g_lock); for (uint64_t id : g_z) { auto it = g_windows.find(id); if (it == g_windows.end( )) continue; if (!first) oss << ";"; first = false; oss << it->first << "|" << it->second.title << "|" << (it->second.minimized ? 1 : 0); } } const std::string diag = hostedFreezeDiagnosticsCompactSummary( ); if (!diag.empty()) { if (!first) oss << ";"; oss << diag; } publishOut(MsgType::MT_WindowList, oss.str( ), m.srcPid); } break;
            case MsgType::MT_Activate: { uint64_t id = 0; try { id = std::stoull(s); } catch (...) {} uint64_t previousFocus = 0; { std::lock_guard<std::mutex> lk(g_lock); if (g_modalWindow != 0 && id != g_modalWindow) id = g_modalWindow; previousFocus = g_focus; for (auto it = g_z.begin( ); it != g_z.end( ); ++it) { if (*it == id) { g_z.erase(it); break; } } auto wit = g_windows.find(id); if (wit != g_windows.end( )) { wit->second.minimized = false; wit->second.tombstoned = false; } g_z.push_back(id); g_focus = id; } sendFocusChange(previousFocus, id); invalidate(id); } break;
            case MsgType::MT_Minimize: { uint64_t id = 0; try { id = std::stoull(s); } catch (...) {} { std::lock_guard<std::mutex> lk(g_lock); if (g_modalWindow != 0 && id != g_modalWindow) break; auto wit = g_windows.find(id); if (wit != g_windows.end( )) { wit->second.minimized = true; wit->second.tombstoned = true; if (g_modalWindow == id) g_modalWindow = 0; if (g_focus == id) g_focus = 0; } gxos::gui::pointerbuttons::Clear(g_pointerHeldMask); } invalidate(id); } break;
            case MsgType::MT_ShowDesktopToggle: { { std::lock_guard<std::mutex> lk(g_lock); if (g_modalWindow != 0) { for (auto it = g_z.begin( ); it != g_z.end( ); ++it) { if (*it == g_modalWindow) { g_z.erase(it); break; } } g_z.push_back(g_modalWindow); g_focus = g_modalWindow; invalidate(g_modalWindow); break; } } if (!g_showDesktopActive) { g_showDesktopMinimized.clear( ); for (uint64_t id : g_z) { auto it = g_windows.find(id); if (it != g_windows.end( ) && !it->second.minimized) { it->second.minimized = true; it->second.tombstoned = true; g_showDesktopMinimized.push_back(id); } } g_focus = 0; g_showDesktopActive = true; } else { for (uint64_t id : g_showDesktopMinimized) { auto it = g_windows.find(id); if (it != g_windows.end( )) { it->second.minimized = false; it->second.tombstoned = false; } } g_showDesktopMinimized.clear( ); g_showDesktopActive = false; } invalidate(0); } break;
            case MsgType::MT_StateSave: { std::string path = s; std::vector<SavedWindow> sw; { std::lock_guard<std::mutex> lk(g_lock); for (size_t i = 0; i < g_z.size( ); ++i) { uint64_t id = g_z[i]; auto it = g_windows.find(id); if (it == g_windows.end( )) continue; const WinInfo& w = it->second; SavedWindow rec; rec.id = w.id; rec.title = w.title; rec.x = w.x; rec.y = w.y; rec.w = w.w; rec.h = w.h; rec.minimized = w.minimized; rec.maximized = w.maximized; rec.z = (int)i; rec.focused = (g_focus == w.id); rec.snap = w.snapState; rec.restoreX = w.prevX; rec.restoreY = w.prevY; rec.restoreW = w.prevW; rec.restoreH = w.prevH; sw.push_back(rec); } } std::string err; if (!DesktopState::Save(path, sw, err)) publishOut(MsgType::MT_WidgetEvt, std::string("STATE_SAVE_ERR|") + err); else publishOut(MsgType::MT_WidgetEvt, std::string("STATE_SAVE_OK|") + path); } break;
            case MsgType::MT_StateLoad: {
                std::string path = s;
                std::vector<SavedWindow> sw;
                std::string err;
                if (!DesktopState::Load(path, sw, err)) {
                    publishOut(MsgType::MT_WidgetEvt, std::string("STATE_LOAD_ERR|") + err);
                } else {
                    const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                    const DisplayViewport viewport = hostedViewportForDesktop(desktop, hostedSurfaceWidth(), hostedSurfaceHeight());
                    std::lock_guard<std::mutex> lk(g_lock);
                    g_windows.clear();
                    g_z.clear();
                    g_focus = 0;
                    std::sort(sw.begin(), sw.end(), [] (const SavedWindow& a, const SavedWindow& b) { return a.z < b.z; });
                    for (auto& w : sw) {
                        uint64_t id = s_nextWinId.fetch_add(1);
                        WinInfo wi{};
                        wi.id = id;
                        wi.title = w.title;
                        wi.minimized = w.minimized;
                        wi.maximized = w.maximized;
                        wi.dirty = true;
                        wi.snapState = w.snap;
                        wi.visible = true;
                        wi.modal = isDialogTitle(wi.title);
                        wi.ownerPid = 0;
                        wi.prevX = w.restoreX;
                        wi.prevY = w.restoreY;
                        wi.prevW = w.restoreW;
                        wi.prevH = w.restoreH;
                        applyLoadedWindowGeometry(wi, w, desktop, viewport);
                        g_windows[id] = wi;
                        logWindowPlacementIfOutsidePrimary(desktop, wi, "state-load");
                        g_z.push_back(id);
                        if (w.focused && !wi.minimized) g_focus = id;
                    }
                }
                publishOut(MsgType::MT_WidgetEvt, std::string("STATE_LOAD_OK|") + path);
                invalidate(0);
            } break;
            case MsgType::MT_Invalidate: { invalidate(0); } break;
            case MsgType::MT_Ping: { publishOut(MsgType::MT_Ping, s); } break;
            case MsgType::MT_DesktopLaunch: { launchAction(s); } break;
            case MsgType::MT_DesktopPins: { std::istringstream iss(s); std::string tok; while (std::getline(iss, tok, ';')) { if (tok.size( ) < 2) continue; if (tok[0] == '+') pinAction(tok.substr(1)); else if (tok[0] == '-') unpinAction(tok.substr(1)); } } break;
            case MsgType::MT_DesktopWallpaperSet: {
                const BackgroundEntry* selected = resolveConfiguredBackground(s);
                if (selected) {
                    g_cfg.wallpaperId = selected->id;
                    g_cfg.wallpaperPath = selected->kind == BackgroundKind::Image ? selected->fullImagePath : "";
                }
                g_cfg.backgroundScaleMode = g_backgroundScaleMode;
                // Persist the requested background selection, even if the renderer
                // later has to fall back to the default flower image.
                saveDesktopConfig( );
                loadWallpaper(s);
                invalidate(0);
            } break;
            case MsgType::MT_DesktopBackgroundInventoryChanged: {
                std::string inventoryError;
                if (!BackgroundStore::Reload(inventoryError)) {
                    Logger::write(LogLevel::Warn, "Compositor user background inventory reload failed: " + inventoryError);
                }
                publishOut(MsgType::MT_DesktopBackgroundInventoryChanged, s);
                invalidate(0);
            } break;
            case MsgType::MT_DesktopConfigReload: {
                DesktopConfigData cfg;
                std::string cfgErr;
                bool cfgOk = DesktopConfig::Load("desktop.json", cfg, cfgErr);
                DisplayOptionsStoreData displayStore;
                std::string displayErr;
                bool displayOk = loadDisplayOptionsStore(displayStore, displayErr);
                if (displayOk) {
                    applyDisplayOptionsToDesktopConfig(displayStore, cfg);
                }
                if (cfgOk || displayOk) {
                    const DisplayApplyResult displayApply = Compositor::applyDisplayConfiguration(
                        requestedDisplayConfigurationFromConfig(cfg), false);
                    if (!displayApply.success) {
                        Logger::write(LogLevel::Warn, "Desktop config display transaction rejected: " + displayApply.summary());
                    } else {
                        DesktopConfigData appliedCfg;
                        {
                            std::lock_guard<std::mutex> lk(g_lock);
                            appliedCfg = g_cfg;
                        }
                        cfg.displayMode = appliedCfg.displayMode;
                        cfg.displayPrimaryDisplayId = appliedCfg.displayPrimaryDisplayId;
                        cfg.displayArrangement = appliedCfg.displayArrangement;
                        cfg.displayResolution = appliedCfg.displayResolution;
                    }
                    {
                        std::lock_guard<std::mutex> lk(g_lock);
                        g_cfg = cfg;
                    }
                    ensureDisplayConfigDefaults(g_cfg);
                    g_clockDisplaySettings = clockDisplaySettingsFromConfig(g_cfg);
                    syncDesktopThemeFromConfig(g_cfg);
                    FocusIndicator::SetEnhancedFocusEnabled(g_cfg.enhancedFocusIndicator);
                    syncTaskbarPreferencesFromConfig();
                    g_cfg.taskbarPosition = taskbarPositionName(g_taskbarPosition);
                    g_backgroundScaleMode = WallpaperRegistry::NormalizeScaleModeOrDefault(g_cfg.backgroundScaleMode.empty() ? "fill" : g_cfg.backgroundScaleMode);
                    g_cfg.backgroundScaleMode = g_backgroundScaleMode;
                    Logger::write(LogLevel::Info, std::string("Desktop config reloaded for system icon visibility: Trash=") + (g_cfg.showDesktopTrash ? "true" : "false") +
                        " FileExplorer=" + ((g_cfg.showDesktopThisSystem || g_cfg.showDesktopFileManager) ? "true" : "false") +
                        " SystemSettings=" + (g_cfg.showDesktopSystemSettings ? "true" : "false") +
                        " FolderIconsSmall=" + (g_cfg.smallLiveDesktopFolderIcons ? "true" : "false") +
                        " AutoArrange=" + (g_cfg.autoArrangeDesktopIcons ? "true" : "false"));
                    const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                    Logger::write(LogLevel::Info, std::string("Desktop display layout summary: ") + desktop.summary() +
                        " persistedResolution=" + g_cfg.displayResolution +
                        " arrangement=" + (g_cfg.displayArrangement.empty() ? "(empty)" : g_cfg.displayArrangement));
                    refreshDesktopItems();
                    invalidate(0);
                } else {
                    Logger::write(LogLevel::Warn, "Desktop config reload requested but load failed: " + cfgErr);
                }
            } break;
            case MsgType::MT_InputMouse: {
                // Handle mouse input from kernel (bare-metal) or test harness
                // Format: <x>|<y>|<button>|<action>
                std::istringstream iss(s);
                std::string xStr, yStr, buttonStr, action;
                std::getline(iss, xStr, '|');
                std::getline(iss, yStr, '|');
                std::getline(iss, buttonStr, '|');
                std::getline(iss, action);
                
                try {
                    int mx = std::stoi(xStr);
                    int my = std::stoi(yStr);
                    int button = std::stoi(buttonStr);
                    const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                    const DisplayViewport viewport = hostedViewportForDesktop(desktop, hostedSurfaceWidth(), hostedSurfaceHeight());
                    mapHostedInputPointToVirtual(mx, my, desktop, viewport);
                    bool blockedByModal = false;
                    {
                        std::lock_guard<std::mutex> lk(g_lock);
                        blockedByModal = blockInputBehindModal(mx, my);
                    }
                    if (blockedByModal) {
                        invalidate(0);
                        break;
                    }
                    
                    // Handle based on button and action
                    // MC3: track held buttons so button-0 moves expose the
                    // active drag button(s); explicit button moves (e.g. the
                    // gui.mouse test harness sending "2 move") are forwarded
                    // directly. Existing down/up values are unchanged.
                    if (button == 1) { // Left button
                        if (action == "down") {
                            if (handleStartMenuLeftClick(mx, my)) {
                                break;
                            }
                            uint64_t ownerPid = 0;
                            uint64_t targetWindow = 0;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                WinInfo* hitWin = hitWindowAt(mx, my);
                                if (hitWin) {
                                    ownerPid = hitWin->ownerPid;
                                    targetWindow = hitWin->id;
                                } else {
                                    ownerPid = inputOwnerPid();
                                    targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                                }
                            }
                            handleMouse(mx, my, true, false);
                            { std::lock_guard<std::mutex> lk(g_lock); gxos::gui::pointerbuttons::OnDown(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonLeft); }
                            publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 1, "down", ownerPid, targetWindow), ownerPid);
                        } else if (action == "up") {
                            uint64_t ownerPid = 0;
                            uint64_t targetWindow = 0;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                ownerPid = inputOwnerPid();
                                targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                            }
                            handleMouse(mx, my, false, true);
                            { std::lock_guard<std::mutex> lk(g_lock); gxos::gui::pointerbuttons::OnUp(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonLeft); }
                            publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 1, "up", ownerPid, targetWindow), ownerPid);
                        } else if (action == "move") {
                            uint64_t ownerPid = 0;
                            uint64_t targetWindow = 0;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                WinInfo* hitWin = hitWindowAt(mx, my);
                                if (hitWin) {
                                    ownerPid = hitWin->ownerPid;
                                    targetWindow = hitWin->id;
                                } else {
                                    ownerPid = inputOwnerPid();
                                    targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                                }
                            }
                            handleMouse(mx, my, false, false);
                            publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 1, "move", ownerPid, targetWindow), ownerPid);
                        }
                    } else if (button == 0 && action.rfind("wheel:", 0) == 0) {
                        uint64_t ownerPid = 0;
                        uint64_t targetWindow = 0;
                        {
                            std::lock_guard<std::mutex> lk(g_lock);
                            WinInfo* hitWin = hitWindowAt(mx, my);
                            if (hitWin) {
                                ownerPid = hitWin->ownerPid;
                                targetWindow = hitWin->id;
                            } else {
                                ownerPid = inputOwnerPid();
                                targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                            }
                        }
                        if (targetWindow != 0) {
                            handleMouse(mx, my, false, false, &viewport);
                            publishOut(MsgType::MT_InputMouse,
                                Compositor::packMousePayloadForTarget(mx, my, 0, action, ownerPid, targetWindow),
                                ownerPid);
                        }
                    } else if (button == 2) { // Right button
                        if (action == "down") {
                            // Right-click handling - check if over a window
                            uint64_t ownerPid = 0;
                            uint64_t targetWindow = 0;
                            bool blockedRightClick = false;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                blockedRightClick = blockInputBehindModal(mx, my);
                                WinInfo* hitWin = hitWindowAt(mx, my);
                                if (hitWin) {
                                    if (g_modalWindow != 0 && hitWin->id != g_modalWindow) {
                                        blockedRightClick = true;
                                    }
                                    if (blockedRightClick) {
                                        targetWindow = 0;
                                    } else {
                                        ownerPid = hitWin->ownerPid;
                                        targetWindow = hitWin->id;
                                        // Set focus to the clicked window
                                        if (g_focus != hitWin->id) {
                                            g_focus = hitWin->id;
                                            auto it2 = std::find(g_z.begin(), g_z.end(), hitWin->id);
                                            if (it2 != g_z.end()) {
                                                g_z.erase(it2);
                                                g_z.push_back(hitWin->id);
                                            }
                                        }
                                    }
                                }
                            }
                            if (blockedRightClick) {
                                invalidate(0);
                                break;
                            }
                            
                            // If right-click is on a window, forward the event to the application
                            if (targetWindow != 0) {
                                { std::lock_guard<std::mutex> lk(g_lock); gxos::gui::pointerbuttons::OnDown(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonRight); }
                                publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 2, "down", ownerPid, targetWindow), ownerPid);
                                invalidate(0);
                            } else {
                                int hitIdx = HitTestDesktopIcon(mx, my);
                                if (hitIdx >= 0) {
                                    SelectDesktopIcon(hitIdx, false);
                                    Logger::write(LogLevel::Info, std::string("Desktop item context requested: ") + desktopLayoutKey(g_items[hitIdx]));
                                    RightClickMenu::ShowForDesktopItem(mx, my, hitIdx);
                                } else {
                                    // Desktop right-click - show desktop context menu
                                    RightClickMenu::Show(mx, my);
                                }
                                invalidate(0);
                            }
                        } else if (action == "up") {
                            uint64_t ownerPid = 0;
                            uint64_t targetWindow = 0;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                WinInfo* hitWin = hitWindowAt(mx, my);
                                if (hitWin) {
                                    ownerPid = hitWin->ownerPid;
                                    targetWindow = hitWin->id;
                                } else {
                                    ownerPid = inputOwnerPid();
                                    targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                                }
                            }
                            handleMouse(mx, my, false, true);
                            { std::lock_guard<std::mutex> lk(g_lock); gxos::gui::pointerbuttons::OnUp(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonRight); }
                            if (targetWindow != 0) {
                                publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 2, "up", ownerPid, targetWindow), ownerPid);
                            }
                            invalidate(0);
                        } else if (action == "move") {
                            uint64_t ownerPid = 0;
                            uint64_t targetWindow = 0;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                WinInfo* hitWin = hitWindowAt(mx, my);
                                if (hitWin) {
                                    ownerPid = hitWin->ownerPid;
                                    targetWindow = hitWin->id;
                                } else {
                                    ownerPid = inputOwnerPid();
                                    targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                                }
                            }
                            handleMouse(mx, my, false, false);
                            publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 2, "move", ownerPid, targetWindow), ownerPid);
                        }
                    } else if (button == 3) { // Middle button
                        if (action == "down" || action == "up" || action == "move") {
                            uint64_t ownerPid = 0;
                            uint64_t targetWindow = 0;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                WinInfo* hitWin = hitWindowAt(mx, my);
                                if (hitWin) {
                                    ownerPid = hitWin->ownerPid;
                                    targetWindow = hitWin->id;
                                } else {
                                    ownerPid = inputOwnerPid();
                                    targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                                }
                            }
                            if (action == "down") {
                                handleMouse(mx, my, true, false);
                                std::lock_guard<std::mutex> lk(g_lock);
                                gxos::gui::pointerbuttons::OnDown(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonMiddle);
                            } else if (action == "up") {
                                handleMouse(mx, my, false, true);
                                std::lock_guard<std::mutex> lk(g_lock);
                                gxos::gui::pointerbuttons::OnUp(g_pointerHeldMask, gxos::gui::pointerbuttons::kButtonMiddle);
                            } else {
                                handleMouse(mx, my, false, false);
                            }
                            publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, 3, action, ownerPid, targetWindow), ownerPid);
                        }
                    } else if (button == 0) { // Mouse move
                        if (action == "move") {
                            uint64_t ownerPid = 0;
                            uint64_t targetWindow = 0;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                WinInfo* hitWin = hitWindowAt(mx, my);
                                if (hitWin) {
                                    ownerPid = hitWin->ownerPid;
                                    targetWindow = hitWin->id;
                                } else {
                                    ownerPid = inputOwnerPid();
                                    targetWindow = g_modalWindow ? g_modalWindow : g_focus;
                                }
                            }
                            handleMouse(mx, my, false, false);
                            // Substitute the tracked held buttons so a
                            // button-0 synthetic move during a drag reaches
                            // the app with the correct button value.
                            int buttons[3];
                            int count = 0;
                            {
                                std::lock_guard<std::mutex> lk(g_lock);
                                count = gxos::gui::pointerbuttons::MoveButtonsForMask(g_pointerHeldMask, buttons, 3);
                            }
                            for (int i = 0; i < count; ++i) {
                                publishOut(MsgType::MT_InputMouse, Compositor::packMousePayloadForTarget(mx, my, buttons[i], "move", ownerPid, targetWindow), ownerPid);
                            }
                        }
                    }
                } catch (const std::exception& e) {
                    Logger::write(LogLevel::Error, std::string("Compositor: Failed to parse MT_InputMouse: ") + e.what());
                }
            } break;
            case MsgType::MT_InputKey: {
                // Handle keyboard input from kernel (bare-metal) or test harness
                // Formats: <keycode>|<action>|<modifiers> or
                // <windowId>|<keycode>|<action>|<modifiers>.
                std::vector<std::string> fields;
                std::istringstream iss(s);
                std::string field;
                while (std::getline(iss, field, '|')) fields.push_back(field);
                
                try {
                    const bool targeted = fields.size() >= 4;
                    if ((!targeted && fields.size() < 2) || (targeted && fields.size() < 4))
                        throw std::runtime_error("invalid key payload");
                    uint64_t targetWindow = 0;
                    const size_t keyIndex = targeted ? 1u : 0u;
                    const size_t actionIndex = targeted ? 2u : 1u;
                    const size_t modifierIndex = targeted ? 3u : 2u;
                    if (targeted) targetWindow = std::stoull(fields[0]);
                    const int keyCode = std::stoi(fields[keyIndex]);
                    const std::string& action = fields[actionIndex];
                    const std::string modifiers = fields.size() > modifierIndex ? fields[modifierIndex] : "0";
                    uint64_t ownerPid = 0;
                    {
                        std::lock_guard<std::mutex> lk(g_lock);
                        if (targeted) {
                            const auto target = g_windows.find(targetWindow);
                            if (target == g_windows.end() || target->second.minimized || target->second.tombstoned) {
                                Logger::write(LogLevel::Warn, "Compositor: targeted key window is unavailable: " + std::to_string(targetWindow));
                                break;
                            }
                            ownerPid = target->second.ownerPid;
                        } else {
                            ownerPid = inputOwnerPid( );
                        }
                    }
                    
                    // Forward to the explicit target when provided; the
                    // legacy form continues to use the compositor focus.
                    // MC3: preserve the validated target window as the
                    // trailing payload field (keyCode|action|modifiers|window,
                    // the same convention as mouse payloads). The runtime
                    // parser already accepts this form and attributes the
                    // event to the explicit window; without it every targeted
                    // key degrades to focus attribution and is dropped by
                    // apps whose window is not focused.
                    std::string forward = std::to_string(keyCode) + "|" + action + "|" + modifiers;
                    if (targeted && targetWindow != 0) forward += "|" + std::to_string(targetWindow);
                    publishOut(MsgType::MT_InputKey, forward, ownerPid);
                } catch (const std::exception& e) {
                    Logger::write(LogLevel::Error, std::string("Compositor: Failed to parse MT_InputKey: ") + e.what());
                }
            } break;
            default: break;
            }
        }

        void Compositor::drawAll( ) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            requestRepaint( );
#else
            if (g_needsRedraw) {
                renderToFramebuffer();
            }
#endif
        }
        void Compositor::pumpEvents( ) {
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            hostedFreezeDiagnosticsOnPump( );
            // Do not let a continuously invalidated hosted window starve IPC.
            // Dispatch a bounded batch, then return to gui.input so frame
            // replacement and synchronization messages can make progress.
            constexpr int kHostedMessagePumpBudget = 32;
            MSG msg;
            int pumped = 0;
            while (pumped < kHostedMessagePumpBudget && PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
                ++pumped;
                if (msg.message == WM_QUIT) break;
            }
#else
            // On bare-metal, we don't have a native event pump
            // Events come through IPC from the kernel input subsystem
            // Trigger a redraw if needed
            if (g_needsRedraw) {
                renderToFramebuffer();
            }
#endif
            bool hasAnimatedImage = false;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                for (const auto& window : g_windows) {
                    for (const auto& image : window.second.images) {
                        if (!image.frames.empty()) {
                            hasAnimatedImage = true;
                            break;
                        }
                    }
                    if (hasAnimatedImage) break;
                }
            }
            if (hasAnimatedImage) requestRepaint();
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            hostedFreezeDiagnosticsLogHeartbeat("pumpEvents");
#endif
        }

        int Compositor::main(int argc, char** argv) {
            Logger::write(LogLevel::Info, "Compositor service started (native window)");
            ipc::Bus::ensure(kGuiChanIn);
            ipc::Bus::ensure(kGuiSyncChanIn);
            ipc::Bus::ensure(kGuiChanOut);
            if (hostedSyntheticDualMonitorEnabled()) {
                Logger::write(
                    LogLevel::Info,
                    std::string("[hosted-dual-window] env GXOS_SYNTHETIC_DUAL_MONITOR=")
                        + hostedDualWindowEnvValue("GXOS_SYNTHETIC_DUAL_MONITOR")
                        + " GXOS_SYNTHETIC_DUAL_WINDOW_OUTPUT=" + hostedDualWindowEnvValue("GXOS_SYNTHETIC_DUAL_WINDOW_OUTPUT")
                        + " parsedDualWindowOutput=" + hostedBoolText(hostedSyntheticDualWindowOutputEnabled()));
                Logger::write(LogLevel::Info, std::string("Compositor synthetic dual-monitor mode enabled via GXOS_SYNTHETIC_DUAL_MONITOR=1; dualWindowOutput=") + (hostedSyntheticDualWindowOutputEnabled() ? "true" : "false"));
                if (hostedSyntheticDualWindowOutputEnabled()) {
                    Logger::write(LogLevel::Info, "Compositor dual-window output enabled via GXOS_SYNTHETIC_DUAL_WINDOW_OUTPUT=1");
                }
            }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            initWindow( );
#endif
            initVideoBackend( );
            DesktopConfigData cfg;
            std::string cfgErr;
            bool cfgOk = DesktopConfig::Load("desktop.json", cfg, cfgErr);
            DisplayOptionsStoreData displayStore;
            std::string displayErr;
            const bool displayOk = loadDisplayOptionsStore(displayStore, displayErr);
            if (displayOk) {
                applyDisplayOptionsToDesktopConfig(displayStore, cfg);
            }
            g_cfg = cfg;
            ensureDisplayConfigDefaults(g_cfg);
            g_clockDisplaySettings = clockDisplaySettingsFromConfig(g_cfg);
            Logger::write(LogLevel::Info, std::string("Compositor DesktopConfig loaded=") + (cfgOk ? "true" : "false") + " err=" + cfgErr);
            Logger::write(LogLevel::Info, std::string("Compositor display options store loaded=") + (displayOk ? "true" : "false") + " err=" + displayErr);
            syncDesktopThemeFromConfig(g_cfg);
            FocusIndicator::SetEnhancedFocusEnabled(g_cfg.enhancedFocusIndicator);
            syncTaskbarPreferencesFromConfig();
            g_cfg.taskbarPosition = taskbarPositionName(g_taskbarPosition);
            Logger::write(LogLevel::Info, std::string("Compositor taskbar position=") + g_cfg.taskbarPosition);
            std::string configuredScale = g_cfg.backgroundScaleMode.empty() ? "fill" : g_cfg.backgroundScaleMode;
            g_backgroundScaleMode = WallpaperRegistry::NormalizeScaleModeOrDefault(configuredScale);
            if (configuredScale != g_backgroundScaleMode) {
                Logger::write(LogLevel::Warn, std::string("Compositor unsupported background scale mode '") + configuredScale + "', falling back to fill");
            }
            g_cfg.backgroundScaleMode = g_backgroundScaleMode;
            Logger::write(LogLevel::Info, std::string("Compositor background scale mode=") + g_backgroundScaleMode);
            const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
            Logger::write(LogLevel::Info, std::string("Compositor display layout summary: ") + desktop.detailedSummary() +
                " persistedResolution=" + g_cfg.displayResolution +
                " arrangement=" + (g_cfg.displayArrangement.empty() ? "(empty)" : g_cfg.displayArrangement));
            if (hostedSyntheticDualMonitorEnabled()) {
                Logger::write(LogLevel::Info, std::string("[hosted-dual-window] layout ") + displayLayoutDiagnostic());
            }
            ensureHostedSecondaryWindow(desktop);
            logCompositorList("config pinned before merge", g_cfg.pinned);
            logCompositorList("config recent before merge", g_cfg.recent);
            for (const auto& pinned : DesktopService::GetPinned()) {
                Logger::write(LogLevel::Info, std::string("Compositor DesktopService pin considered: ") + pinned.name);
                mergeVisibleAppEntry(g_cfg.pinned, pinned.name, "DesktopService pin", true);
            }
            for (const auto& app : DesktopService::GetAppModelDemoApps()) {
                Logger::write(LogLevel::Info, std::string("Compositor app-model app considered: ") + app.displayName + " id=" + app.id + " source=" + app.source);
                mergeVisibleAppEntry(g_cfg.pinned, app.displayName, "AppModel registry", true);
            }
            if (hasListItem(g_cfg.pinned, "AppModel") && !hasEquivalentListItem(g_cfg.pinned, "App Model Demo")) {
                Logger::write(LogLevel::Info, "Compositor replacing legacy AppModel pin with App Model Demo alias");
                for (auto& pinned : g_cfg.pinned) if (pinned == "AppModel") pinned = "App Model Demo";
            }
            logCompositorList("config pinned after merge", g_cfg.pinned);
            logCompositorList("config recent after merge", g_cfg.recent);
            refreshDesktopItems( ); // Populate g_items from desktop config and launch metadata
            refreshAllProgramsList( ); // Populate sorted all programs list
            if (cfgOk) {
                const std::string savedWallpaperId = cfg.wallpaperId;
                const std::string savedWallpaperPath = cfg.wallpaperPath;
                const std::string resolvedWallpaperId = !savedWallpaperId.empty()
                    ? BackgroundStore::ResolveIdOrDefault(savedWallpaperId)
                    : std::string();
                if (!savedWallpaperId.empty()) loadWallpaper(resolvedWallpaperId);
                else if (!savedWallpaperPath.empty()) loadWallpaper(savedWallpaperPath);
                else loadWallpaper(WallpaperRegistry::DefaultBackground().id);
                if (!savedWallpaperId.empty() && resolvedWallpaperId != savedWallpaperId) {
                    Logger::write(LogLevel::Warn, "Compositor persisted wallpaper ID no longer resolves; writing default fallback id=" + resolvedWallpaperId);
                    g_cfg.wallpaperId = resolvedWallpaperId;
                    const BackgroundEntry* fallbackEntry = BackgroundStore::FindById(resolvedWallpaperId);
                    g_cfg.wallpaperPath = fallbackEntry && fallbackEntry->kind == BackgroundKind::Image ? fallbackEntry->fullImagePath : std::string();
                    DisplayOptionsStoreData fallbackStore = displayOptionsFromDesktopConfig(g_cfg);
                    std::string fallbackStoreError;
                    if (!DisplayOptionsStore::Save("display-options.cfg", fallbackStore, fallbackStoreError)) {
                        Logger::write(LogLevel::Warn, "Compositor fallback selection store write failed: " + fallbackStoreError);
                    }
                    saveDesktopConfig();
                } else {
                    // Keep the persisted selection intact instead of writing back any
                    // fallback image that may have been used for rendering.
                    g_cfg.wallpaperId = savedWallpaperId;
                    g_cfg.wallpaperPath = savedWallpaperPath;
                }
                g_cfg.backgroundScaleMode = g_backgroundScaleMode;
            } else {
                loadWallpaper(WallpaperRegistry::DefaultBackground().id);
                g_cfg.backgroundScaleMode = g_backgroundScaleMode;
            }

            bool legacyLoaded = false; if (!cfgOk || cfg.windows.empty( )) {
                std::vector<SavedWindow> sw; std::string err; if (DesktopState::Load("desktop.state", sw, err)) {
                    const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
                    const DisplayViewport viewport = hostedViewportForDesktop(desktop, hostedSurfaceWidth(), hostedSurfaceHeight());
                    std::lock_guard<std::mutex> lk(g_lock);
                    g_windows.clear( );
                    g_z.clear( );
                    g_focus = 0;
                    std::sort(sw.begin( ), sw.end( ), [] (const SavedWindow& a, const SavedWindow& b) { return a.z < b.z; });
                    for (auto& w : sw) {
                        uint64_t id = s_nextWinId.fetch_add(1);
                        WinInfo wi{};
                        wi.id = id;
                        wi.title = w.title;
                        wi.minimized = w.minimized;
                        wi.maximized = w.maximized;
                        wi.dirty = true;
                        wi.snapState = w.snap;
                        wi.visible = true;
                        wi.modal = isDialogTitle(wi.title);
                        wi.ownerPid = 0;
                        wi.prevX = w.restoreX;
                        wi.prevY = w.restoreY;
                        wi.prevW = w.restoreW;
                        wi.prevH = w.restoreH;
                        applyLoadedWindowGeometry(wi, w, desktop, viewport);
                        g_windows[id] = wi;
                        logWindowPlacementIfOutsidePrimary(desktop, wi, "legacy-state-load");
                        g_z.push_back(id);
                        if (w.focused && !wi.minimized) g_focus = id;
                    }
                    legacyLoaded = true;
                }
            }
            
#if !defined(_WIN32)
            // On bare-metal, trigger initial render
            g_needsRedraw = true;
            renderToFramebuffer();
#endif
            
            const auto popNextHostedMessage = [&](ipc::Message& message, uint64_t timeoutMs) {
                return ipc::Bus::pop(kGuiSyncChanIn, message, 0) ||
                    ipc::Bus::popType(kGuiChanIn, static_cast<uint32_t>(MsgType::MT_InputKey), message, 0) ||
                    ipc::Bus::popType(kGuiChanIn, static_cast<uint32_t>(MsgType::MT_Activate), message, 0) ||
                    ipc::Bus::popType(kGuiChanIn, static_cast<uint32_t>(MsgType::MT_Close), message, 0) ||
                    ipc::Bus::popType(kGuiChanIn, static_cast<uint32_t>(MsgType::MT_FramePresent), message, 0) ||
                    ipc::Bus::pop(kGuiChanIn, message, timeoutMs);
            };
            constexpr uint32_t kHostedIpcMessageBatchBudget = 64;
            bool running = true;
            while (running) {
                uint32_t handled = 0;
                while (handled < kHostedIpcMessageBatchBudget) {
                    ipc::Message m;
                    if (!popNextHostedMessage(m, handled == 0 ? 30 : 0)) break;
                    ++handled;
                    if (m.type == (uint32_t)MsgType::MT_Ping && m.data.size( ) == 3 && std::string(m.data.begin( ), m.data.end( )) == "bye") {
                        running = false;
                        break;
                    }
                    const uint64_t msgStartMs = nowMs( );
                    hostedFreezeDiagnosticsOnMessageBegin(m.type);
                    handleMessage(m);
                    hostedFreezeDiagnosticsOnMessageEnd(nowMs( ) - msgStartMs);
                }
                pumpEvents( );
            }
            { std::lock_guard<std::mutex> lk(g_lock); for (const auto& kv : g_windows) persistNormalBounds(kv.second); }
            DesktopConfigData outCfg = g_cfg; { std::lock_guard<std::mutex> lk(g_lock); outCfg.windows.clear( ); for (size_t i = 0; i < g_z.size( ); ++i) { uint64_t id = g_z[i]; auto it = g_windows.find(id); if (it == g_windows.end( )) continue; const WinInfo& w = it->second; DesktopWindowRec rec; rec.id = w.id; rec.title = w.title; rec.x = w.x; rec.y = w.y; rec.w = w.w; rec.h = w.h; rec.minimized = w.minimized; rec.maximized = w.maximized; rec.z = (int)i; rec.focused = (g_focus == w.id); rec.snap = w.snapState; rec.restoreX = w.prevX; rec.restoreY = w.prevY; rec.restoreW = w.prevW; rec.restoreH = w.prevH; outCfg.windows.push_back(rec); } }
            ensureDisplayConfigDefaults(outCfg);
            std::string cerr; DesktopConfig::Save("desktop.json", outCfg, cerr); DisplayOptionsStoreData shutdownDisplayStore = displayOptionsFromDesktopConfig(outCfg); std::string shutdownDisplayErr; DisplayOptionsStore::Save("display-options.cfg", shutdownDisplayStore, shutdownDisplayErr); if (!legacyLoaded) { std::vector<SavedWindow> sw; { std::lock_guard<std::mutex> lk(g_lock); for (auto& kv : g_windows) { sw.push_back(SavedWindow{ kv.second.id, kv.second.title, kv.second.x, kv.second.y, kv.second.w, kv.second.h, kv.second.minimized, kv.second.maximized, 0, false, kv.second.snapState, kv.second.prevX, kv.second.prevY, kv.second.prevW, kv.second.prevH }); } } std::string err; DesktopState::Save("desktop.state", sw, err); }
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
            shutdownWindow( );
#endif
            Logger::write(LogLevel::Info, "Compositor service stopping"); return 0;
        }
        std::vector<WindowDebugInfo> Compositor::debugWindowsSnapshot()
        {
            std::vector<WindowDebugInfo> out;
            std::lock_guard<std::mutex> lk(g_lock);
            out.reserve(g_z.size());
            for (uint64_t id : g_z) {
                auto it = g_windows.find(id);
                if (it == g_windows.end()) continue;
                const WinInfo& w = it->second;
                WindowDebugInfo info;
                info.id = w.id;
                info.ownerPid = w.ownerPid;
                info.title = w.title;
                info.x = w.x;
                info.y = w.y;
                info.w = w.w;
                info.h = w.h;
                info.widgetCount = static_cast<int>(w.widgets.size());
                info.widgetIconCount = 0;
                for (const Widget& widget : w.widgets) {
                    if (widget.icon.status == ImageLoadStatus::Ok) ++info.widgetIconCount;
                }
                info.minimized = w.minimized;
                info.visible = w.visible && !w.tombstoned;
                out.push_back(info);
            }
            return out;
        }

        std::string Compositor::displayLayoutDiagnostic()
        {
            std::lock_guard<std::mutex> lk(g_lock);
            const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
            const DisplayRenderTarget activeTarget = hostedRenderTargetForDesktop(desktop, hostedSurfaceWidth(), hostedSurfaceHeight());
            const DisplayViewport viewport = activeTarget.viewportDescriptor();
            const std::vector<DisplayRenderTarget> renderTargets = hostedRenderTargetsForDesktop(desktop, hostedSurfaceWidth(), hostedSurfaceHeight());
            const bool dualWindowOutput = syntheticExtendModeActive(desktop) && hostedSyntheticDualWindowOutputEnabled();
            const bool syntheticExtend = syntheticExtendModeActive(desktop);
            const bool taskbarPrimaryOnly = true;
            const bool taskbarVisible = hostedPrimaryTaskbarVisibleInViewport(desktop, viewport);
            const DisplayRect taskbarRect = taskbarReservationDisplayRect(desktop);
            const DisplayMonitorDescriptor* activeMonitor = desktop.activeViewportMonitor(viewport);
            const DisplayMonitorDescriptor* primaryMonitor = desktop.primaryMonitor();
            const DisplayRect activeMonitorBounds = activeMonitor ? desktop.monitorBounds(*activeMonitor) : DisplayRect{ desktop.left, desktop.top, desktop.right, desktop.bottom };
            const DisplayRect activeMonitorWorkArea = activeMonitor
                ? desktop.monitorWorkArea(*activeMonitor, taskbarRect, syntheticExtend, taskbarPrimaryOnly)
                : activeMonitorBounds;
            const DisplayRect primaryMonitorWorkArea = desktop.primaryMonitorWorkArea(taskbarRect, syntheticExtend, taskbarPrimaryOnly);
            std::ostringstream oss;
            oss << "syntheticDualMonitor=" << (hostedSyntheticDualMonitorEnabled() ? "true" : "false")
                << " dualWindowOutput=" << (dualWindowOutput ? "true" : "false")
                << " presentationMode=" << hostedPresentationModeName(desktop)
                << " framebuffer=" << (g_videoBackend ? (std::to_string(g_videoBackend->getWidth()) + "x" + std::to_string(g_videoBackend->getHeight())) : std::string("unavailable"))
                << " activeViewportIndex=" << viewport.index
                << " activeViewportOrigin=" << viewport.originX << "," << viewport.originY
                << " activeViewportSize=" << viewport.width << "x" << viewport.height
                << " activeMonitorId=" << (activeMonitor ? activeMonitor->id : std::string("(none)"))
                << " activeMonitorName=" << (activeMonitor && !activeMonitor->name.empty() ? activeMonitor->name : std::string("(none)"))
                << " primaryMonitorId=" << (primaryMonitor ? primaryMonitor->id : std::string("(none)"))
                << " primaryMonitorName=" << (primaryMonitor && !primaryMonitor->name.empty() ? primaryMonitor->name : std::string("(none)"))
                << " activeBounds=" << activeMonitorBounds.summary()
                << " activeWork=" << activeMonitorWorkArea.summary()
                << " primaryWork=" << primaryMonitorWorkArea.summary()
                << " taskbarPrimaryOnly=" << (taskbarPrimaryOnly ? "true" : "false")
                << " taskbarVisible=" << (taskbarVisible ? "true" : "false")
                << " virtualMouse=" << g_virtualMouseX << "," << g_virtualMouseY
                << " mouseVisibleInViewport=" << (viewport.containsVirtualPoint(g_virtualMouseX, g_virtualMouseY) ? "true" : "false")
                << " " << displayRenderTargetsSummary(renderTargets)
                << " virtualDesktop=" << desktop.width() << 'x' << desktop.height()
                << " bounds=" << desktop.left << "," << desktop.top << "-" << desktop.right << "," << desktop.bottom
                << " monitors=[" << desktop.monitorRectString() << "]";
            return oss.str();
        }

        std::string Compositor::displayViewportDiagnostic()
        {
            std::lock_guard<std::mutex> lk(g_lock);
            const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
            const DisplayRenderTarget activeTarget = hostedRenderTargetForDesktop(desktop, hostedSurfaceWidth(), hostedSurfaceHeight());
            const DisplayViewport viewport = activeTarget.viewportDescriptor();
            const std::vector<DisplayRenderTarget> renderTargets = hostedRenderTargetsForDesktop(desktop, hostedSurfaceWidth(), hostedSurfaceHeight());
            const bool dualWindowOutput = syntheticExtendModeActive(desktop) && hostedSyntheticDualWindowOutputEnabled();
            const bool syntheticExtend = syntheticExtendModeActive(desktop);
            const bool taskbarPrimaryOnly = true;
            const bool taskbarVisible = hostedPrimaryTaskbarVisibleInViewport(desktop, viewport);
            const DisplayRect taskbarRect = taskbarReservationDisplayRect(desktop);
            const DisplayMonitorDescriptor* activeMonitor = desktop.activeViewportMonitor(viewport);
            const DisplayMonitorDescriptor* primaryMonitor = desktop.primaryMonitor();
            const DisplayRect activeMonitorBounds = activeMonitor ? desktop.monitorBounds(*activeMonitor) : DisplayRect{ desktop.left, desktop.top, desktop.right, desktop.bottom };
            const DisplayRect activeMonitorWorkArea = activeMonitor
                ? desktop.monitorWorkArea(*activeMonitor, taskbarRect, syntheticExtend, taskbarPrimaryOnly)
                : activeMonitorBounds;
            const DisplayRect primaryMonitorWorkArea = desktop.primaryMonitorWorkArea(taskbarRect, syntheticExtend, taskbarPrimaryOnly);
            std::ostringstream oss;
            oss << "syntheticDualMonitor=" << (hostedSyntheticDualMonitorEnabled() ? "true" : "false")
                << " dualWindowOutput=" << (dualWindowOutput ? "true" : "false")
                << " viewportSwitch=" << (dualWindowOutput ? "unnecessary" : (hostedSyntheticDualMonitorEnabled() ? "available" : "unavailable"))
                << " activeViewportIndex=" << viewport.index
                << " activeViewportOrigin=" << viewport.originX << "," << viewport.originY
                << " activeViewportSize=" << viewport.width << "x" << viewport.height
                << " activeMonitorId=" << (activeMonitor ? activeMonitor->id : std::string("(none)"))
                << " activeMonitorName=" << (activeMonitor && !activeMonitor->name.empty() ? activeMonitor->name : std::string("(none)"))
                << " primaryMonitorId=" << (primaryMonitor ? primaryMonitor->id : std::string("(none)"))
                << " primaryMonitorName=" << (primaryMonitor && !primaryMonitor->name.empty() ? primaryMonitor->name : std::string("(none)"))
                << " activeWork=" << activeMonitorWorkArea.summary()
                << " primaryWork=" << primaryMonitorWorkArea.summary()
                << " taskbarPrimaryOnly=" << (taskbarPrimaryOnly ? "true" : "false")
                << " taskbarVisible=" << (taskbarVisible ? "true" : "false")
                << " virtualMouse=" << g_virtualMouseX << "," << g_virtualMouseY
                << " mouseVisibleInViewport=" << (viewport.containsVirtualPoint(g_virtualMouseX, g_virtualMouseY) ? "true" : "false")
                << " " << displayRenderTargetsSummary(renderTargets)
                << " virtualDesktop=" << desktop.width() << 'x' << desktop.height()
                << " bounds=" << desktop.left << "," << desktop.top << "-" << desktop.right << "," << desktop.bottom
                << " monitors=[" << desktop.monitorRectString() << "]";
            return oss.str();
        }

        DetectedDisplayInventory Compositor::detectedDisplayInventory()
        {
            std::lock_guard<std::mutex> stateLock(g_displayConfigurationMutex);
            if (g_hasVirtioGpuDisplayInventory) {
                return g_virtioGpuDisplayInventory;
            }
            DesktopConfigData cfg;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                cfg = g_cfg;
            }
            return buildDefaultDetectedDisplayInventory(cfg);
        }

        ActiveDisplayConfiguration Compositor::activeDisplayConfiguration()
        {
            std::lock_guard<std::mutex> stateLock(g_displayConfigurationMutex);
            if (g_activeDisplayConfiguration.valid()) {
                return g_activeDisplayConfiguration;
            }

            DesktopConfigData cfg;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                cfg = g_cfg;
            }
            const DetectedDisplayInventory inventory = g_hasVirtioGpuDisplayInventory
                ? g_virtioGpuDisplayInventory
                : buildDefaultDetectedDisplayInventory(cfg);
            const RequestedDisplayConfiguration requested = requestedDisplayConfigurationFromConfig(cfg);
            std::string reason;
            ActiveDisplayConfiguration active = buildActiveDisplayConfiguration(inventory, requested, reason);
            if (!active.valid()) {
                Logger::write(LogLevel::Warn, "Active display configuration unavailable: " + reason);
            }
            return active;
        }

        bool Compositor::forceDisplayValidationFrame()
        {
            const ActiveDisplayConfiguration active = activeDisplayConfiguration();
            if (!active.valid()) {
                return false;
            }
            requestRepaint();
            return true;
        }

        void Compositor::injectDisplayConfigurationValidationFailureOnce()
        {
            // This hook is only reachable through the typed service's QEMU
            // gate.  It is consumed exactly once by the next transaction.
            g_displayConfigurationInjectedFailureOnce.store(true, std::memory_order_release);
        }

        void Compositor::setVirtioGpuDisplayInventory(const DetectedDisplayInventory& inventory)
        {
            std::lock_guard<std::mutex> stateLock(g_displayConfigurationMutex);
            g_virtioGpuDisplayInventory = inventory;
            g_hasVirtioGpuDisplayInventory = inventory.backend == "virtio-gpu"
                && inventory.qemuOnly
                && inventory.backendGateActive;
            Logger::write(LogLevel::Info,
                std::string("Detected display inventory updated backend=") + inventory.backend
                + " outputs=" + std::to_string(inventory.detectedOutputCount())
                + " operational=" + std::to_string(inventory.operationalOutputCount())
                + " connectorEnabled=" + std::to_string(inventory.connectorEnabledCount())
                + " presentationConfirmed=" + std::to_string(inventory.presentationConfirmedCount()));
        }

        DisplayApplyResult Compositor::applyDisplayConfiguration(
            const RequestedDisplayConfiguration& requested,
            bool commitPersistence,
            const std::string& persistencePath)
        {
            // REAL HARDWARE GPU/MMIO ENABLEMENT IS MULE TERRITORY AND REQUIRES A SEPARATE SAFETY CHECKPOINT.
            DisplayApplyResult result;
            result.finalResult = "failed";
            g_displayReconfigurationRequested.store(true, std::memory_order_release);
            std::unique_lock<std::mutex> transactionLock(g_displayConfigurationMutex, std::defer_lock);
            if (!transactionLock.try_lock()) {
                result.reason = "Backend busy";
                g_displayReconfigurationRequested.store(false, std::memory_order_release);
                Logger::write(LogLevel::Warn, "Display configuration apply: result=failed reason=Backend busy rollback=no");
                return result;
            }
            if (g_displayReconfigurationInProgress.exchange(true, std::memory_order_acq_rel)) {
                result.reason = "Backend busy";
                result.finalResult = "failed";
                g_displayReconfigurationRequested.store(false, std::memory_order_release);
                return result;
            }

            DesktopConfigData oldConfig;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                oldConfig = g_cfg;
            }

            g_displayReconfigurationState = DisplayReconfigurationState{};
            g_displayReconfigurationState.reconfigurationRequested = true;
            g_displayReconfigurationState.reconfigurationInProgress = true;
            g_displayReconfigurationState.requestedConfiguration = requested;
            g_displayReconfigurationState.oldConfiguration = g_activeDisplayConfiguration;

            const DetectedDisplayInventory inventory = g_hasVirtioGpuDisplayInventory
                ? g_virtioGpuDisplayInventory
                : buildDefaultDetectedDisplayInventory(oldConfig);
            bool reconciled = false;
            const RequestedDisplayConfiguration reconciledRequest =
                reconcileRequestedDisplayConfiguration(requested, inventory, &reconciled);
            result.reconciliationOccurred = reconciled;
            Logger::write(LogLevel::Info, "Display configuration request: " + reconciledRequest.summary());

            g_presentationPaused.store(true, std::memory_order_release);
            result.presentationPaused = true;
            g_displayReconfigurationState.presentationPaused = true;
            bool presentationIdle = false;
            for (int attempt = 0; attempt < 32; ++attempt) {
                if (!g_presentationBusy.load(std::memory_order_acquire)) {
                    presentationIdle = true;
                    break;
                }
                std::this_thread::yield();
            }
            result.presentationIdle = presentationIdle;
            if (!presentationIdle) {
                result.reason = "Backend busy";
                g_displayReconfigurationState.finalResult = result;
                g_displayReconfigurationState.presentationPaused = false;
                g_displayReconfigurationState.reconfigurationInProgress = false;
                g_displayReconfigurationState.reconfigurationRequested = false;
                g_presentationPaused.store(false, std::memory_order_release);
                g_displayReconfigurationInProgress.store(false, std::memory_order_release);
                g_displayReconfigurationRequested.store(false, std::memory_order_release);
                Logger::write(LogLevel::Warn, "Display configuration apply: result=failed reason=Backend busy rollback=no");
                return result;
            }

            if (g_displayConfigurationInjectedFailureOnce.exchange(false, std::memory_order_acq_rel)) {
                // QEMU-only, one-shot proof hook: fail after presentation has
                // paused but before the candidate configuration is committed.
                // Restore the last stable snapshots and exercise the normal
                // resume path without resetting the virtio-gpu device.
                result.rollbackAttempted = true;
                ActiveDisplayConfiguration restored = g_displayReconfigurationState.oldConfiguration;
                if (!restored.valid()) {
                    std::string restoreReason;
                    restored = buildActiveDisplayConfiguration(
                        inventory,
                        requestedDisplayConfigurationFromConfig(oldConfig),
                        restoreReason);
                }
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    g_cfg = oldConfig;
#if !defined(_WIN32) || defined(GXOS_BARE_METAL)
                    g_needsRedraw = true;
#endif
                }
                g_activeDisplayConfiguration = restored;
                g_displayReconfigurationState.appliedConfiguration = restored;
                result.rollbackSucceeded = restored.valid();
                g_displayReconfigurationState.rollbackAttempted = true;
                g_displayReconfigurationState.rollbackSucceeded = result.rollbackSucceeded;
                result.validationFrameResult = false;
                result.reason = "injected-validation-failure";
                result.finalResult = "failed";
                requestRepaint();
                g_displayReconfigurationState.finalResult = result;
                g_presentationPaused.store(false, std::memory_order_release);
                g_displayReconfigurationState.presentationPaused = false;
                g_displayReconfigurationState.reconfigurationInProgress = false;
                g_displayReconfigurationState.reconfigurationRequested = false;
                g_displayReconfigurationInProgress.store(false, std::memory_order_release);
                g_displayReconfigurationRequested.store(false, std::memory_order_release);
                Logger::write(LogLevel::Warn,
                    "Display configuration apply: request failure injected after pause rollback=" +
                    std::string(result.rollbackSucceeded ? "success" : "failed"));
                return result;
            }

            std::string buildReason;
            const ActiveDisplayConfiguration nextActive =
                buildActiveDisplayConfiguration(inventory, reconciledRequest, buildReason);
            if (!nextActive.valid()) {
                result.reason = buildReason.empty() ? "validation failed" : buildReason;
                result.validationPassed = false;
                g_displayReconfigurationState.finalResult = result;
                g_displayReconfigurationState.presentationPaused = false;
                g_displayReconfigurationState.reconfigurationInProgress = false;
                g_displayReconfigurationState.reconfigurationRequested = false;
                g_presentationPaused.store(false, std::memory_order_release);
                g_displayReconfigurationInProgress.store(false, std::memory_order_release);
                g_displayReconfigurationRequested.store(false, std::memory_order_release);
                Logger::write(LogLevel::Warn, "Display configuration apply: result=failed reason=" + result.reason + " rollback=no");
                return result;
            }
            result.validationPassed = true;

            DesktopConfigData nextConfig = oldConfig;
            applyActiveDisplayConfigurationToDesktopConfig(nextActive, nextConfig);
            const DisplayVirtualDesktop nextDesktop = nextActive.virtualDesktop;
            {
                std::lock_guard<std::mutex> lk(g_lock);
                for (auto& kv : g_windows) {
                    WinInfo& window = kv.second;
                    const DisplayRect bounds = desktopBoundsRect(nextDesktop);
                    DisplayRect current{ window.x, window.y, window.x + std::max(1, window.w), window.y + std::max(1, window.h) };
                    if (displayRectIntersectionArea(current, bounds) == 0) {
                        const DisplayRect primary = nextDesktop.primaryMonitorBounds();
                        window.x = primary.left;
                        window.y = primary.top;
                    } else {
                        current = clampRectToBounds(current, bounds);
                        window.x = current.left;
                        window.y = current.top;
                        window.w = std::max(1, current.width());
                        window.h = std::max(1, current.height());
                    }
                    if (window.prevW > 0 && window.prevH > 0) {
                        const DisplayRect restore = clampRectToBounds(
                            DisplayRect{ window.prevX, window.prevY, window.prevX + window.prevW, window.prevY + window.prevH },
                            bounds);
                        window.prevX = restore.left;
                        window.prevY = restore.top;
                        window.prevW = std::max(1, restore.width());
                        window.prevH = std::max(1, restore.height());
                    }
                    window.dirty = true;
                }
                if (nextActive.mode == DisplayModeKind::Mirror && g_dragActive) {
                    g_dragActive = false;
                    g_dragPending = false;
                    g_dragWin = 0;
                    g_dragPendingWin = 0;
                    Logger::write(LogLevel::Info, "Display configuration corrected cursor/capture state for Mirror bounds");
                }
                g_cfg = nextConfig;
#if !defined(_WIN32) || defined(GXOS_BARE_METAL)
                g_needsRedraw = true;
#endif
            }
            g_activeDisplayConfiguration = nextActive;
            g_displayReconfigurationState.appliedConfiguration = nextActive;
            result.targetsRebuilt = !nextActive.renderTargets.empty();
            requestRepaint();
            result.validationFrameResult = nextActive.valid() && result.targetsRebuilt;
            g_displayReconfigurationState.validationFrameResult = result.validationFrameResult;

            if (!result.validationFrameResult) {
                result.rollbackAttempted = true;
                {
                    std::lock_guard<std::mutex> lk(g_lock);
                    g_cfg = oldConfig;
#if !defined(_WIN32) || defined(GXOS_BARE_METAL)
                    g_needsRedraw = true;
#endif
                }
                g_activeDisplayConfiguration = ActiveDisplayConfiguration{};
                result.rollbackSucceeded = true;
                g_displayReconfigurationState.rollbackAttempted = true;
                g_displayReconfigurationState.rollbackSucceeded = true;
                result.reason = "validation frame failed";
                result.finalResult = "failed";
                requestRepaint();
            } else if (commitPersistence) {
                DisplayOptionsStoreData store;
                std::string loadError;
                DisplayOptionsStore::Load(persistencePath, store, loadError);
                store.displayMode = displayModeName(nextActive.mode);
                store.displayPrimaryDisplayId = nextActive.primaryOutputId;
                store.displayArrangement = nextConfig.displayArrangement;
                store.displayResolution = nextConfig.displayResolution;
                std::string saveError;
                if (!DisplayOptionsStore::Save(persistencePath, store, saveError)) {
                    result.rollbackAttempted = true;
                    {
                        std::lock_guard<std::mutex> lk(g_lock);
                        g_cfg = oldConfig;
#if !defined(_WIN32) || defined(GXOS_BARE_METAL)
                        g_needsRedraw = true;
#endif
                    }
                    g_activeDisplayConfiguration = ActiveDisplayConfiguration{};
                    result.rollbackSucceeded = true;
                    g_displayReconfigurationState.rollbackAttempted = true;
                    g_displayReconfigurationState.rollbackSucceeded = true;
                    result.reason = "persistence commit failed: " + saveError;
                    result.validationFrameResult = false;
                    result.finalResult = "failed";
                    requestRepaint();
                } else {
                    result.persistenceCommitted = true;
                }
            }

            if (result.validationFrameResult && !result.rollbackAttempted) {
                result.success = true;
                result.finalResult = "success";
                Logger::write(LogLevel::Info,
                    "Display configuration apply: " + result.summary() + "\nActive display configuration: " + nextActive.summary());
            } else {
                Logger::write(LogLevel::Warn,
                    "Display configuration apply: " + result.summary());
            }
            g_displayReconfigurationState.finalResult = result;
            g_presentationPaused.store(false, std::memory_order_release);
            g_displayReconfigurationState.presentationPaused = false;
            g_displayReconfigurationState.reconfigurationInProgress = false;
            g_displayReconfigurationState.reconfigurationRequested = false;
            g_displayReconfigurationInProgress.store(false, std::memory_order_release);
            g_displayReconfigurationRequested.store(false, std::memory_order_release);
            return result;
        }

        bool Compositor::setHostedDisplayViewport(int index)
        {
            if (!hostedSyntheticDualMonitorEnabled()) {
                Logger::write(LogLevel::Info, "Hosted display viewport switch ignored: synthetic dual-monitor mode is disabled");
                return false;
            }

            const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
            if (syntheticExtendModeActive(desktop) && hostedSyntheticDualWindowOutputEnabled()) {
                Logger::write(LogLevel::Info, "Hosted display viewport switch ignored: dual-window output is active and both synthetic monitors are already visible");
                return true;
            }

            const int normalized = index <= 1 ? 1 : 2;
            const int previous = hostedDisplayViewportIndexValue();
            g_hostedViewportIndex.store(normalized, std::memory_order_relaxed);
            if (previous != normalized) {
                Logger::write(LogLevel::Info, std::string("Hosted display viewport changed to ") + std::to_string(normalized));
                requestRepaint();
            } else {
                Logger::write(LogLevel::Info, std::string("Hosted display viewport remains at ") + std::to_string(normalized));
            }
            return true;
        }

        int Compositor::hostedDisplayViewportIndex()
        {
            return hostedDisplayViewportIndexValue();
        }

        uint64_t Compositor::start( ) { ProcessSpec spec{ "compositor", Compositor::main }; spec.appId = "gxos.system.compositor"; return ProcessTable::spawn(spec, { "compositor" }); }

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        void Compositor::drawTaskbarSearchBox(HDC dc, int x, int y, int w, int h) {
            const DesktopTheme& theme = GetCurrentDesktopTheme();
            const bool sciFiTheme = hostedSciFiTheme(theme);
            const uint32_t bgColor = sciFiTheme ? hostedPanelSurfaceColor(theme) : 0xFF32343Eu;
            const uint32_t borderColor = sciFiTheme ? hostedPanelBorderColor(theme) : 0xFF4B4E5Au;
            const uint32_t iconColor = sciFiTheme ? WindowRenderer::BlendThemeColor(theme.accent, theme.mutedAccent, 34) : 0xFF8C91A0u;
            const uint32_t textColor = sciFiTheme ? WindowRenderer::BlendThemeColor(theme.windowBorder, theme.taskbarBackground, 36) : 0xFF646976u;

            HBRUSH bg = CreateSolidBrush(WindowRenderer::ToColorRef(bgColor));
            RECT r = { x, y, x + w, y + h };
            FillRect(dc, &r, bg);
            DeleteObject(bg);
            HPEN border = CreatePen(PS_SOLID, 1, WindowRenderer::ToColorRef(borderColor));
            HGDIOBJ oldPen = SelectObject(dc, border);
            HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, x, y, x + w, y + h);
            SelectObject(dc, oldPen);
            SelectObject(dc, oldBr);
            DeleteObject(border);
            if (sciFiTheme && h > 1) {
                HBRUSH accent = CreateSolidBrush(WindowRenderer::ToColorRef(hostedTaskbarHighlightColor(theme)));
                RECT line{ x, y, x + w, y + 1 };
                FillRect(dc, &line, accent);
                DeleteObject(accent);
            }
            // Magnifying glass icon (small circle + line)
            int iconX = x + 8;
            int iconY = y + (h / 2);
            HPEN iconPen = CreatePen(PS_SOLID, 1, WindowRenderer::ToColorRef(iconColor));
            HGDIOBJ oP = SelectObject(dc, iconPen);
            HGDIOBJ oB = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Ellipse(dc, iconX - 4, iconY - 4, iconX + 4, iconY + 4);
            MoveToEx(dc, iconX + 3, iconY + 3, nullptr);
            LineTo(dc, iconX + 7, iconY + 7);
            SelectObject(dc, oP);
            SelectObject(dc, oB);
            DeleteObject(iconPen);
            // Placeholder text
            SetBkMode(dc, TRANSPARENT);
            const char* placeholder = "Search apps...";
            drawUiText(dc, x + 20, y + (h - uiTextHeight(FontRole::Small)) / 2, placeholder, (int)strlen(placeholder), WindowRenderer::ToColorRef(textColor), FontRole::Small);
        }

        void Compositor::drawSystemTray(HDC dc, RECT cr, int taskbarH) {
            // System tray is drawn to the left of the clock area
            // Calculate clock width first to position tray
            const std::time_t now = std::time(nullptr);
            const std::string timeText = clocktime::formatTimeOfDay(now, g_clockDisplaySettings, false);
            int clockW = measureUiText(timeText.c_str(), (int)timeText.size(), FontRole::Small) + 32; // approximate clock area width
            int trayX = cr.right - clockW - SystemTray::Width( ) - 16;
            WorkRect tb = taskbarRectForBounds(cr.right - cr.left, cr.bottom - cr.top);
            int trayY = tb.top;
            SystemTray::Draw(dc, trayX, trayY, taskbarH);
        }

        // placement: 0 above the anchor, 1 below, 2 to the right, 3 to the left.
        void Compositor::drawTaskbarTooltip(HDC dc, const RECT& anchor, int placement, const char* text) {
            if (!text || !text[0]) return;
            const DesktopTheme& theme = GetCurrentDesktopTheme();
            const bool sciFiTheme = hostedSciFiTheme(theme);
            const int pad = 6;
            const int gap = 4;
            const int tipW = measureUiText(text, (int)strlen(text), FontRole::Small) + pad * 2;
            const int tipH = uiTextHeight(FontRole::Small) + pad * 2;
            int tipX = (anchor.left + anchor.right) / 2 - tipW / 2;
            int tipY = anchor.top - tipH - gap;
            if (placement == 1) {
                tipY = anchor.bottom + gap;
            } else if (placement == 2 || placement == 3) {
                tipX = placement == 2 ? anchor.right + gap : anchor.left - tipW - gap;
                tipY = (anchor.top + anchor.bottom) / 2 - tipH / 2;
            }
            if (tipX < 0) tipX = 0;
            if (tipY < 0) tipY = 0;
            RECT tipR = { tipX, tipY, tipX + tipW, tipY + tipH };
            // Same surface and border as the hover preview, so taskbar popups
            // read as one family in every theme.
            HBRUSH bg = CreateSolidBrush(hostedTaskbarColor(hostedPanelSurfaceColor(theme)));
            FillRect(dc, &tipR, bg);
            DeleteObject(bg);
            HPEN border = CreatePen(PS_SOLID, 1, hostedTaskbarColor(sciFiTheme ? hostedPanelBorderColor(theme) : theme.taskbarBorder));
            HGDIOBJ oldPen = SelectObject(dc, border);
            HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, tipR.left, tipR.top, tipR.right, tipR.bottom);
            SelectObject(dc, oldPen);
            SelectObject(dc, oldBr);
            DeleteObject(border);
            SetBkMode(dc, TRANSPARENT);
            drawUiText(dc, tipX + pad, tipY + pad, text, (int)strlen(text), RGB(226, 231, 241), FontRole::Small);
        }
#endif

#if !defined(_WIN32)
        // ==================================================================
        // Bare-metal framebuffer rendering
        // ==================================================================
        
        // Helper: fill a rectangle in the framebuffer
        static void fbFillRect(uint32_t* pixels, int pitch, int bufW, int bufH,
                               int x, int y, int w, int h, uint32_t color) {
            if (!pixels) return;
            int stride = pitch / 4;
            for (int row = y; row < y + h && row < bufH; ++row) {
                if (row < 0) continue;
                for (int col = x; col < x + w && col < bufW; ++col) {
                    if (col < 0) continue;
                    pixels[row * stride + col] = color;
                }
            }
        }
        
        // Helper: draw a border rectangle
        static void fbDrawRect(uint32_t* pixels, int pitch, int bufW, int bufH,
                               int x, int y, int w, int h, uint32_t color) {
            if (!pixels) return;
            int stride = pitch / 4;
            // Top and bottom edges
            for (int col = x; col < x + w && col < bufW; ++col) {
                if (col < 0) continue;
                if (y >= 0 && y < bufH) pixels[y * stride + col] = color;
                if (y + h - 1 >= 0 && y + h - 1 < bufH) pixels[(y + h - 1) * stride + col] = color;
            }
            // Left and right edges
            for (int row = y; row < y + h && row < bufH; ++row) {
                if (row < 0) continue;
                if (x >= 0 && x < bufW) pixels[row * stride + x] = color;
                if (x + w - 1 >= 0 && x + w - 1 < bufW) pixels[row * stride + x + w - 1] = color;
            }
        }

        static void fbDrawRectThick(uint32_t* pixels, int pitch, int bufW, int bufH,
                                    int x, int y, int w, int h, int thickness, uint32_t color) {
            if (thickness <= 1) {
                fbDrawRect(pixels, pitch, bufW, bufH, x, y, w, h, color);
                return;
            }
            for (int i = 0; i < thickness; ++i) {
                fbDrawRect(pixels, pitch, bufW, bufH, x + i, y + i, w - (i * 2), h - (i * 2), color);
            }
        }

        static int fbMeasureText(const char* text, int len = -1, FontRole role = FontRole::Default) {
            return SystemFont::MeasureWidth(role, text, len);
        }

        static void fbDrawText(uint32_t* pixels, int pitch, int bufW, int bufH,
                               int x, int y, const char* text, int len, uint32_t color,
                               FontRole role = FontRole::Default) {
            SystemFont::DrawTextToBuffer(pixels, pitch, bufW, bufH, x, y, text, len, color, role);
        }

        static void fbDrawText(uint32_t* pixels, int pitch, int bufW, int bufH,
                               int x, int y, const std::string& text, uint32_t color,
                               FontRole role = FontRole::Default) {
            fbDrawText(pixels, pitch, bufW, bufH, x, y, text.c_str(), static_cast<int>(text.size()), color, role);
        }

        static void fbDrawStyledText(uint32_t* pixels, int pitch, int bufW, int bufH,
                                     int x, int y, const DrawTextItem& item) {
            const uint32_t color = item.hasColor ? ((static_cast<uint32_t>(item.r) << 16) |
                (static_cast<uint32_t>(item.g) << 8) | item.b) : 0x00DCDCDC;
            if (item.fontFamily == 1) {
                BitmapFont::DrawStringToBuffer(pixels, pitch, bufW, bufH, x, y,
                    item.text.c_str(), static_cast<int>(item.text.size()), color);
                return;
            }
            const FontWeight weight = item.fontWeight != 0 ? FontWeight::Bold : FontWeight::Regular;
            const FontSlant slant = item.fontSlant != 0 ? FontSlant::Italic : FontSlant::Normal;
            const int fontSize = std::max(1, std::min(72, static_cast<int>(item.fontSize)));
            const BitmapFontFace* face = SystemFont::GetFaceForPixelSize(fontSize, weight, slant);
            SystemFont::DrawTextToBufferScaled(pixels, pitch, bufW, bufH, x, y,
                item.text.c_str(), static_cast<int>(item.text.size()), color, face,
                SystemFont::ScalePercentForPixelSize(fontSize));
        }

        static std::vector<std::string> fbWrapTextToWidth(const std::string& text, int maxWidth, FontRole role, size_t maxLines = 3) {
            std::vector<std::string> lines;
            if (text.empty() || maxWidth <= 0 || maxLines == 0) return lines;
            size_t pos = 0;
            while (pos < text.size() && lines.size() < maxLines) {
                while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
                if (pos >= text.size()) break;
                std::string line;
                while (pos < text.size()) {
                    size_t wordStart = pos;
                    while (pos < text.size() && !std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
                    std::string word = text.substr(wordStart, pos - wordStart);
                    std::string candidate = line.empty() ? word : line + " " + word;
                    if (fbMeasureText(candidate.c_str(), static_cast<int>(candidate.size()), role) <= maxWidth) {
                        line = candidate;
                    } else {
                        if (line.empty()) {
                            std::string piece;
                            for (char ch : word) {
                                std::string next = piece + ch;
                                if (!piece.empty() && fbMeasureText(next.c_str(), static_cast<int>(next.size()), role) > maxWidth) {
                                    lines.push_back(piece);
                                    piece.clear();
                                    if (lines.size() >= maxLines) return lines;
                                }
                                piece.push_back(ch);
                            }
                            line = piece;
                        } else {
                            pos = wordStart;
                        }
                        break;
                    }
                    while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
                    if (pos >= text.size()) break;
                }
                if (!line.empty()) lines.push_back(line);
            }
            return lines;
        }

        static void fbDrawStartMenuIcon(uint32_t* pixels, int pitch, int bufW, int bufH, int rowX, int rowY, int rowH, const std::string& label, int& textX) {
            int iconX = rowX + 4;
            int iconY = rowY + (rowH - kStartMenuIconSize) / 2;
            textX = iconX + kStartMenuIconSize + 6;

            if (kEnableStartMenuIcons) {
                ImagePtr icon;
                try {
                    icon = IconThemeManager::Instance().LoadIcon(startMenuLogicalIconName(label), kStartMenuIconSize);
                }
                catch (...) {
                    icon.reset();
                }

                if (icon && icon->isValid()) {
                    ImageRenderer::DrawImage(pixels, bufW, bufH, pitch, icon, iconX, iconY);
                    return;
                }
            }

            fbFillRect(pixels, pitch, bufW, bufH, iconX, iconY, kStartMenuIconSize, kStartMenuIconSize, startMenuFallbackIconColor32(label));
            fbDrawRect(pixels, pitch, bufW, bufH, iconX, iconY, kStartMenuIconSize, kStartMenuIconSize, 0x00FFFFFF);
        }
        
        void Compositor::renderToFramebuffer() {
            if (!g_videoBackend) {
                Logger::write(LogLevel::Error, "renderToFramebuffer: no video backend!");
                return;
            }
            const DisplayVirtualDesktop desktop = buildDisplayVirtualDesktop(g_cfg);
            const DisplayRenderTarget renderTarget = bareMetalRenderTargetForFramebuffer(desktop, g_videoBackend->getWidth(), g_videoBackend->getHeight());
            // TODO(v0.2): a future bare-metal multi-output path would build and
            // iterate every backed DisplayRenderTarget here before presenting.
            renderToFramebuffer(renderTarget);
        }

        void Compositor::renderToFramebuffer(const DisplayRenderTarget& renderTarget) {
            if (g_presentationPaused.load(std::memory_order_acquire)) {
                return;
            }
            g_presentationBusy.store(true, std::memory_order_release);
            if (!g_videoBackend) {
                Logger::write(LogLevel::Error, "renderToFramebuffer: no video backend!");
                g_presentationBusy.store(false, std::memory_order_release);
                return;
            }

            uint32_t* pixels = g_videoBackend->getPixels();
            if (!pixels) {
                Logger::write(LogLevel::Error, "renderToFramebuffer: no pixel buffer!");
                g_presentationBusy.store(false, std::memory_order_release);
                return;
            }

            const DisplayViewport viewport = renderTarget.viewportDescriptor();
            const int fbW = std::max(1, viewport.width);
            const int fbH = std::max(1, viewport.height);
            const int pitch = g_videoBackend->getPitch();
            const DesktopTheme& theme = GetCurrentDesktopTheme();

            {
                std::lock_guard<std::mutex> lk(g_lock);
                static bool s_loggedBareMetalRenderTarget = false;
                if (!s_loggedBareMetalRenderTarget) {
                    Logger::write(LogLevel::Info, std::string("renderToFramebuffer: ")
                        + std::to_string(g_windows.size()) + " windows, "
                        + std::to_string(fbW) + "x" + std::to_string(fbH)
                        + " " + renderTarget.summary());
                    s_loggedBareMetalRenderTarget = true;
                }
            }

            const int taskbarH = 40;
            const int titleBarH = theme.titleBarHeight;

            drawBackgroundGradientToPixels(pixels, fbW, fbH - taskbarH, pitch, g_gradientTopColor, g_gradientBottomColor);
            if (g_wallpaperImage && g_wallpaperImage->isValid()) {
                drawBackgroundImageToPixels(pixels, fbW, fbH - taskbarH, pitch, g_wallpaperImage, WallpaperRegistry::ParseScaleMode(g_backgroundScaleMode));
            } else {

                // Draw branding text
                const char* brand = "guideXOS Server - UEFI Mode";
                BitmapFont::DrawStringToBufferScaled(pixels, pitch, fbW, fbH,
                    fbW / 2 - BitmapFont::MeasureWidth(brand) * 2 / 2,
                    fbH / 2 - 50, brand, -1, 0x00404040, 2);
                BitmapFont::DrawStringToBufferScaled(pixels, pitch, fbW, fbH,
                    fbW / 2 - BitmapFont::MeasureWidth(brand) * 2 / 2 - 1,
                    fbH / 2 - 51, brand, -1, 0x00808090, 2);
            }

            // Draw desktop icons
            const int iconW = 56;
            const int iconH = 56;
            const int cellW = iconW + 28;
            const int cellH = iconH + 38;
            int iconIdx = 0;
            for (const auto& item : g_items) {
                int ix = item.ix >= 0 ? item.ix : 20 + (iconIdx % 8) * cellW;
                int iy = item.iy >= 0 ? item.iy : 20 + (iconIdx / 8) * cellH;

                // Icon background follows the hosted Start Menu fallback,
                // which now consults shared built-in identity metadata first.
                uint32_t iconColor = startMenuFallbackIconColor32(item.label);

                int iconX = ix + (cellW - iconW) / 2;
                int iconY = iy + 6;
                fbFillRect(pixels, pitch, fbW, fbH, iconX, iconY, iconW, iconH, iconColor);
                fbDrawRect(pixels, pitch, fbW, fbH, iconX, iconY, iconW, iconH, 0x00B4B4C8);

                // Icon label
                const char* label = item.label.c_str();
                std::vector<std::string> labelLines = fbWrapTextToWidth(label, cellW - 8, FontRole::Small, 3);
                int lineY = iconY + iconH + 8;
                int lineH = SystemFont::MeasureHeight(FontRole::Small);
                for (const std::string& line : labelLines) {
                    int labelW = fbMeasureText(line.c_str(), static_cast<int>(line.size()), FontRole::Small);
                    fbDrawText(pixels, pitch, fbW, fbH,
                        ix + (cellW - labelW) / 2, lineY, line, 0x00E6E6F0, FontRole::Small);
                    lineY += lineH;
                }

                if (item.pinned) {
                    fbDrawText(pixels, pitch, fbW, fbH,
                        iconX + iconW - 6, iconY + 2, "*", 1, 0x00FFC83C, FontRole::SmallBold);
                }

                iconIdx++;
            }

            // Draw windows in Z-order
            {
                std::lock_guard<std::mutex> lk(g_lock);
                for (uint64_t wid : g_z) {
                    auto it = g_windows.find(wid);
                    if (it == g_windows.end()) continue;
                    const WinInfo& w = it->second;
                    if (w.minimized || !w.visible) continue;

                    bool isFocused = (w.id == g_focus);

                    // Window shadow
                    fbFillRect(pixels, pitch, fbW, fbH, w.x + 4, w.y + 4, w.w, w.h, 0x00202020);

                    // Window background
                    fbFillRect(pixels, pitch, fbW, fbH, w.x, w.y, w.w, w.h, 0x00303840);

                    // Title bar
                    uint32_t titleColor = isFocused ? 0x00466496 : 0x00505058;
                    fbFillRect(pixels, pitch, fbW, fbH, w.x, w.y, w.w, titleBarH, titleColor);

                    // Title text
                    fbDrawText(pixels, pitch, fbW, fbH,
                        w.x + theme.titleTextInset, w.y + (titleBarH - SystemFont::MeasureHeight(FontRole::Title)) / 2, w.title, 0x00F0F0F0, FontRole::Title);

                    // Close button (X)
                    int btnSize = std::max(12, titleBarH - theme.controlPadding * 2);
                    int closeX = w.x + w.w - theme.controlPadding - btnSize;
                    int closeY = w.y + theme.controlPadding;
                    fbFillRect(pixels, pitch, fbW, fbH, closeX, closeY, btnSize, btnSize, 0x00C83232);
                    BitmapFont::DrawStringToBuffer(pixels, pitch, fbW, fbH,
                        closeX + (btnSize - 5) / 2, closeY + (btnSize - 7) / 2, "X", 1, 0x00FFFFFF);

                    // Window border
                    uint32_t borderColor = isFocused ? 0x006496C8 : 0x00606068;
                    fbDrawRectThick(pixels, pitch, fbW, fbH, w.x, w.y, w.w, w.h, theme.windowBorderThickness, borderColor);

                    // Draw window content (images, widgets, text)
                    int contentX = w.x + theme.windowPadding;
                    int contentY = w.y + titleBarH + theme.windowPadding;
                    if (w.hasFrame && w.frame.pixelFormat == gui::kPixelFormatXrgb8888 &&
                        w.frame.w > 0 && w.frame.h > 0 && w.frame.strideBytes >= static_cast<uint32_t>(w.frame.w * 4) &&
                        w.frame.pixels.size() >= static_cast<size_t>(w.frame.strideBytes) * static_cast<size_t>(w.frame.h)) {
                        const int frameStride = static_cast<int>(w.frame.strideBytes / 4u);
                        const int frameLeft = contentX + w.frame.x;
                        const int frameTop = contentY + w.frame.y;
                        const int dstStride = pitch / 4;
                        for (int row = 0; row < w.frame.h; ++row) {
                            const int dstY = frameTop + row;
                            if (dstY < 0 || dstY >= fbH) continue;
                            const int srcLeft = frameLeft < 0 ? -frameLeft : 0;
                            const int dstLeft = frameLeft + srcLeft;
                            const int copyWidth = std::min(w.frame.w - srcLeft, fbW - dstLeft);
                            if (copyWidth <= 0 || dstLeft < 0) continue;
                            const uint32_t* src = reinterpret_cast<const uint32_t*>(w.frame.pixels.data()) + row * frameStride + srcLeft;
                            std::memcpy(pixels + dstY * dstStride + dstLeft, src, static_cast<size_t>(copyWidth) * sizeof(uint32_t));
                        }
                    }
                    for (const auto& ri : w.rects) {
                        fbFillRect(pixels, pitch, fbW, fbH, contentX + ri.x, contentY + ri.y, ri.w, ri.h,
                                   (static_cast<uint32_t>(ri.r) << 16) | (static_cast<uint32_t>(ri.g) << 8) | ri.b);
                    }
                    for (const auto& img : w.images) {
                        const ImageBitmap& shown = displayedImage(img);
                        if (img.w > 0 && img.h > 0) ImageAdapter::DrawToPixels(pixels, fbW, fbH, pitch, shown, contentX + img.x, contentY + img.y, img.w, img.h);
                        else ImageAdapter::DrawToPixels(pixels, fbW, fbH, pitch, shown, contentX + img.x, contentY + img.y);
                    }
                    for (const auto& wd : w.widgets) {
                        int wx = contentX + wd.x;
                        int wy = contentY + wd.y;
                        uint32_t wColor = widgetFillColor(w, wd, theme);
                        fbFillRect(pixels, pitch, fbW, fbH, wx, wy, wd.w, wd.h, wColor);
                        fbDrawRect(pixels, pitch, fbW, fbH, wx, wy, wd.w, wd.h, widgetBorderColor(w, wd, theme));
                        const int textX = wx + (wd.icon.status == ImageLoadStatus::Ok ? 24 : 6);
                        if (wd.icon.status == ImageLoadStatus::Ok) ImageAdapter::DrawToPixels(pixels, fbW, fbH, pitch, wd.icon, wx + 4, wy + (wd.h - 16) / 2, 16, 16);
                        const uint32_t textColor = widgetTextColor(w, wd, theme);
                        fbDrawText(pixels, pitch, fbW, fbH,
                            textX, wy + (wd.h - SystemFont::MeasureHeight(FontRole::Default)) / 2, wd.text, textColor, FontRole::Default);
                    }
                    for (const auto& tx : w.positionedTexts) {
                        if (tx.styled) fbDrawStyledText(pixels, pitch, fbW, fbH,
                            contentX + tx.x, contentY + tx.y, tx);
                        else fbDrawText(pixels, pitch, fbW, fbH,
                            contentX + tx.x, contentY + tx.y, tx.text,
                            tx.hasColor ? ((static_cast<uint32_t>(tx.r) << 16) | (static_cast<uint32_t>(tx.g) << 8) | tx.b) : 0x00DCDCDC,
                            FontRole::Default);
                    }

                    // Draw text lines
                    int ty = contentY;
                    for (const auto& tx : w.texts) {
                        fbDrawText(pixels, pitch, fbW, fbH,
                            contentX, ty, tx, 0x00DCDCDC, FontRole::Default);
                        ty += SystemFont::MeasureHeight(FontRole::Default);
                    }

                    // Tombstone overlay
                    if (w.tombstoned) {
                        fbFillRect(pixels, pitch, fbW, fbH, w.x, w.y, w.w, w.h, 0x40202020);
                        const char* tomb = "TOMBSTONED";
                        int tw = BitmapFont::MeasureWidth(tomb) * 2;
                        BitmapFont::DrawStringToBufferScaled(pixels, pitch, fbW, fbH,
                            w.x + (w.w - tw) / 2, w.y + w.h / 2 - 7, tomb, -1, 0x00FF8080, 2);
                    }
                }
            }

            // Draw taskbar
            for (int y = fbH - taskbarH; y < fbH; ++y) {
                float t = (float)(y - (fbH - taskbarH)) / (float)taskbarH;
                uint8_t gray = (uint8_t)(30 + t * 10);
                uint32_t color = (gray << 16) | (gray << 8) | (gray + 8);
                for (int x = 0; x < fbW; ++x) {
                    pixels[y * (pitch/4) + x] = color;
                }
            }

            // Taskbar top edge
            for (int x = 0; x < fbW; ++x) {
                pixels[(fbH - taskbarH) * (pitch/4) + x] = 0x003C4150;
            }

            // Start button
            fbFillRect(pixels, pitch, fbW, fbH, theme.taskbarPadding, fbH - taskbarH + 6, 32, taskbarH - 12, 0x00374B64);
            fbDrawRect(pixels, pitch, fbW, fbH, theme.taskbarPadding, fbH - taskbarH + 6, 32, taskbarH - 12, 0x00FFFFFF);
            fbDrawText(pixels, pitch, fbW, fbH, theme.taskbarPadding + 4, fbH - taskbarH + 12, "S", 1, 0x00FFFFFF, FontRole::SmallBold);

            if (g_startMenuVisible) {
                const int smW = 440;
                const int maxRows = 14;
                const int rowH = kStartMenuRowH;
                const int leftColW = 260;
                const int smH = maxRows * rowH + 10;
                int smLeft = 8;
                int smTop = fbH - taskbarH + 6 - smH - 6;
                if (smTop < 0) smTop = 4;
                int smRight = smLeft + smW;
                int smBottom = smTop + smH;

                fbFillRect(pixels, pitch, fbW, fbH, smLeft, smTop, smW, smH, 0x002D2D37);
                fbDrawRect(pixels, pitch, fbW, fbH, smLeft, smTop, smW, smH, 0x00FFFFFF);

                int y = smTop + 4;
                int row = 0;
                int startIndex = g_startMenuScroll;
                if (g_startMenuAllProgs) {
                    for (size_t i = startIndex; i < g_startMenuAllProgsSorted.size() && row < maxRows; ++i) {
                        int rowX = smLeft + 4;
                        int rowW = leftColW - 8;
                        uint32_t rowColor = ((int)i == g_startMenuSel) ? 0x00506496 : 0x00373746;
                        fbFillRect(pixels, pitch, fbW, fbH, rowX, y, rowW, rowH, rowColor);
                        std::string txt = g_startMenuAllProgsSorted[i];
                        int textX = rowX + 4;
                        fbDrawStartMenuIcon(pixels, pitch, fbW, fbH, rowX, y, rowH, txt, textX);
                        fbDrawText(pixels, pitch, fbW, fbH, textX, y + (rowH - SystemFont::MeasureHeight(FontRole::Default)) / 2, txt, 0x00E6E6E6, FontRole::Default);
                        y += rowH;
                        row++;
                    }
                } else {
                    for (size_t i = startIndex; i < g_startMenuPinnedRecent.size() && row < maxRows; ++i) {
                        int rowX = smLeft + 4;
                        int rowW = leftColW - 8;
                        uint32_t rowColor = ((int)i == g_startMenuSel) ? 0x00506496 : 0x00373746;
                        fbFillRect(pixels, pitch, fbW, fbH, rowX, y, rowW, rowH, rowColor);
                        std::string txt = g_startMenuPinnedRecent[i];
                        int textX = rowX + 4;
                        fbDrawStartMenuIcon(pixels, pitch, fbW, fbH, rowX, y, rowH, txt, textX);
                        fbDrawText(pixels, pitch, fbW, fbH, textX, y + (rowH - SystemFont::MeasureHeight(FontRole::Default)) / 2, txt, 0x00E6E6E6, FontRole::Default);
                        y += rowH;
                        row++;
                    }
                }

                int rcX = smLeft + leftColW + 4;
                int rcY = smTop + 6;
                for (const auto& shortcut : kStartMenuRightColumnShortcuts) {
                    int textX = rcX + 4;
                    fbDrawStartMenuIcon(pixels, pitch, fbW, fbH, rcX, rcY, rowH, shortcut.label, textX);
                    fbDrawText(pixels, pitch, fbW, fbH, textX, rcY + (rowH - SystemFont::MeasureHeight(FontRole::Default)) / 2, shortcut.label, -1, 0x00C8C8C8, FontRole::Default);
                    rcY += rowH + kStartMenuRowGap;
                }

                int btnY = smBottom - 30;
                fbFillRect(pixels, pitch, fbW, fbH, smLeft + 6, btnY, leftColW - 12, 24, 0x003C3C4B);
                fbDrawRect(pixels, pitch, fbW, fbH, smLeft + 6, btnY, leftColW - 12, 24, 0x00FFFFFF);
                const char* btnText = g_startMenuAllProgs ? "Recent Programs" : "All Programs";
                fbDrawText(pixels, pitch, fbW, fbH, smLeft + 14, btnY + (24 - SystemFont::MeasureHeight(FontRole::Default)) / 2, btnText, -1, 0x00E6E6E6, FontRole::Default);

                int shutdownBtnW = 80;
                fbFillRect(pixels, pitch, fbW, fbH, smRight - shutdownBtnW - 30, btnY, shutdownBtnW, 24, 0x003C3C4B);
                fbDrawRect(pixels, pitch, fbW, fbH, smRight - shutdownBtnW - 30, btnY, shutdownBtnW, 24, 0x00FFFFFF);
                fbDrawText(pixels, pitch, fbW, fbH, smRight - shutdownBtnW - 20, btnY + (24 - SystemFont::MeasureHeight(FontRole::Default)) / 2, "Shutdown", -1, 0x00E6E6E6, FontRole::Default);
            }

            // The framebuffer taskbar uses the same grouped App Model entries as hosted.
            const std::vector<TaskbarApplicationEntry> taskbarEntries = Compositor::taskbarApplications();
            std::vector<int> preferredWidths;
            preferredWidths.reserve(taskbarEntries.size());
            for (const TaskbarApplicationEntry& entry : taskbarEntries) {
                const std::string label = entry.label.empty() ? "Window" : entry.label;
                const int width = fbMeasureText(label.c_str(), static_cast<int>(label.size()), FontRole::Small) +
                    theme.taskbarItemPadding * 2 + 24 + (entry.windowCount() > 1 ? 12 : 0);
                preferredWidths.push_back(std::max(64, std::min(150, width)));
            }
            const WorkRect framebufferTaskbar = taskbarRectForBounds(fbW, fbH);
            const std::vector<TaskbarButtonRect> taskbarButtons = LayoutTaskbarButtons(
                preferredWidths, framebufferTaskbar.left, framebufferTaskbar.top,
                framebufferTaskbar.right, framebufferTaskbar.bottom, false,
                50, framebufferTaskbar.top + 6, std::max(4, theme.taskbarItemPadding / 2),
                140, 28);
            for (const TaskbarButtonRect& button : taskbarButtons) {
                if (button.entryIndex >= taskbarEntries.size()) continue;
                const TaskbarApplicationEntry& entry = taskbarEntries[button.entryIndex];
                const uint64_t focusedWindow = entry.focusedWindowId();
                bool allMinimized = entry.running();
                for (const TaskbarWindowSnapshot& window : entry.windows) {
                    if (!window.minimized && !window.tombstoned) allMinimized = false;
                }
                const uint32_t buttonColor = focusedWindow != 0 ? 0x00466496 :
                    (allMinimized ? 0x00282832 : 0x00373A46);
                fbFillRect(pixels, pitch, fbW, fbH, button.left, button.top,
                    button.right - button.left, button.bottom - button.top, buttonColor);
                if (focusedWindow != 0) {
                    fbFillRect(pixels, pitch, fbW, fbH, button.left + 2,
                        button.bottom - 4, button.right - button.left - 4, 2, 0x0064A0F0);
                }
                fbFillRect(pixels, pitch, fbW, fbH, button.left + 4, button.top + 6, 14, 14,
                    entry.pinned ? 0x006A8EC0 : 0x005A6375);
                const std::string shortLabel = entry.label.size() > 15 ? entry.label.substr(0, 14) + "…" : entry.label;
                const int labelLen = static_cast<int>(shortLabel.size());
                fbDrawText(pixels, pitch, fbW, fbH,
                    button.left + theme.taskbarItemPadding + 18, button.top + 9,
                    shortLabel.c_str(), labelLen, 0x00E6E6F0, FontRole::Small);
                if (entry.windowCount() > 1) {
                    const std::string count = std::to_string(entry.windowCount());
                    fbDrawText(pixels, pitch, fbW, fbH, button.right - 13, button.top + 9,
                        count.c_str(), static_cast<int>(count.size()), 0x00C8D6F0, FontRole::Small);
                }
            }

            // Clock
            const std::time_t now = std::time(nullptr);
            const std::string timeText = clocktime::formatTimeOfDay(now, g_clockDisplaySettings, false);
            const std::string dateText = clocktime::formatShortDate(now, g_clockDisplaySettings);
            int timeW = fbMeasureText(timeText.c_str(), (int)timeText.size(), FontRole::Small);
            int dateW = fbMeasureText(dateText.c_str(), (int)dateText.size(), FontRole::Small);
            int clockW = std::max(timeW, dateW) + 16;
            int clockX = fbW - clockW - theme.taskbarPadding;
            fbDrawText(pixels, pitch, fbW, fbH,
                clockX + (clockW - timeW) / 2, fbH - taskbarH + 8, timeText.c_str(), -1, 0x00C8C8D2, FontRole::Small);
            fbDrawText(pixels, pitch, fbW, fbH,
                clockX + (clockW - dateW) / 2, fbH - taskbarH + 22, dateText.c_str(), -1, 0x009696A5, FontRole::Small);

            // Present to hardware framebuffer
            g_videoBackend->present();
            g_needsRedraw = false;
            g_presentationBusy.store(false, std::memory_order_release);
        }
#endif
    }
} // namespace gxos::gui
