#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <eventtoken.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/canvas_model.h"
#include "ui/d2d_renderer.h"
#include "ui/design_tokens.h"

struct ICoreWebView2;
struct ICoreWebView2Controller;
struct ICoreWebView2Environment;

namespace MobileCanvas {

using PortPeekCore::CanvasDeviceId;
using PortPeekCore::CanvasLayoutResult;
using PortPeekCore::CanvasScaleMode;
using PortPeekCore::CanvasServiceCandidate;
using PortPeekCore::CanvasStateKind;
using PortPeekCore::CanvasToolbarButtonId;
using PortPeekCore::CanvasToolbarItem;

struct CanvasScreenshotResult {
    bool succeeded = false;
    bool clipboardWritten = false;
    uint32_t widthPx = 0;
    uint32_t heightPx = 0;
    size_t pngByteCount = 0;
    std::wstring detail;
};

struct CanvasLifetimeToken {
    std::atomic<bool> alive{ true };
    uint64_t generation = 0;
};

class MobileCanvasManager {
public:
    static MobileCanvasManager& Instance();

    bool Initialize(HINSTANCE hInstance);
    void Shutdown();

    // Service-aware launch (0 -> empty state, 1 -> direct open, N -> compact picker).
    void OpenWithServices(const std::vector<CanvasServiceCandidate>& candidates,
                          const std::wstring& explicitUrl = L"",
                          const std::wstring& explicitTitle = L"");

    // Existing API retained for callers/tests.
    void ToggleCanvas(const std::wstring& customUrl = L"");
    void OpenCanvas(const std::wstring& targetUrl = L"");
    void CloseCanvas();

    bool IsOpen() const { return m_isOpen; }
    HWND GetHostHwnd() const { return m_hHostWnd; }
    CanvasStateKind GetStateKind() const { return m_state; }
    std::wstring GetCurrentUrl() const { return m_currentUrl; }
    std::wstring GetCurrentTitle() const { return m_currentTitle; }
    std::wstring GetWebView2Version() const { return m_webview2Version; }
    std::wstring GetUserDataDir() const { return m_userDataDir; }
    bool IsWebView2Available();
    bool IsWebView2Initialized() const { return m_webview != nullptr; }

    // Canvas controls (never reload page on rotate or scale change!)
    void Rotate();
    void CycleScale();
    void CycleDevice();
    void SelectDevice(CanvasDeviceId id);
    void SelectScale(CanvasScaleMode mode);
    void ToggleTopmost();
    void RefreshCanvas();
    void CaptureScreenshotToClipboard();
    void CaptureViewportScreenshotAsync(std::function<void(const CanvasScreenshotResult&)> onDone);

    // Theme integration
    void OnThemeChanged(bool isDark);
    void SetThemeOverride(int mode); // -1 follow app/system, 0 light, 1 dark

    // State queries
    bool IsLandscape() const { return m_isLandscape; }
    bool IsTopmost() const { return m_isTopmost; }
    CanvasDeviceId GetDeviceId() const { return m_deviceId; }
    CanvasScaleMode GetScaleMode() const { return m_scaleMode; }
    void GetCurrentViewportDimensions(int& outWidth, int& outHeight) const;
    std::wstring GetCurrentDeviceName() const;
    float GetCurrentScale() const;
    const CanvasLayoutResult& GetLayout() const { return m_layout; }
    const CanvasScreenshotResult& GetLastScreenshotResult() const { return m_lastScreenshot; }
    bool GetLastNavigationError(std::wstring& outText) const { outText = m_errorDetail; return !m_errorDetail.empty(); }

    // Isolated integration/verification helpers (used only by explicit test modes).
    void ShowEmptyState();
    void ShowServicePicker(const std::vector<CanvasServiceCandidate>& candidates);
    void ShowRuntimeMissingState();
    void ShowErrorState(CanvasStateKind kind, const std::wstring& detail);
    void OpenDropdown(CanvasToolbarButtonId which);
    void CloseDropdown();
    void ExecuteScriptForTest(const std::wstring& script, std::function<void(bool, const std::wstring&)> onDone);
    void SetUserDataDirOverrideForTest(const std::wstring& dir) { m_userDataDirOverride = dir; }
    void SetSimulateMissingRuntimeForTest(bool sim) { m_simulateMissingRuntime = sim; }
    void SetFeedbackForTest(const std::wstring& text, bool isError = false);
    bool RenderHostOverlayToPng(const std::wstring& outputPath, UINT dpi = 96);
    void SetOnNavigationReadyForTest(std::function<void(bool)> cb) { m_onNavReadyTest = std::move(cb); }

    // Read-only test helper: resolves the child WebView2 browser PID if initialized.
    uint32_t GetBrowserProcessId() const { return m_browserPid; }
    int GetOutstandingCallbackCount() const;
    double GetLastEnvInitMs() const { return m_lastEnvInitMs; }
    double GetLastCtrlCreateMs() const { return m_lastCtrlCreateMs; }
    double GetLastShotCdpMs() const { return m_lastShotCdpMs; }
    double GetLastShotDecodeClipMs() const { return m_lastShotDecodeClipMs; }
    void SetDontSetVisibleSizeForDiag(bool flag) { m_dontSetVisibleSize = flag; }
    void ReapplyEmulationForDiag() { ApplyCdpEmulation(); }
    void ShowTooltipForButton(int toolbarIdx);
    void HideTooltip();

private:
    MobileCanvasManager();
    ~MobileCanvasManager();

    MobileCanvasManager(const MobileCanvasManager&) = delete;
    MobileCanvasManager& operator=(const MobileCanvasManager&) = delete;

    static LRESULT CALLBACK HostWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK PopupWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    void LoadPreferences();
    void SavePreferences() const;
    PortPeekUi::ColorPalette CurrentPalette() const;
    bool EffectiveDarkMode() const;
    void ApplyDwmAndTheme();
    void EnsureHostWindow();
    void RecalculateAndApplyLayout(bool moveOrigin = false);
    void SyncWebViewBoundsAndVisibility();
    void BeginWebViewInitialization();
    void CleanupWebView();
    void ApplyCdpEmulation();
    void NavigateCurrentUrl();
    void CallCdpMethod(const wchar_t* method, const std::string& paramsJson,
                       std::function<void(bool, const std::string&)> onDone = nullptr);
    void HandleScreenshotCdpResult(bool ok, const std::string& resultJson,
                                   std::function<void(const CanvasScreenshotResult&)> onDone);
    bool WritePngToClipboard(const std::vector<uint8_t>& pngBytes, uint32_t& outW, uint32_t& outH, std::wstring& outErr);
    void ShowFeedback(const std::wstring& text, bool isError = false, double durationMs = 2400.0);
    void RequestPaint();
    void DrawHostScene(PortPeekUi::D2DRenderer& renderer, ID2D1RenderTarget* rt);
    void DrawPopupScene(PortPeekUi::D2DRenderer& renderer, ID2D1RenderTarget* rt);
    void DrawTooltipScene(PortPeekUi::D2DRenderer& renderer, ID2D1RenderTarget* rt);
    void DispatchToolbarButton(CanvasToolbarButtonId id);
    void DispatchOverlayClick(float xDip, float yDip);
    void HandlePopupSelection(int index);
    std::wstring ResolveUserDataDirectory() const;

    struct OverlayButton {
        CanvasToolbarButtonId kind = CanvasToolbarButtonId::None;
        PortPeekCore::CanvasRect rect;
        int actionId = 0; // 1: Retry, 2: Close, 3: Download WV2, 100+i: service picker row i
        std::wstring label;
    };

    struct PopupMenuItem {
        std::wstring label;
        std::wstring detail;
        bool checked = false;
        int commandId = 0;
    };

    HINSTANCE m_hInstance = nullptr;
    HWND m_hHostWnd = nullptr;
    HWND m_hPopupWnd = nullptr;
    HWND m_hTipWnd = nullptr;
    bool m_classRegistered = false;
    bool m_popupClassRegistered = false;
    bool m_tipClassRegistered = false;
    bool m_dontSetVisibleSize = true;
    std::wstring m_tipText;
    PortPeekUi::D2DRenderer m_tipRenderer;
    double m_lastEnvInitMs = 0.0;
    double m_lastCtrlCreateMs = 0.0;
    double m_lastShotCdpMs = 0.0;
    double m_lastShotDecodeClipMs = 0.0;
    void* m_wicFactoryRaw = nullptr; // Cached IWICImagingFactory* released on Shutdown
    bool m_isOpen = false;
    bool m_isInitializing = false;
    bool m_simulateMissingRuntime = false;
    UINT m_dpi = 96;
    int m_themeOverride = -1; // -1 follow app/system, 0 light, 1 dark
    bool m_appDarkMode = true;

    CanvasStateKind m_state = CanvasStateKind::Idle;
    CanvasDeviceId m_deviceId = CanvasDeviceId::IPhone16;
    bool m_isLandscape = false;
    CanvasScaleMode m_scaleMode = CanvasScaleMode::Fit;
    bool m_isTopmost = true;
    CanvasLayoutResult m_layout;
    std::vector<CanvasToolbarItem> m_toolbarItems;
    std::vector<OverlayButton> m_overlayButtons;
    std::vector<CanvasServiceCandidate> m_pickerCandidates;
    int m_pickerHoveredIdx = -1;
    int m_hoveredToolbarIdx = -1;
    int m_pressedToolbarIdx = -1;
    int m_focusedToolbarIdx = -1;
    bool m_showFocusRing = false;
    bool m_hasUserPosition = false;
    POINT m_userOriginPx = { 0, 0 };
    bool m_mouseTracking = false;

    // Dropdown popup state
    CanvasToolbarButtonId m_activeDropdown = CanvasToolbarButtonId::None;
    std::vector<PopupMenuItem> m_popupItems;
    int m_popupHoveredIdx = -1;
    PortPeekUi::D2DRenderer m_popupRenderer;

    // Inline feedback toast
    bool m_hasFeedback = false;
    bool m_feedbackIsError = false;
    std::wstring m_feedbackText;

    // Navigation & error state
    std::wstring m_currentUrl;
    std::wstring m_currentTitle;
    std::wstring m_errorDetail;
    std::wstring m_webview2Version;
    std::wstring m_userDataDir;
    std::wstring m_userDataDirOverride;
    CanvasScreenshotResult m_lastScreenshot;
    bool m_hasPendingNavigation = false;
    uint32_t m_browserPid = 0;

    // Renderer
    PortPeekUi::D2DRenderer m_renderer;

    // WebView2 COM ownership (never initialized before Canvas opens!)
    ICoreWebView2Environment* m_env = nullptr;
    ICoreWebView2Controller* m_controller = nullptr;
    ICoreWebView2* m_webview = nullptr;
    EventRegistrationToken m_tokNavStarting{};
    EventRegistrationToken m_tokNavCompleted{};
    EventRegistrationToken m_tokNewWindow{};
    EventRegistrationToken m_tokPermission{};
    EventRegistrationToken m_tokProcessFailed{};
    EventRegistrationToken m_tokTitleChanged{};
    EventRegistrationToken m_tokDownload{};
    bool m_hasDownloadToken = false;

    // Lifetime guard checked by every async WebView2 / CDP callback.
    std::shared_ptr<CanvasLifetimeToken> m_lifetime;
    uint64_t m_lifetimeGen = 0;
    std::function<void(bool)> m_onNavReadyTest;
};

} // namespace MobileCanvas
