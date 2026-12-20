#pragma once
#include <unordered_map>
#include <string>
#include <cstdint>
#include <atomic>
#include <vector>
#include <mutex>
#include <set>
#include "ipc_bus.h"
#include "gui_protocol.h"
#include "process.h"
#include "logger.h"
#include "desktop_config.h"
#include "display_configuration.h"
#include "window_interaction_policy.h"
#include "desktop_service.h"
#include "vnc_server.h"
#include "system_tray.h"
#include "taskbar_application_model.h"
#include "desktop_wallpaper.h"
#include "bitmap_font.h"
#include "video_backend.h"
#include "window_effects.h"
#include "ui_settings.h"
#include "image.h"
#include "kernel/core/include/kernel/image_adapter.h"

#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace gxos { namespace gui {
    struct DrawRectItem { int x; int y; int w; int h; uint8_t r; uint8_t g; uint8_t b; };
    struct DrawImageItem { int x; int y; int w; int h; std::string path; ImageBitmap image; std::vector<ImageBitmap> frames; };
    struct FrameSurfaceItem {
        int x{0};
        int y{0};
        int w{0};
        int h{0};
        uint32_t strideBytes{0};
        uint32_t pixelFormat{0};
        std::vector<uint8_t> pixels;
    };
    struct DrawTextItem {
        int x;
        int y;
        std::string text;
        bool hasColor{false};
        uint8_t r{220};
        uint8_t g{220};
        uint8_t b{220};
        uint8_t fontSize{16};
        uint8_t fontWeight{0};
        uint8_t fontSlant{0};
        uint8_t fontFamily{0};
        bool styled{false};
    };
    enum class WidgetType { Button=1 };
    struct Widget { WidgetType type; int id; int x; int y; int w; int h; std::string text; std::string iconPath; ImageBitmap icon; bool hover=false; bool pressed=false; };
    struct WinInfo { 
        uint64_t id; 
        std::string title; 
        int x; int y; int w; int h; 
        std::vector<std::string> texts; 
        std::vector<DrawTextItem> positionedTexts;
        std::vector<DrawRectItem> rects; 
        std::vector<DrawImageItem> images;
        FrameSurfaceItem frame;
        bool hasFrame{false};
        uint64_t frameGeneration{0};
        uint64_t paintGeneration{0};
        uint64_t captureGeneration{0};
        uint64_t frameByteCount{0};
        uint64_t frameSequence{0};
        bool captureFrozen{false};
        uint64_t captureFrozenGeneration{0};
        uint64_t captureFrozenSequence{0};
        FrameSurfaceItem captureFrozenFrame;
        std::vector<Widget> widgets; 
        bool minimized{false}; 
        bool maximized{false}; 
        // Restore bounds remain in virtual desktop coordinates so synthetic viewport switching
        // does not move windows between monitors.
        int prevX{0}; int prevY{0}; int prevW{0}; int prevH{0}; 
        // Normal/restored bounds are retained separately from temporary
        // maximized or snapped geometry.
        int normalX{0}; int normalY{0}; int normalW{0}; int normalH{0};
        bool hasNormalBounds{false};
        std::string persistenceKey;
        bool dirty{true}; 
        int snapState{0}; 
        bool tombstoned{false}; 
        bool modal{false};
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        HBITMAP taskbarIcon{nullptr}; 
#endif
        uint64_t ownerPid{0};
        // Titlebar button hover/pressed state
        bool titleBtnCloseHover{false}; bool titleBtnClosePressed{false};
        bool titleBtnMaxHover{false}; bool titleBtnMaxPressed{false};
        bool titleBtnMinHover{false}; bool titleBtnMinPressed{false};
        bool titleBtnTombHover{false}; bool titleBtnTombPressed{false};
        // Animation state - ported from guideXOS.Legacy Window.cs
        WindowAnimState animState{};
        bool visible{true};
        bool resizable{true};
        std::string appId;
    };
    enum class DesktopItemKind {
        SystemObject,
        FilesystemEntry,
        Shortcut
    };
    enum class DesktopSystemObjectKind {
        None,
        Trash,
        ThisSystem,
        FileManager,
        FileExplorer,
        SystemSettings,
        DesktopBack,
        DesktopHome
    };
    struct DesktopItem {
        std::string label;
        std::string action;
        std::string iconName;
        std::string path;
        std::string shortcutType;
        std::string targetAppId;
        DesktopItemKind kind{DesktopItemKind::SystemObject};
        DesktopSystemObjectKind systemObject{DesktopSystemObjectKind::None};
        bool isDirectory{false};
        bool removable{false};
        bool pinned{false};
        bool selected{false};
        int ix{-1};
        int iy{-1};
    };
    struct AppModelDemoWindowState { uint64_t windowId{0}; std::vector<RegisteredDesktopApp> apps; int selectedIndex{0}; std::string status; };
    struct WindowDebugInfo {
        uint64_t id{0};
        uint64_t ownerPid{0};
        std::string title;
        int x{0};
        int y{0};
        int w{0};
        int h{0};
        int widgetCount{0};
        int widgetIconCount{0};
        bool minimized{false};
        bool visible{false};
    };

    class Compositor {
    public:
        static uint64_t start();
        static std::string RunLaunchShadowSmokeDiagnostic();
        static void requestDesktopRefresh();
        static bool showFolderOnHostedDesktop(const std::string& path);
        static std::string hostedDesktopCurrentPath();
        static bool beginDesktopFolderRename(int index);
        static void cancelDesktopFolderRename();
        static bool isDesktopFolderRenameActive();
        static bool desktopFolderRenameContainsPoint(int x, int y);
        static bool handleDesktopFolderRenameKeyDown(uint32_t key);
        static bool handleDesktopFolderRenameChar(char32_t ch);
        static bool hostedDesktopUsesCompactIconLayout();
        static bool hostedDesktopPrefersCompactFolderIcons();
        static bool setHostedDesktopPrefersCompactFolderIcons(bool smallIcons);
        static bool hostedDesktopAutoArrangeIcons();
        static bool setHostedDesktopAutoArrangeIcons(bool enabled);
        static void arrangeHostedDesktopIcons();
        static void openDesktopItem(int index);
        static void openStartMenuApp(const std::string& appName);
        static void closeStartMenu();
        static bool pinStartMenuAppToDesktop(const std::string& appName);
        static bool unpinStartMenuAppFromDesktop(const std::string& appName);
        static bool isStartMenuAppPinnedToDesktop(const std::string& appName);
        static bool isStartMenuAllProgramsView();
        static bool removeRecentProgramFromStartMenu(const std::string& act);
        static std::vector<TaskbarApplicationEntry> taskbarApplications();
        static bool setTaskbarActivity(const std::string& appId, uint64_t windowId,
                                       TaskbarProgressState progress, uint8_t percent, bool attention);
        static bool clearTaskbarActivity(const std::string& appId, uint64_t windowId);
        static void acknowledgeTaskbarActivity(const std::string& appId, uint64_t windowId);
        static bool isTaskbarAppPinned(const std::string& canonicalAppId);
        static bool pinTaskbarApp(const std::string& canonicalAppId);
        static bool unpinTaskbarApp(const std::string& canonicalAppId);
        static bool launchTaskbarApp(const std::string& canonicalAppId, std::string& error);
        static bool dispatchTaskbarWindowAction(TaskbarWindowAction action, uint64_t windowId);
        static bool dispatchTaskbarCloseAll(const std::string& canonicalAppId);
        static bool pinFilesystemEntryToDesktop(const std::string& path, bool isDirectory, const std::string& label = "", const std::string& iconName = "");
        static bool isFilesystemEntryPinnedToDesktop(const std::string& path, bool isDirectory);
        static bool removeDesktopShortcut(int index);
        static bool openDesktopShortcutTargetLocation(int index);
        static std::vector<WindowDebugInfo> debugWindowsSnapshot();
        static std::string displayLayoutDiagnostic();
        static std::string displayViewportDiagnostic();
        static DetectedDisplayInventory detectedDisplayInventory();
        static ActiveDisplayConfiguration activeDisplayConfiguration();
         static DisplayApplyResult applyDisplayConfiguration(
             const RequestedDisplayConfiguration& requested,
             bool commitPersistence,
             const std::string& persistencePath = "display-options.cfg");
         static bool forceDisplayValidationFrame();
         static void injectDisplayConfigurationValidationFailureOnce();
         static void setVirtioGpuDisplayInventory(const DetectedDisplayInventory& inventory);
        static bool setHostedDisplayViewport(int index);
        static int hostedDisplayViewportIndex();
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static HWND g_hwnd; // expose for helper drawing
        static bool taskbarPreviewPixels(uint64_t windowId, const uint32_t*& pixels, int& width, int& height);
        static bool taskbarWindowPreviewState(uint64_t windowId, bool& minimized, bool& focused, HBITMAP& icon);
        static constexpr UINT kHostedTitleInputDiagnosticMessage = WM_APP + 0x5A1;
#endif
        static std::vector<DesktopItem> g_items; // expose for icon renderer

        // Active video backend (GDI on Windows, kernel FB on bare-metal).
        // VNC reads from this regardless of which backend is active.
        static VideoBackend* g_videoBackend;
    private:
        static std::string g_hostedDesktopDirectoryPath;
        static std::vector<std::string> g_hostedDesktopBackHistory;
        static int main(int argc, char** argv);
        static void handleMessage(const ipc::Message& m);
        static void tryCompleteFrameSync(uint64_t windowId);
        static void drawAll();
        static void pumpEvents();
        static void invalidate(uint64_t winId);
        static void sendFocus(uint64_t winId);
        static void sendFocusChange(uint64_t previousWindow, uint64_t nextWindow);
        static bool handleMouse(int mx, int my, bool down, bool up, const DisplayViewport* viewportOverride = nullptr);
        static void handleMouseCaptureLost();
        static std::string hostedTitleInputStateDiagnostic(int mx, int my);
        static std::string packMousePayloadForTarget(int x, int y, int button, const std::string& action, uint64_t ownerPid, uint64_t windowId = 0);
        static void emitWidgetEvt(uint64_t winId, uint64_t ownerPid, int wid, const std::string& evt, const std::string& value);
        static WinInfo* hitWindowAt(int mx, int my);
        static bool isDialogTitle(const std::string& title);
        static bool blockInputBehindModal(int mx, int my);
        static uint64_t inputOwnerPid();
        static void launchAction(const std::string& act);
        static bool handleStartMenuLeftClick(int mx, int my);
        static void openAppModelDemoViewerWindow();
        static void updateAppModelDemoViewerWindow(const std::string& status = "");
        static bool handleAppModelDemoKey(int key);
        static bool hostedDesktopCanNavigateTo(const std::string& path);
        static bool hostedDesktopGoBack();
        static bool hostedDesktopGoHome();
        static bool hostedDesktopSetCurrentPath(const std::string& path, bool pushHistory);
        static void pinAction(const std::string& act);
        static void unpinAction(const std::string& act);
        static void saveDesktopConfig();
        static void syncTaskbarPreferencesFromConfig();
        static bool updateHostedTaskbarAutoHide(
            int mx, int my, const DisplayVirtualDesktop& desktop, const DisplayViewport& viewport);
        static void addRecent(const std::string& act);
        static void refreshDesktopItems();
        static void refreshAllProgramsList();
        static void ClearDesktopIconSelection();
        static void SelectDesktopIcon(int index, bool additive);
        static void ToggleDesktopIconSelection(int index);
        static void SelectDesktopIconRange(int startIndex, int endIndex);
        static std::vector<int> GetSelectedDesktopIconIndices();
        static void loadWallpaper(const std::string& idOrPath);
        static void freeWallpaper();
        static std::string g_wallpaperPath;
        static std::string g_wallpaperId;
        static std::string g_backgroundScaleMode;
        static ImagePtr g_wallpaperImage;
        static uint32_t g_gradientTopColor;
        static uint32_t g_gradientBottomColor;
        static uint32_t g_gradientAccentColor;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static int HitTestDesktopIcon(int mouseX, int mouseY);
        static RECT GetDesktopIconBounds(int index);
        static void SelectIconsInRectangle(const RECT& selectionRect, bool additive);
        static bool IsCtrlDown();
        static bool IsShiftDown();
#endif
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static size_t hitTestTaskbarButton(int mx, int my, const DisplayVirtualDesktop& desktop, const DisplayViewport& viewport, int fallbackWidth, int fallbackHeight);
        static void initWindow();
        static void shutdownWindow();
        static void requestRepaint();
        static bool hostedHasDirtyWindows();
        // Windows UI state (start menu, wallpaper, etc.)
        static HBITMAP g_startBtnBmp;
        static HBITMAP g_wallpaperBmp;
        static int g_wallpaperW;
        static int g_wallpaperH;
        static bool g_startMenuVisible;
        static RECT g_startMenuRect;
        // Functions implemented in compositor.cpp
        static void drawDesktopIcons(HDC dc, RECT cr, HWND hwnd, const DisplayViewport& viewport);
        static void drawTaskbarSearchBox(HDC dc, int x, int y, int w, int h);
        static void drawSystemTray(HDC dc, RECT cr, int taskbarH);
        static void drawTaskbarTooltip(HDC dc, const RECT& anchor, int placement, const char* text);
        // TASKBAR-VISUAL1: Start/taskbar hover and pressed feedback plus the
        // Start logo hover spin. Repaints only when that feedback changes.
        static void updateHostedTaskbarPointerVisuals(HWND h, int mx, int my, bool pointerInside, bool primaryHeld,
            const DisplayVirtualDesktop& desktop, const DisplayViewport& viewport, int fallbackWidth, int fallbackHeight);
        static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l);
#else
        // Bare-metal rendering functions
        static void renderToFramebuffer();
        static void renderToFramebuffer(const DisplayRenderTarget& renderTarget);
        static bool g_needsRedraw;
#endif
        static std::atomic<uint64_t> s_nextWinId;
        static std::unordered_map<uint64_t, WinInfo> g_windows; static std::vector<uint64_t> g_z; static std::mutex g_lock; static uint64_t g_focus;
        struct PendingFrameSync { uint64_t expectedFrameGeneration{0}; uint64_t expectedFrameSequence{0}; bool freezeForCapture{false}; };
        static std::unordered_map<uint64_t, PendingFrameSync> g_pendingFrameSync;
        static uint64_t g_modalWindow;
        static bool g_dragActive; static int g_dragOffX; static int g_dragOffY; static uint64_t g_dragWin; static int g_dragStartX; static int g_dragStartY;
        static bool g_dragPending; static uint64_t g_dragPendingWin;
        // Held pointer-button mask for move-event propagation (MC3 fix).
        // Bits: 1=left, 2=right, 4=middle (see compositor_pointer_buttons.h).
        // Updated on button down/up; pointer moves expose the held buttons
        // instead of always reporting button 0. Cleared on capture loss,
        // window close/minimize, and focus loss so no stuck state survives.
        static int g_pointerHeldMask;
        // Last compositor-space pointer position. In synthetic Extend this
        // is virtual-desktop space; hosted paint may only expose the primary
        // viewport until real multi-output presentation exists.
        static int g_virtualMouseX; static int g_virtualMouseY;
        static bool g_resizeActive; static int g_resizeStartW; static int g_resizeStartH; static int g_resizeStartMX; static int g_resizeStartMY; static uint64_t g_resizeWin;
        static bool g_resizePreviewActive; static int g_resizePreviewW; static int g_resizePreviewH;
        static bool g_snapPreviewActive;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static RECT g_snapPreviewRect;
#else
        struct SnapRect { int l; int t; int r; int b; }; static SnapRect g_snapPreviewRect;
#endif
        static bool g_showDesktopActive; static std::vector<uint64_t> g_showDesktopMinimized; static TitleBarDoubleClickTracker g_titleBarDoubleClick;
        static bool g_altTabOverlayActive; static uint64_t g_altTabOverlayTicks; static int g_altTabCycleIndex;
        static bool g_taskbarCycleActive; static int g_taskbarCycleIndex; static bool g_keyboardMoveActive; static bool g_keyboardSizeActive; static int g_kbOrigX; static int g_kbOrigY; static int g_kbOrigW; static int g_kbOrigH;
        static DesktopConfigData g_cfg; static uint64_t g_lastItemClickTicks; static int g_lastItemIndex;
        static AppModelDemoWindowState g_appModelDemo;
        struct DesktopRenameState {
            bool active{false};
            int itemIndex{-1};
            std::string originalLayoutKey;
            std::string originalPath;
            std::string originalLabel;
            std::string buffer;
            size_t caretPos{0};
        };
        static DesktopRenameState g_desktopRename;
        static std::set<int> g_selectedDesktopIconIndices; static int g_lastSelectedDesktopIconIndex;
        static bool g_iconDragActive; static int g_iconDragIndex; static int g_iconDragOffX; static int g_iconDragOffY; static int g_iconDragStartX; static int g_iconDragStartY; static bool g_iconDragPending;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static bool g_iconSelectionDragPending; static bool g_iconSelectionDragActive; static int g_iconSelectionStartX; static int g_iconSelectionStartY; static int g_iconSelectionCurrentX; static int g_iconSelectionCurrentY; static bool g_iconSelectionAdditive;
#endif
        // Start menu keyboard/selection state
        static int g_startMenuSel; static int g_startMenuScroll;
        static bool g_startMenuAllProgs; // "All Programs" view
        static std::vector<std::string> g_startMenuAllProgsSorted; // Sorted app names
        static std::vector<std::string> g_startMenuAllProgsTargetIds; // Stable App Model ids parallel to labels
        static std::vector<std::string> g_startMenuPinnedRecent; // Start menu app pins/recent, separate from desktop files.
        static std::vector<std::string> g_startMenuPinnedRecentTargetIds; // Stable App Model ids parallel to labels
        // Taskbar menu state
        static bool g_taskbarMenuVisible;
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        static RECT g_taskbarMenuRect;
#else
        static SnapRect g_taskbarMenuRect;
#endif
        static int g_taskbarMenuSel; // selected item index

        // Video backend helpers
        static void initVideoBackend();
        static void feedVncFromBackend();
    };
} }
