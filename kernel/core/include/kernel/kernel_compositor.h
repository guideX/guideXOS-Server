//
// guideXOS Kernel Compositor
//
// Manages window rendering and input routing for kernel-mode GUI applications.
// This compositor provides basic window management when running in UEFI/bare-metal
// mode without the full guideXOSServer compositor.
//
// Copyright (c) 2026 guideXOS Server
//

#ifndef KERNEL_KERNEL_COMPOSITOR_H
#define KERNEL_KERNEL_COMPOSITOR_H

#include "kernel/types.h"
#include "kernel/kernel_app.h"
#include "../../../../taskbar_application_model_core.h"
#include "../../../../taskbar_customization_core.h"
#include "../../../../taskbar_visual_core.h"

namespace kernel {
namespace compositor {

// ============================================================
// Constants
// ============================================================

static const int MAX_WINDOWS = 16;
static const int TITLEBAR_HEIGHT = 24;
static const int BORDER_WIDTH = 1;
static const int BUTTON_SIZE = 16;
static const int BUTTON_GAP = 6;
static const int RESIZE_MARGIN = 8;
static const int MIN_WINDOW_WIDTH = 200;
static const int MIN_WINDOW_HEIGHT = 100;

// ============================================================
// Window Z-order management
// ============================================================

struct WindowEntry {
    app::KernelWindow* window;
    bool valid;
    
    WindowEntry() : window(nullptr), valid(false) {}
};

// ============================================================
// Hit test results
// ============================================================

enum class HitTestResult {
    None = 0,
    Client,
    Titlebar,
    CloseButton,
    MaximizeButton,
    MinimizeButton,
    ResizeCorner,
    Border
};

// ============================================================
// Drag/resize state
// ============================================================

struct DragState {
    bool active;
    uint32_t windowId;
    int startX, startY;
    int offsetX, offsetY;
    bool isResize;
    int resizeStartW, resizeStartH;
    
    DragState() : active(false), windowId(0), startX(0), startY(0),
                  offsetX(0), offsetY(0), isResize(false),
                  resizeStartW(0), resizeStartH(0) {}
};

// Forward declaration
class TaskbarManager;

// ============================================================
// Kernel Compositor (singleton)
// ============================================================

class KernelCompositor {
public:
    // Initialize the compositor
    static void init(uint32_t screenW, uint32_t screenH, uint32_t taskbarH);
    static void setWorkArea(uint32_t x, uint32_t y, uint32_t w, uint32_t h);
    // Reconcile windows, drag state, and the primary taskbar work area after
    // an explicitly committed QEMU-only display topology transaction.
    static void reconcileDisplayTopology(uint32_t screenW, uint32_t screenH);
    
    // Shutdown the compositor
    static void shutdown();
    
    // Register a window with the compositor
    static bool registerWindow(app::KernelWindow* window);
    
    // Unregister a window
    static void unregisterWindow(app::KernelWindow* window);
    
    // Get window by ID
    static app::KernelWindow* getWindow(uint32_t windowId);
    
    // Get focused window
    static app::KernelWindow* getFocusedWindow();
    
    // Set focus to a window
    static void setFocus(uint32_t windowId);
    
    // Bring window to front
    static void bringToFront(uint32_t windowId);
    
    // Window management
    static void minimizeWindow(uint32_t windowId);
    static void maximizeWindow(uint32_t windowId);
    static void restoreWindow(uint32_t windowId);
    static bool requestCloseWindow(uint32_t windowId);
    static void closeWindow(uint32_t windowId);
    static void minimizeWindowsForShowDesktop();
    static void restoreWindowsFromShowDesktop();
    
    // Hit testing
    static HitTestResult hitTest(int x, int y, app::KernelWindow** outWindow);
    
    // Input handling (call from desktop.cpp)
    static void handleMouseMove(int32_t mx, int32_t my);
    static void handleMouseDown(int32_t mx, int32_t my, uint8_t button);
    static void handleMouseUp(int32_t mx, int32_t my, uint8_t button);
    static void handleMouseWheel(int32_t mx, int32_t my, int8_t wheelDelta);
    static void handleKeyDown(uint32_t keyCode);
    static void handleKeyDownWithModifiers(uint32_t keyCode, uint32_t modifiers);
    static void handleKeyChar(char c);
    
    // Rendering
    static void drawAllWindows();
    static void drawWindow(app::KernelWindow* window);
    static void drawTitlebar(app::KernelWindow* window);
    static void drawWidget(app::Widget* widget, uint32_t winX, uint32_t winY);
    
    // Check if any windows are open
    static bool hasWindows();
    
    // Get window count
    static int getWindowCount();
    
    // Check if point is over any compositor window
    static bool isPointOverWindow(int32_t x, int32_t y);
    
    // Check if a button press is active (for routing mouse up events)
    static bool isButtonPressActive();
    
    // Generate unique window ID
    static uint32_t generateWindowId();
    
    // Allow TaskbarManager to access private members
    friend class TaskbarManager;
    
private:
    // Window list (z-ordered, back to front)
    static WindowEntry s_windows[MAX_WINDOWS];
    static int s_windowCount;
    static uint32_t s_focusedWindowId;
    static uint32_t s_nextWindowId;
    
    // Screen dimensions
    static uint32_t s_screenW;
    static uint32_t s_screenH;
    static uint32_t s_taskbarH;
    static uint32_t s_workX;
    static uint32_t s_workY;
    static uint32_t s_workW;
    static uint32_t s_workH;
    
    // Drag/resize state
    static DragState s_dragState;
    
    // Hover state
    static uint32_t s_hoverWindowId;
    static HitTestResult s_hoverResult;
    
    // Button press tracking (to ensure mouse up is sent even if mouse moved)
    static bool s_buttonPressActive;
    static uint32_t s_showDesktopMinimized[MAX_WINDOWS];
    static int s_showDesktopMinimizedCount;
    
    // Initialization flag
    static bool s_initialized;
    
    // Helper: find window index
    static int findWindowIndex(uint32_t windowId);
    
    // Helper: update window hover states
    static void updateHoverStates(int mx, int my);
    
    // Helper: clear all hover states for a window
    static void clearHoverStates(app::KernelWindow* window);
    
    // Drawing helpers
    static void drawButton(uint32_t x, uint32_t y, uint32_t w, uint32_t h, 
                           uint32_t bgColor, uint32_t borderColor, 
                           const char* text, uint32_t textColor);
    static void drawRect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color);
    static void fillRect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color);
    static void drawText(uint32_t x, uint32_t y, const char* text, uint32_t color, int scale = 1);
    static void drawTextCentered(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                 const char* text, uint32_t color, int scale = 1);
    static void hline(uint32_t x, uint32_t y, uint32_t w, uint32_t color);
    static void vline(uint32_t x, uint32_t y, uint32_t h, uint32_t color);
    
    // Color helpers
    static uint32_t rgb(uint8_t r, uint8_t g, uint8_t b);
    static uint32_t blend(uint32_t c1, uint32_t c2, uint8_t alpha);
};

// ============================================================
// Taskbar integration
// ============================================================

struct TaskbarButton {
    uint32_t windowId;
    char appId[app::MAX_APP_ID];
    char title[app::MAX_TITLE_LEN];
    uint32_t windowIds[MAX_WINDOWS];
    char windowTitles[MAX_WINDOWS][app::MAX_TITLE_LEN];
    uint32_t iconColor;
    int windowCount;
    bool pinned;
    bool relaunchable;
    bool missingApplication;
    bool running;
    bool minimized;
    bool active;
    bool hover;
    bool overflowEntry;
    gxos::gui::TaskbarActivity activity;
    int x, y, w, h;
    
    TaskbarButton() : windowId(0), iconColor(0xFF4690C8), windowCount(0),
                      pinned(false), relaunchable(false), missingApplication(false),
                      running(false), minimized(false), active(false), hover(false), overflowEntry(false),
                      x(0), y(0), w(0), h(0) {
        appId[0] = '\0';
        title[0] = '\0';
        for (int i = 0; i < MAX_WINDOWS; ++i) {
            windowIds[i] = 0;
            windowTitles[i][0] = '\0';
        }
    }
};

enum class TaskbarPinPersistenceState : uint8_t {
    Ready,
    Unsupported,
    StorageFailure
};

class TaskbarManager {
public:
    static void init(uint32_t screenW, uint32_t screenH, uint32_t taskbarH, uint32_t startX);
    static void setLayout(uint32_t taskbarX, uint32_t taskbarY, uint32_t taskbarW, uint32_t taskbarH,
                          bool vertical, uint32_t buttonStartX, uint32_t buttonStartY);
    static void setPresentation(gxos::gui::TaskbarSizeMode size, bool showLabels,
                                bool showActivity, bool showPreviews, bool taskbarVisible);
    static void updateButtons();
    static void drawButtons();
    static bool handleClick(int32_t mx, int32_t my);
    static void updateHover(int32_t mx, int32_t my);
    static bool handlePointerDown(int32_t mx, int32_t my, uint8_t button);
    static bool handleKeyDown(uint32_t keyCode);
    static bool handleMenuHover(int32_t mx, int32_t my);
    static bool handleWheel(int32_t mx, int32_t my, int8_t wheelDelta);
    static bool setActivity(const char* appId, uint32_t windowId,
                            gxos::gui::TaskbarProgressState progress, uint8_t percent, bool attention);
    static bool clearActivity(const char* appId, uint32_t windowId);
    static void acknowledgeActivity(const char* appId, uint32_t windowId);
    static bool beginFileOperationActivity(uint32_t ownerWindowId);
    static bool updateFileOperationActivity(gxos::gui::TaskbarProgressState progress, uint8_t percent);
    static void endFileOperationActivity(uint32_t ownerWindowId);
    static bool menuVisible();
    static bool menuContainsPoint(int32_t mx, int32_t my);
    static bool isTaskbarButtonAt(int32_t mx, int32_t my);
    static void closeMenu();
    // TASKBAR-VISUAL1: record the pointer and primary-button state for hover
    // and pressed feedback. Returns a key that changes whenever that feedback
    // changes, so callers can redraw only on visual transitions.
    static uint32_t updatePointerVisuals(int32_t mx, int32_t my, bool primaryPressedEdge, bool primaryHeld);
    // TASKBAR-VISUAL2: button transitions. The desktop sets the clock before
    // drawing and keeps redrawing while visualsAnimating() reports true.
    static void setVisualTime(uint32_t nowMs);
    static bool visualsAnimating(uint32_t nowMs);
    static void setReducedMotion(bool reduced);

private:
    static const int MAX_TASKBAR_PINS = 8;
    static const int MAX_TASKBAR_BUTTONS = MAX_WINDOWS + MAX_TASKBAR_PINS;
    static const int MAX_TASKBAR_DISPLAY_BUTTONS = MAX_TASKBAR_BUTTONS + 1;
    static const int MAX_TASKBAR_MENU_ITEMS = MAX_WINDOWS + 8;
    static TaskbarButton s_buttons[MAX_TASKBAR_DISPLAY_BUTTONS];
    static int s_buttonCount;
    static uint32_t s_screenW;
    static uint32_t s_screenH;
    static uint32_t s_taskbarH;
    static uint32_t s_startX;
    static uint32_t s_taskbarX;
    static uint32_t s_taskbarY;
    static uint32_t s_taskbarW;
    static bool s_vertical;
    static gxos::gui::TaskbarSizeMode s_sizeMode;
    static bool s_showLabels;
    static bool s_showActivity;
    static bool s_showPreviews;
    static bool s_taskbarVisible;
    static uint32_t s_startY;
    static int32_t s_mouseX;
    static int32_t s_mouseY;
    static gxos::gui::TaskbarPressTracker s_press;
    static gxos::gui::TaskbarButtonTransitions s_transitions;
    static uint32_t s_visualNowMs;
    static char s_pinnedAppIds[MAX_TASKBAR_PINS][app::MAX_APP_ID];
    static int s_pinCount;
    static TaskbarPinPersistenceState s_pinPersistence;
    static gxos::gui::TaskbarPinStoreLoadGate s_pinLoadGate;
    static bool s_pinStoreCorrupt;
    static gxos::gui::TaskbarActivityStore s_activityStore;
    static uint32_t s_fileOperationOwnerWindowId;
    static int s_visibleButtonCount;
    static int s_overflowFirstIndex;
    static int s_previewButtonIndex;
    static uint32_t s_previewWindowIds[4];
    static int s_previewWindowCount;
    static int s_previewX, s_previewY, s_previewW, s_previewH;
    static int s_previewCardX[4], s_previewCardY[4], s_previewCardW[4], s_previewCardH[4];

    enum class MenuCommand : uint8_t {
        None,
        ActivateWindow,
        MinimizeWindow,
        ToggleMaximizeWindow,
        CloseWindow,
        CloseAllWindows,
        PinApp,
        UnpinApp,
        LaunchApp,
        SelectOverflowEntry
    };

    struct MenuItem {
        char label[64];
        uint32_t windowId;
        char appId[app::MAX_APP_ID];
        MenuCommand command;
        bool enabled;
    };

    static MenuItem s_menuItems[MAX_TASKBAR_MENU_ITEMS];
    static int s_menuItemCount;
    static int s_menuHover;
    static int s_menuScroll;
    static int s_menuX;
    static int s_menuY;
    static int s_menuW;
    static int s_menuH;
    static bool s_menuOpen;
    static char s_menuAppId[app::MAX_APP_ID];

    static void loadPinnedApplications();
    static void ensurePinnedApplicationsLoaded();
    static bool savePinnedApplications();
    static bool pinApplication(const char* appId);
    static bool unpinApplication(const char* appId);
    static void openMenuForButton(int buttonIndex, int32_t mx, int32_t my);
    static void openOverflowMenu(int32_t mx, int32_t my);
    static void updatePreviewLayout();
    static bool previewContainsPoint(int32_t mx, int32_t my);
    static int previewCardAt(int32_t mx, int32_t my);
    static void closePreview();
    static void appendMenuItem(const char* label, MenuCommand command, uint32_t windowId = 0, bool enabled = true);
    static void layoutMenu(int32_t anchorX, int32_t anchorY);
    static int menuVisibleRowCount();
    static int menuItemAt(int32_t mx, int32_t my);
    static void dispatchMenuItem(int index);
    static void activateWindow(uint32_t windowId);
    static int findButtonAt(int32_t mx, int32_t my);
};

} // namespace compositor
} // namespace kernel

#endif // KERNEL_KERNEL_COMPOSITOR_H
