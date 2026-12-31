#include "canvas.h"

#include "config.h"
#include "theme.h"
#include "ui/icons.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <WebView2.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "WebView2LoaderStatic.lib")

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif

namespace MobileCanvas {

namespace {

using Microsoft::WRL::ComPtr;
using PortPeekCore::CanvasDeviceId;
using PortPeekCore::CanvasLayoutInput;
using PortPeekCore::CanvasRect;
using PortPeekCore::CanvasScaleMode;
using PortPeekCore::CanvasStateKind;
using PortPeekCore::CanvasToolbarButtonId;
using PortPeekCore::UiIconId;
using PortPeekUi::ColorPalette;
using PortPeekUi::ColorRgba;
using PortPeekUi::D2DRenderer;
using PortPeekUi::TextRole;

constexpr wchar_t HOST_WINDOW_CLASS[]  = L"PortPeek_MobileCanvas_Host_Class";
constexpr wchar_t POPUP_WINDOW_CLASS[] = L"PortPeek_MobileCanvas_Popup_Class";
constexpr wchar_t TIP_WINDOW_CLASS[]   = L"PortPeek_MobileCanvas_Tip_Class";
constexpr UINT_PTR FEEDBACK_TIMER_ID   = 701;

std::atomic<int> g_outstandingCallbacks{ 0 };

double SteadyNowMs() {
    static LARGE_INTEGER freq = []() { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart > 0 ? freq.QuadPart : 1);
}
constexpr float kToolbarHeightDip      = 40.0f;
constexpr float kBezelSideDip          = 6.0f;
constexpr float kBezelBottomDip        = 6.0f;
constexpr float kOuterRadiusDip        = 14.0f;

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n, nullptr, nullptr);
    return out;
}

int DipToPx(float dip, UINT dpi) {
    return static_cast<int>(std::lround(dip * (static_cast<float>(dpi > 0 ? dpi : 96) / 96.0f)));
}

float PxToDip(int px, UINT dpi) {
    return static_cast<float>(px) * 96.0f / static_cast<float>(dpi > 0 ? dpi : 96);
}

// Minimal ref-counted COM callback helper (zero WRL event.h dependencies).
template <typename Interface, typename Fn>
class ComCallback final : public Interface {
public:
    explicit ComCallback(Fn fn) : m_fn(std::move(fn)) { ++g_outstandingCallbacks; }
    ~ComCallback() { --g_outstandingCallbacks; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == __uuidof(Interface)) {
            *ppv = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(--m_ref);
        if (r == 0) delete this;
        return r;
    }
    // Invoke specializations below
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT a, ICoreWebView2Environment* b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT a, ICoreWebView2Controller* b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT a, LPCWSTR b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* a, ICoreWebView2NavigationStartingEventArgs* b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* a, ICoreWebView2NavigationCompletedEventArgs* b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* a, ICoreWebView2NewWindowRequestedEventArgs* b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* a, ICoreWebView2PermissionRequestedEventArgs* b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* a, ICoreWebView2ProcessFailedEventArgs* b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* a, IUnknown* b) { return m_fn(a, b); }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* a, ICoreWebView2DownloadStartingEventArgs* b) { return m_fn(a, b); }

private:
    std::atomic<long> m_ref{ 1 };
    Fn m_fn;
};

template <typename Interface, typename Fn>
ComPtr<Interface> MakeCallback(Fn fn) {
    ComPtr<Interface> p;
    p.Attach(new ComCallback<Interface, Fn>(std::move(fn)));
    return p;
}

std::wstring WebErrorFriendlyText(COREWEBVIEW2_WEB_ERROR_STATUS status, CanvasStateKind& outKind) {
    outKind = CanvasStateKind::ServerError;
    switch (status) {
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_COMMON_NAME_IS_INCORRECT:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_EXPIRED:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CLIENT_CERTIFICATE_CONTAINS_ERRORS:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_REVOKED:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_IS_INVALID:
        outKind = CanvasStateKind::CertError;
        return L"TLS certificate verification failed. PortPeek does not bypass certificate checks.";
    case COREWEBVIEW2_WEB_ERROR_STATUS_CANNOT_CONNECT:
    case COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_RESET:
    case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_ABORTED:
        return L"Could not connect to the local server. Make sure it is running and retry.";
    case COREWEBVIEW2_WEB_ERROR_STATUS_TIMEOUT:
        return L"The local server took too long to respond.";
    case COREWEBVIEW2_WEB_ERROR_STATUS_DISCONNECTED:
        return L"Network connection was interrupted.";
    default:
        return L"Failed to load the selected service.";
    }
}

void DrawFillRound(ID2D1RenderTarget* rt, D2DRenderer& r, const D2D1_RECT_F& rc, float rad, const ColorRgba& c) {
    if (auto* b = r.GetBrush(rt, c)) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(rc, rad, rad), b);
    }
}

void DrawStrokeRound(ID2D1RenderTarget* rt, D2DRenderer& r, const D2D1_RECT_F& rc, float rad, const ColorRgba& c, float w = 1.0f) {
    if (auto* b = r.GetBrush(rt, c)) {
        D2D1_RECT_F inset = D2D1::RectF(rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(inset, rad, rad), b, w);
    }
}

} // namespace

MobileCanvasManager& MobileCanvasManager::Instance() {
    static MobileCanvasManager instance;
    return instance;
}

MobileCanvasManager::MobileCanvasManager() {
    m_lifetime = std::make_shared<CanvasLifetimeToken>();
}

MobileCanvasManager::~MobileCanvasManager() {
    Shutdown();
}

bool MobileCanvasManager::Initialize(HINSTANCE hInstance) {
    m_hInstance = hInstance;
    LoadPreferences();

    if (!m_classRegistered) {
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = HostWndProc;
        wc.hInstance = hInstance;
        wc.lpszClassName = HOST_WINDOW_CLASS;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.style = CS_HREDRAW | CS_VREDRAW;
        if (RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            m_classRegistered = true;
        }
    }
    if (!m_popupClassRegistered) {
        WNDCLASSEXW pw = { sizeof(pw) };
        pw.lpfnWndProc = PopupWndProc;
        pw.hInstance = hInstance;
        pw.lpszClassName = POPUP_WINDOW_CLASS;
        pw.hCursor = LoadCursor(nullptr, IDC_ARROW);
        pw.hbrBackground = nullptr;
        if (RegisterClassExW(&pw) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            m_popupClassRegistered = true;
        }
    }

    // Demand-loaded rule: DO NOT initialize WebView2 or create any browser process here!
    return true;
}

void MobileCanvasManager::Shutdown() {
    CloseCanvas();
    if (m_wicFactoryRaw) {
        static_cast<IWICImagingFactory*>(m_wicFactoryRaw)->Release();
        m_wicFactoryRaw = nullptr;
    }
    m_popupRenderer.DetachHwnd();
    m_tipRenderer.DetachHwnd();
    m_renderer.DetachHwnd();
    if (m_hInstance && m_tipClassRegistered) {
        UnregisterClassW(TIP_WINDOW_CLASS, m_hInstance);
        m_tipClassRegistered = false;
    }
    if (m_hInstance && m_popupClassRegistered) {
        UnregisterClassW(POPUP_WINDOW_CLASS, m_hInstance);
        m_popupClassRegistered = false;
    }
    if (m_hInstance && m_classRegistered) {
        UnregisterClassW(HOST_WINDOW_CLASS, m_hInstance);
        m_classRegistered = false;
    }
}

int MobileCanvasManager::GetOutstandingCallbackCount() const {
    return g_outstandingCallbacks.load();
}

void MobileCanvasManager::LoadPreferences() {
    const auto p = PortPeekCore::SanitizeCanvasPreferences(
        ConfigManager::GetCanvasDevice(),
        ConfigManager::GetCanvasLandscape(),
        ConfigManager::GetCanvasScaleMode(),
        ConfigManager::GetCanvasTopmost());
    m_deviceId = p.device;
    m_isLandscape = p.landscape;
    m_scaleMode = p.scaleMode;
    m_isTopmost = p.topmost;
}

void MobileCanvasManager::SavePreferences() const {
    ConfigManager::SetCanvasDevice(static_cast<int>(m_deviceId));
    ConfigManager::SetCanvasLandscape(m_isLandscape);
    ConfigManager::SetCanvasScaleMode(static_cast<int>(m_scaleMode));
    ConfigManager::SetCanvasTopmost(m_isTopmost);
}

bool MobileCanvasManager::EffectiveDarkMode() const {
    if (m_themeOverride == 1) return true;
    if (m_themeOverride == 0) return false;
    return ThemeManager::Instance().IsSystemDarkModeActive();
}

ColorPalette MobileCanvasManager::CurrentPalette() const {
    return PortPeekUi::ResolvePalette(EffectiveDarkMode(), PortPeekUi::IsSystemHighContrastActive());
}

void MobileCanvasManager::OnThemeChanged(bool isDark) {
    m_appDarkMode = isDark;
    if (m_hHostWnd) {
        ApplyDwmAndTheme();
        RequestPaint();
    }
    if (m_hPopupWnd) InvalidateRect(m_hPopupWnd, nullptr, FALSE);
}

void MobileCanvasManager::SetThemeOverride(int mode) {
    m_themeOverride = mode;
    if (m_hHostWnd) {
        ApplyDwmAndTheme();
        RequestPaint();
    }
}

void MobileCanvasManager::ApplyDwmAndTheme() {
    if (!m_hHostWnd) return;
    const auto pal = CurrentPalette();
    DWORD corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(m_hHostWnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    BOOL bDark = pal.isDark ? TRUE : FALSE;
    DwmSetWindowAttribute(m_hHostWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &bDark, sizeof(bDark));
    COLORREF borderCol = pal.border.ToColorRef();
    DwmSetWindowAttribute(m_hHostWnd, DWMWA_BORDER_COLOR, &borderCol, sizeof(borderCol));

    if (m_controller) {
        ComPtr<ICoreWebView2Controller2> c2;
        if (SUCCEEDED(m_controller->QueryInterface(IID_PPV_ARGS(&c2))) && c2) {
            COREWEBVIEW2_COLOR bg{};
            bg.A = 255;
            bg.R = static_cast<BYTE>(std::lround(pal.background.r * 255.0f));
            bg.G = static_cast<BYTE>(std::lround(pal.background.g * 255.0f));
            bg.B = static_cast<BYTE>(std::lround(pal.background.b * 255.0f));
            c2->put_DefaultBackgroundColor(bg);
        }
    }
}

bool MobileCanvasManager::IsWebView2Available() {
    if (m_simulateMissingRuntime) {
        m_webview2Version.clear();
        return false;
    }
    LPWSTR ver = nullptr;
    HRESULT hr = GetAvailableCoreWebView2BrowserVersionString(nullptr, &ver);
    if (SUCCEEDED(hr) && ver && *ver) {
        m_webview2Version = ver;
        CoTaskMemFree(ver);
        return true;
    }
    if (ver) CoTaskMemFree(ver);
    m_webview2Version.clear();
    return false;
}

std::wstring MobileCanvasManager::ResolveUserDataDirectory() const {
    if (!m_userDataDirOverride.empty()) return m_userDataDirOverride;
    wchar_t localApp[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localApp)) && localApp[0]) {
        return std::wstring(localApp) + L"\\PortPeek\\WebView2";
    }
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    return std::wstring(tmp) + L"PortPeek\\WebView2";
}

void MobileCanvasManager::GetCurrentViewportDimensions(int& outWidth, int& outHeight) const {
    const auto& preset = PortPeekCore::GetCanvasDevicePreset(m_deviceId);
    outWidth = m_isLandscape ? preset.cssHeight : preset.cssWidth;
    outHeight = m_isLandscape ? preset.cssWidth : preset.cssHeight;
}

std::wstring MobileCanvasManager::GetCurrentDeviceName() const {
    return PortPeekCore::GetCanvasDevicePreset(m_deviceId).displayName;
}

float MobileCanvasManager::GetCurrentScale() const {
    if (m_scaleMode == CanvasScaleMode::Fit) return m_layout.effectivePreviewScale;
    return PortPeekCore::CanvasScaleModeFactor(m_scaleMode);
}

void MobileCanvasManager::EnsureHostWindow() {
    if (m_hHostWnd && IsWindow(m_hHostWnd)) {
        SetForegroundWindow(m_hHostWnd);
        return;
    }
    if (!m_hInstance) m_hInstance = GetModuleHandleW(nullptr);
    Initialize(m_hInstance);

    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(hMon, &mi);

    typedef UINT(WINAPI* PFN_GetDpiForMonitor)(HMONITOR, int, UINT*, UINT*);
    static auto pGetDpi = reinterpret_cast<PFN_GetDpiForMonitor>(
        GetProcAddress(GetModuleHandleW(L"shcore.dll"), "GetDpiForMonitor"));
    UINT dpiX = 96, dpiY = 96;
    if (pGetDpi && SUCCEEDED(pGetDpi(hMon, 0, &dpiX, &dpiY)) && dpiX >= 72) {
        m_dpi = dpiX;
    } else {
        m_dpi = 96;
    }

    RecalculateAndApplyLayout(true);

    m_hHostWnd = CreateWindowExW(
        m_isTopmost ? (WS_EX_TOPMOST | WS_EX_APPWINDOW) : WS_EX_APPWINDOW,
        HOST_WINDOW_CLASS,
        L"PortPeek Mobile Canvas",
        WS_POPUP | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX,
        m_layout.windowLeftPx, m_layout.windowTopPx,
        m_layout.windowWidthPx, m_layout.windowHeightPx,
        nullptr, nullptr, m_hInstance, nullptr);
    if (!m_hHostWnd) return;

    m_renderer.InitializeFactories();
    m_renderer.AttachHwnd(m_hHostWnd, m_dpi);
    ApplyDwmAndTheme();
    ShowWindow(m_hHostWnd, SW_SHOW);
    UpdateWindow(m_hHostWnd);
    m_isOpen = true;
}

void MobileCanvasManager::RecalculateAndApplyLayout(bool moveOrigin) {
    HMONITOR hMon = nullptr;
    if (m_hHostWnd && IsWindow(m_hHostWnd)) {
        hMon = MonitorFromWindow(m_hHostWnd, MONITOR_DEFAULTTONEAREST);
    } else {
        POINT pt{};
        GetCursorPos(&pt);
        hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(hMon, &mi);

    CanvasLayoutInput in;
    in.device = m_deviceId;
    in.landscape = m_isLandscape;
    in.scaleMode = m_scaleMode;
    in.dpiScale = static_cast<float>(m_dpi) / 96.0f;
    in.workAreaLeftPx = static_cast<float>(mi.rcWork.left);
    in.workAreaTopPx = static_cast<float>(mi.rcWork.top);
    in.workAreaRightPx = static_cast<float>(mi.rcWork.right);
    in.workAreaBottomPx = static_cast<float>(mi.rcWork.bottom);
    in.toolbarHeightDip = kToolbarHeightDip;
    in.bezelSideDip = kBezelSideDip;
    in.bezelBottomDip = kBezelBottomDip;
    if (!moveOrigin && m_hasUserPosition) {
        in.hasPreferredOrigin = true;
        in.preferredLeftPx = static_cast<float>(m_userOriginPx.x);
        in.preferredTopPx = static_cast<float>(m_userOriginPx.y);
    }

    m_layout = PortPeekCore::ComputeCanvasLayout(in);
    m_toolbarItems = PortPeekCore::BuildCanvasToolbarLayout(m_layout.windowWidthDip, kToolbarHeightDip);

    if (m_hHostWnd && IsWindow(m_hHostWnd)) {
        HWND insertAfter = m_isTopmost ? HWND_TOPMOST : HWND_NOTOPMOST;
        UINT flags = SWP_NOACTIVATE;
        if (moveOrigin) flags |= SWP_SHOWWINDOW;
        SetWindowPos(m_hHostWnd, insertAfter,
                     m_layout.windowLeftPx, m_layout.windowTopPx,
                     m_layout.windowWidthPx, m_layout.windowHeightPx, flags);
        m_renderer.Resize(static_cast<UINT>(m_layout.windowWidthPx), static_cast<UINT>(m_layout.windowHeightPx), m_dpi);
        SyncWebViewBoundsAndVisibility();
        RequestPaint();
    }
}

void MobileCanvasManager::SyncWebViewBoundsAndVisibility() {
    if (!m_controller) return;
    const bool show = (m_state == CanvasStateKind::Ready || m_state == CanvasStateKind::Loading);
    RECT bounds{
        m_layout.contentLeftPx,
        m_layout.contentTopPx,
        m_layout.contentLeftPx + m_layout.contentWidthPx,
        m_layout.contentTopPx + m_layout.contentHeightPx
    };
    m_controller->put_Bounds(bounds);
    m_controller->put_IsVisible(show ? TRUE : FALSE);
}

void MobileCanvasManager::OpenWithServices(
    const std::vector<CanvasServiceCandidate>& candidates,
    const std::wstring& explicitUrl,
    const std::wstring& explicitTitle) {
    if (!explicitUrl.empty()) {
        if (!PortPeekCore::IsCanvasAllowedUrl(explicitUrl)) {
            m_currentUrl.clear();
            ShowErrorState(CanvasStateKind::ServerError, L"Only HTTP and HTTPS local web services can be previewed.");
            return;
        }
        m_currentTitle = explicitTitle;
        OpenCanvas(explicitUrl);
        return;
    }

    const auto eligible = PortPeekCore::FilterCanvasCandidates(candidates);
    if (eligible.empty()) {
        ShowEmptyState();
    } else if (eligible.size() == 1) {
        m_currentTitle = eligible[0].displayName;
        OpenCanvas(eligible[0].url);
    } else {
        ShowServicePicker(eligible);
    }
}

void MobileCanvasManager::ToggleCanvas(const std::wstring& customUrl) {
    if (m_isOpen) {
        CloseCanvas();
    } else if (!customUrl.empty()) {
        OpenCanvas(customUrl);
    } else {
        ShowEmptyState();
    }
}

void MobileCanvasManager::OpenCanvas(const std::wstring& targetUrl) {
    if (!PortPeekCore::IsCanvasAllowedUrl(targetUrl)) {
        ShowErrorState(CanvasStateKind::ServerError, L"A valid local HTTP or HTTPS URL is required to open Mobile Canvas.");
        return;
    }

    const bool alreadyOpen = m_isOpen && m_hHostWnd && IsWindow(m_hHostWnd);
    m_currentUrl = targetUrl;
    m_errorDetail.clear();
    CloseDropdown();
    EnsureHostWindow();
    if (!m_hHostWnd) return;

    if (!IsWebView2Available()) {
        ShowRuntimeMissingState();
        return;
    }

    m_state = CanvasStateKind::Initializing;
    m_hasPendingNavigation = true;
    RecalculateAndApplyLayout(!alreadyOpen);
    SyncWebViewBoundsAndVisibility();
    RequestPaint();

    if (m_webview) {
        ApplyCdpEmulation();
        NavigateCurrentUrl();
    } else if (!m_isInitializing) {
        BeginWebViewInitialization();
    }
}

void MobileCanvasManager::ShowEmptyState() {
    CloseDropdown();
    CleanupWebView();
    m_currentUrl.clear();
    m_errorDetail.clear();
    m_state = CanvasStateKind::EmptyNoServices;
    EnsureHostWindow();
    RecalculateAndApplyLayout(true);
    RequestPaint();
}

void MobileCanvasManager::ShowServicePicker(const std::vector<CanvasServiceCandidate>& candidates) {
    CloseDropdown();
    m_pickerCandidates = PortPeekCore::FilterCanvasCandidates(candidates);
    m_pickerHoveredIdx = -1;
    m_errorDetail.clear();
    m_state = CanvasStateKind::ServicePicker;
    EnsureHostWindow();
    SyncWebViewBoundsAndVisibility();
    RecalculateAndApplyLayout(true);
    RequestPaint();
}

void MobileCanvasManager::ShowRuntimeMissingState() {
    CloseDropdown();
    CleanupWebView();
    m_state = CanvasStateKind::RuntimeMissing;
    m_errorDetail = L"Microsoft Edge WebView2 Evergreen Runtime is not installed on this device.";
    EnsureHostWindow();
    RecalculateAndApplyLayout(false);
    RequestPaint();
}

void MobileCanvasManager::ShowErrorState(CanvasStateKind kind, const std::wstring& detail) {
    CloseDropdown();
    m_state = kind;
    m_errorDetail = detail;
    EnsureHostWindow();
    SyncWebViewBoundsAndVisibility();
    RecalculateAndApplyLayout(false);
    RequestPaint();
}

void MobileCanvasManager::CleanupWebView() {
    // Invalidate all in-flight callbacks first.
    if (m_lifetime) m_lifetime->alive.store(false);
    ++m_lifetimeGen;
    m_lifetime = std::make_shared<CanvasLifetimeToken>();
    m_lifetime->generation = m_lifetimeGen;
    m_isInitializing = false;
    m_browserPid = 0;

    if (m_webview) {
        m_webview->remove_NavigationStarting(m_tokNavStarting);
        m_webview->remove_NavigationCompleted(m_tokNavCompleted);
        m_webview->remove_NewWindowRequested(m_tokNewWindow);
        m_webview->remove_PermissionRequested(m_tokPermission);
        m_webview->remove_ProcessFailed(m_tokProcessFailed);
        m_webview->remove_DocumentTitleChanged(m_tokTitleChanged);
        if (m_hasDownloadToken) {
            ComPtr<ICoreWebView2_4> wv4;
            if (SUCCEEDED(m_webview->QueryInterface(IID_PPV_ARGS(&wv4))) && wv4) {
                wv4->remove_DownloadStarting(m_tokDownload);
            }
            m_hasDownloadToken = false;
        }
        m_webview->Release();
        m_webview = nullptr;
    }
    if (m_controller) {
        m_controller->Close();
        m_controller->Release();
        m_controller = nullptr;
    }
    if (m_env) {
        m_env->Release();
        m_env = nullptr;
    }
}

void MobileCanvasManager::CloseCanvas() {
    HideTooltip();
    CloseDropdown();
    CleanupWebView();
    if (m_hHostWnd && IsWindow(m_hHostWnd)) {
        KillTimer(m_hHostWnd, FEEDBACK_TIMER_ID);
        m_renderer.DetachHwnd();
        DestroyWindow(m_hHostWnd);
    }
    m_hHostWnd = nullptr;
    m_isOpen = false;
    m_state = CanvasStateKind::Idle;
    m_hasFeedback = false;
    m_mouseTracking = false;
    m_hoveredToolbarIdx = -1;
    m_pressedToolbarIdx = -1;
}

void MobileCanvasManager::BeginWebViewInitialization() {
    if (m_isInitializing || !m_hHostWnd) return;
    m_isInitializing = true;
    m_userDataDir = ResolveUserDataDirectory();
    std::error_code ec;
    std::filesystem::create_directories(m_userDataDir, ec);

    const auto token = m_lifetime;
    const double tEnvStart = SteadyNowMs();
    auto envHandler = MakeCallback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [this, token, tEnvStart](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (!token->alive.load() || token->generation != m_lifetimeGen || !m_hHostWnd) return S_OK;
            m_lastEnvInitMs = SteadyNowMs() - tEnvStart;
            if (FAILED(hr) || !env) {
                m_isInitializing = false;
                ShowErrorState(CanvasStateKind::ServerError, L"Could not initialize WebView2 environment.");
                return S_OK;
            }
            m_env = env;
            m_env->AddRef();

            const double tCtrlStart = SteadyNowMs();
            auto ctrlHandler = MakeCallback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this, token, tCtrlStart](HRESULT chr, ICoreWebView2Controller* controller) -> HRESULT {
                    if (!token->alive.load() || token->generation != m_lifetimeGen || !m_hHostWnd) {
                        if (controller) controller->Close();
                        return S_OK;
                    }
                    m_lastCtrlCreateMs = SteadyNowMs() - tCtrlStart;
                    m_isInitializing = false;
                    if (FAILED(chr) || !controller) {
                        ShowErrorState(CanvasStateKind::ServerError, L"Could not create WebView2 controller.");
                        return S_OK;
                    }
                    m_controller = controller;
                    m_controller->AddRef();

                    if (FAILED(m_controller->get_CoreWebView2(&m_webview)) || !m_webview) {
                        ShowErrorState(CanvasStateKind::ServerError, L"Could not acquire WebView2 instance.");
                        return S_OK;
                    }

                    UINT32 bpid = 0;
                    if (SUCCEEDED(m_webview->get_BrowserProcessId(&bpid))) {
                        m_browserPid = bpid;
                    }

                    // Strict privacy & security hardening: NO web messaging, NO host objects, NO built-in error page.
                    ComPtr<ICoreWebView2Settings> settings;
                    if (SUCCEEDED(m_webview->get_Settings(&settings)) && settings) {
                        settings->put_IsWebMessageEnabled(FALSE);
                        settings->put_AreHostObjectsAllowed(FALSE);
                        settings->put_IsStatusBarEnabled(FALSE);
                        settings->put_IsBuiltInErrorPageEnabled(FALSE);
                        settings->put_IsZoomControlEnabled(FALSE);
                        settings->put_AreDefaultContextMenusEnabled(TRUE);
                        settings->put_AreDefaultScriptDialogsEnabled(TRUE);
                    }

                    // Keep zoom strictly at 1.0 (preview scaling uses CDP scale so CSS viewport never changes).
                    m_controller->put_ZoomFactor(1.0);
                    ApplyDwmAndTheme();

                    // Event handlers (all revoked cleanly in CleanupWebView)
                    m_webview->add_NavigationStarting(
                        MakeCallback<ICoreWebView2NavigationStartingEventHandler>(
                            [this, token](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                                if (!token->alive.load()) return S_OK;
                                LPWSTR uri = nullptr;
                                if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
                                    if (!PortPeekCore::IsCanvasAllowedUrl(uri)) {
                                        args->put_Cancel(TRUE);
                                        ShowFeedback(L"Blocked external protocol", true);
                                    }
                                    CoTaskMemFree(uri);
                                }
                                return S_OK;
                            }).Get(),
                        &m_tokNavStarting);

                    m_webview->add_NavigationCompleted(
                        MakeCallback<ICoreWebView2NavigationCompletedEventHandler>(
                            [this, token](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                                if (!token->alive.load()) return S_OK;
                                BOOL ok = FALSE;
                                args->get_IsSuccess(&ok);
                                if (ok) {
                                    m_errorDetail.clear();
                                    m_state = CanvasStateKind::Ready;
                                    SyncWebViewBoundsAndVisibility();
                                    RequestPaint();
                                    if (m_onNavReadyTest) m_onNavReadyTest(true);
                                } else {
                                    COREWEBVIEW2_WEB_ERROR_STATUS st = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                                    args->get_WebErrorStatus(&st);
                                    if (st != COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED) {
                                        CanvasStateKind errKind = CanvasStateKind::ServerError;
                                        const std::wstring msg = WebErrorFriendlyText(st, errKind);
                                        ShowErrorState(errKind, msg);
                                        if (m_onNavReadyTest) m_onNavReadyTest(false);
                                    }
                                }
                                return S_OK;
                            }).Get(),
                        &m_tokNavCompleted);

                    m_webview->add_NewWindowRequested(
                        MakeCallback<ICoreWebView2NewWindowRequestedEventHandler>(
                            [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                                args->put_Handled(TRUE); // Block stray popups
                                return S_OK;
                            }).Get(),
                        &m_tokNewWindow);

                    m_webview->add_PermissionRequested(
                        MakeCallback<ICoreWebView2PermissionRequestedEventHandler>(
                            [](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                                args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
                                return S_OK;
                            }).Get(),
                        &m_tokPermission);

                    m_webview->add_ProcessFailed(
                        MakeCallback<ICoreWebView2ProcessFailedEventHandler>(
                            [this, token](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) -> HRESULT {
                                if (!token->alive.load()) return S_OK;
                                ShowErrorState(CanvasStateKind::ProcessFailed,
                                               L"Preview renderer process exited unexpectedly. Click Retry to reload.");
                                return S_OK;
                            }).Get(),
                        &m_tokProcessFailed);

                    m_webview->add_DocumentTitleChanged(
                        MakeCallback<ICoreWebView2DocumentTitleChangedEventHandler>(
                            [this, token](ICoreWebView2* wv, IUnknown*) -> HRESULT {
                                if (!token->alive.load() || !wv) return S_OK;
                                LPWSTR t = nullptr;
                                if (SUCCEEDED(wv->get_DocumentTitle(&t)) && t) {
                                    if (*t) m_currentTitle = t;
                                    CoTaskMemFree(t);
                                }
                                return S_OK;
                            }).Get(),
                        &m_tokTitleChanged);

                    ComPtr<ICoreWebView2_4> wv4;
                    if (SUCCEEDED(m_webview->QueryInterface(IID_PPV_ARGS(&wv4))) && wv4) {
                        if (SUCCEEDED(wv4->add_DownloadStarting(
                                MakeCallback<ICoreWebView2DownloadStartingEventHandler>(
                                    [this, token](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
                                        args->put_Cancel(TRUE);
                                        if (token->alive.load()) ShowFeedback(L"Downloads blocked in preview", true);
                                        return S_OK;
                                    }).Get(),
                                &m_tokDownload))) {
                            m_hasDownloadToken = true;
                        }
                    }

                    // Apply genuine CDP emulation BEFORE navigating so first paint has exact CSS viewport & DPR!
                    ApplyCdpEmulation();
                    SyncWebViewBoundsAndVisibility();
                    if (m_hasPendingNavigation && !m_currentUrl.empty()) {
                        NavigateCurrentUrl();
                    }
                    return S_OK;
                });

            m_env->CreateCoreWebView2Controller(m_hHostWnd, ctrlHandler.Get());
            return S_OK;
        });

    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, m_userDataDir.c_str(), nullptr, envHandler.Get());
    if (FAILED(hr)) {
        m_isInitializing = false;
        ShowRuntimeMissingState();
    }
}

void MobileCanvasManager::CallCdpMethod(const wchar_t* method, const std::string& paramsJson,
                                        std::function<void(bool, const std::string&)> onDone) {
    if (!m_webview) {
        if (onDone) onDone(false, "");
        return;
    }
    const auto token = m_lifetime;
    const std::wstring wParams = Utf8ToWide(paramsJson);
    auto handler = MakeCallback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
        [this, token, onDone](HRESULT hr, LPCWSTR resultJson) -> HRESULT {
            if (!token->alive.load() || token->generation != m_lifetimeGen) return S_OK;
            if (onDone) {
                onDone(SUCCEEDED(hr), resultJson ? WideToUtf8(resultJson) : "");
            }
            return S_OK;
        });
    m_webview->CallDevToolsProtocolMethod(method, wParams.c_str(), handler.Get());
}

void MobileCanvasManager::ApplyCdpEmulation() {
    if (!m_webview) return;
    const auto& spec = PortPeekCore::GetCanvasDevicePreset(m_deviceId);
    std::string metricsJson = PortPeekCore::BuildCdpDeviceMetricsJson(m_layout);
    if (!m_dontSetVisibleSize) {
        const std::string needle = "\"dontSetVisibleSize\":true";
        const size_t pos = metricsJson.find(needle);
        if (pos != std::string::npos) {
            metricsJson.replace(pos, needle.size(), "\"dontSetVisibleSize\":false");
        }
    }
    CallCdpMethod(L"Emulation.setDeviceMetricsOverride", metricsJson);
    CallCdpMethod(L"Emulation.setTouchEmulationEnabled", PortPeekCore::BuildCdpTouchEmulationJson(true, spec.maxTouchPoints));
    CallCdpMethod(L"Emulation.setUserAgentOverride", PortPeekCore::BuildCdpUserAgentOverrideJson(spec));
}

void MobileCanvasManager::NavigateCurrentUrl() {
    if (!m_webview || !PortPeekCore::IsCanvasAllowedUrl(m_currentUrl)) return;
    m_hasPendingNavigation = false;
    m_state = CanvasStateKind::Loading;
    SyncWebViewBoundsAndVisibility();
    RequestPaint();
    m_webview->Navigate(m_currentUrl.c_str());
}

void MobileCanvasManager::Rotate() {
    m_isLandscape = !m_isLandscape;
    SavePreferences();
    RecalculateAndApplyLayout(false);
    ApplyCdpEmulation(); // Updates CSS viewport & orientation WITHOUT reloading page!
    RequestPaint();
}

void MobileCanvasManager::CycleScale() {
    const int next = (static_cast<int>(m_scaleMode) + 1) % 4;
    SelectScale(static_cast<CanvasScaleMode>(next));
}

void MobileCanvasManager::SelectScale(CanvasScaleMode mode) {
    m_scaleMode = mode;
    SavePreferences();
    RecalculateAndApplyLayout(false);
    ApplyCdpEmulation(); // Scales preview via CDP scale; CSS viewport dimensions remain unchanged!
    RequestPaint();
}

void MobileCanvasManager::CycleDevice() {
    const int next = (static_cast<int>(m_deviceId) + 1) % 3;
    SelectDevice(static_cast<CanvasDeviceId>(next));
}

void MobileCanvasManager::SelectDevice(CanvasDeviceId id) {
    m_deviceId = id;
    SavePreferences();
    RecalculateAndApplyLayout(false);
    ApplyCdpEmulation(); // Updates device preset cleanly without destroying WebView2!
    RequestPaint();
}

void MobileCanvasManager::ToggleTopmost() {
    m_isTopmost = !m_isTopmost;
    SavePreferences();
    if (m_hHostWnd && IsWindow(m_hHostWnd)) {
        SetWindowPos(m_hHostWnd, m_isTopmost ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    ShowFeedback(m_isTopmost ? L"Always on top enabled" : L"Always on top disabled", false, 1400.0);
    RequestPaint();
}

void MobileCanvasManager::RefreshCanvas() {
    if (m_webview) {
        if (m_state == CanvasStateKind::ServerError || m_state == CanvasStateKind::CertError) {
            NavigateCurrentUrl();
        } else {
            m_webview->Reload();
        }
    } else if (!m_currentUrl.empty()) {
        OpenCanvas(m_currentUrl);
    }
}

void MobileCanvasManager::CaptureScreenshotToClipboard() {
    CaptureViewportScreenshotAsync(nullptr);
}

void MobileCanvasManager::CaptureViewportScreenshotAsync(
    std::function<void(const CanvasScreenshotResult&)> onDone) {
    if (!m_webview || m_state != CanvasStateKind::Ready) {
        CanvasScreenshotResult r;
        r.detail = L"Preview is not ready for screenshot capture.";
        m_lastScreenshot = r;
        ShowFeedback(L"Screenshot unavailable", true);
        if (onDone) onDone(r);
        return;
    }
    const auto token = m_lifetime;
    const double tShotStart = SteadyNowMs();
    CallCdpMethod(L"Page.captureScreenshot", PortPeekCore::BuildCdpCaptureScreenshotJson(),
        [this, token, onDone, tShotStart](bool ok, const std::string& json) {
            if (!token->alive.load() || token->generation != m_lifetimeGen) return;
            m_lastShotCdpMs = SteadyNowMs() - tShotStart;
            const double tDecStart = SteadyNowMs();
            HandleScreenshotCdpResult(ok, json, onDone);
            m_lastShotDecodeClipMs = SteadyNowMs() - tDecStart;
        });
}

void MobileCanvasManager::HandleScreenshotCdpResult(
    bool ok, const std::string& resultJson,
    std::function<void(const CanvasScreenshotResult&)> onDone) {
    CanvasScreenshotResult res;
    if (!ok || resultJson.empty()) {
        res.detail = L"WebView2 capture failed.";
        m_lastScreenshot = res;
        ShowFeedback(L"Screenshot failed", true);
        if (onDone) onDone(res);
        return;
    }

    std::string b64;
    std::vector<uint8_t> pngBytes;
    if (!PortPeekCore::ExtractJsonStringField(resultJson, "data", b64) ||
        !PortPeekCore::DecodeBase64(b64, pngBytes) ||
        pngBytes.empty()) {
        res.detail = L"Could not decode captured PNG payload.";
        m_lastScreenshot = res;
        ShowFeedback(L"Screenshot failed", true);
        if (onDone) onDone(res);
        return;
    }

    res.pngByteCount = pngBytes.size();
    std::wstring err;
    if (WritePngToClipboard(pngBytes, res.widthPx, res.heightPx, err)) {
        res.succeeded = true;
        res.clipboardWritten = true;
        res.detail = L"Captured viewport " + std::to_wstring(res.widthPx) + L"x" + std::to_wstring(res.heightPx) + L" px";
        m_lastScreenshot = res;
        ShowFeedback(L"Screenshot copied", false, 1800.0);
    } else {
        res.detail = err.empty() ? L"Clipboard unavailable." : err;
        m_lastScreenshot = res;
        ShowFeedback(L"Clipboard unavailable", true);
    }
    if (onDone) onDone(res);
}

bool MobileCanvasManager::WritePngToClipboard(
    const std::vector<uint8_t>& pngBytes, uint32_t& outW, uint32_t& outH, std::wstring& outErr) {
    outW = 0;
    outH = 0;
    if (!PortPeekCore::ReadPngDimensions(pngBytes, outW, outH)) {
        outErr = L"Invalid PNG header.";
        return false;
    }

    IWICImagingFactory* wic = static_cast<IWICImagingFactory*>(m_wicFactoryRaw);
    if (!wic) {
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) {
            outErr = L"WIC factory unavailable.";
            return false;
        }
        m_wicFactoryRaw = wic;
    }
    ComPtr<IWICStream> stream;
    if (FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(pngBytes.data()), static_cast<DWORD>(pngBytes.size())))) {
        outErr = L"Could not open PNG stream.";
        return false;
    }
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &dec))) {
        outErr = L"PNG decode failed.";
        return false;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, &frame))) {
        outErr = L"PNG frame missing.";
        return false;
    }
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        outErr = L"Pixel conversion failed.";
        return false;
    }

    UINT w = 0, h = 0;
    if (FAILED(conv->GetSize(&w, &h)) || w == 0 || h == 0 || w > 8192 || h > 8192) {
        outErr = L"Captured dimensions out of bounds.";
        return false;
    }
    outW = w;
    outH = h;

    const size_t stride = static_cast<size_t>(w) * 4;
    const size_t imgBytes = stride * static_cast<size_t>(h);
    HGLOBAL hDib = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + imgBytes);
    if (!hDib) {
        outErr = L"Out of memory allocating DIB.";
        return false;
    }
    BYTE* ptr = static_cast<BYTE*>(GlobalLock(hDib));
    if (!ptr) {
        GlobalFree(hDib);
        outErr = L"Could not lock DIB memory.";
        return false;
    }
    auto* bih = reinterpret_cast<BITMAPINFOHEADER*>(ptr);
    ZeroMemory(bih, sizeof(BITMAPINFOHEADER));
    bih->biSize = sizeof(BITMAPINFOHEADER);
    bih->biWidth = static_cast<LONG>(w);
    bih->biHeight = -static_cast<LONG>(h); // Top-down DIB (matches WIC stride directly)
    bih->biPlanes = 1;
    bih->biBitCount = 32;
    bih->biCompression = BI_RGB;
    bih->biSizeImage = static_cast<DWORD>(imgBytes);

    HRESULT copyHr = conv->CopyPixels(nullptr, static_cast<UINT>(stride), static_cast<UINT>(imgBytes), ptr + sizeof(BITMAPINFOHEADER));
    GlobalUnlock(hDib);
    if (FAILED(copyHr)) {
        GlobalFree(hDib);
        outErr = L"Could not copy PNG pixels.";
        return false;
    }

    HGLOBAL hPng = GlobalAlloc(GMEM_MOVEABLE, pngBytes.size());
    if (hPng) {
        void* pPng = GlobalLock(hPng);
        if (pPng) {
            memcpy(pPng, pngBytes.data(), pngBytes.size());
            GlobalUnlock(hPng);
        } else {
            GlobalFree(hPng);
            hPng = nullptr;
        }
    }

    if (!OpenClipboard(m_hHostWnd)) {
        GlobalFree(hDib);
        if (hPng) GlobalFree(hPng);
        outErr = L"Clipboard is busy or unavailable.";
        return false;
    }
    if (!EmptyClipboard()) {
        CloseClipboard();
        GlobalFree(hDib);
        if (hPng) GlobalFree(hPng);
        outErr = L"Could not clear clipboard.";
        return false;
    }

    bool wroteDib = (SetClipboardData(CF_DIB, hDib) != nullptr);
    if (!wroteDib) GlobalFree(hDib); // Ownership stays with caller on failure!

    static UINT pngFmt = RegisterClipboardFormatW(L"PNG");
    bool wrotePng = false;
    if (pngFmt != 0 && hPng) {
        wrotePng = (SetClipboardData(pngFmt, hPng) != nullptr);
        if (!wrotePng) GlobalFree(hPng);
    } else if (hPng) {
        GlobalFree(hPng);
    }

    CloseClipboard();
    if (!wroteDib && !wrotePng) {
        outErr = L"SetClipboardData failed.";
        return false;
    }
    return true;
}

void MobileCanvasManager::ShowFeedback(const std::wstring& text, bool isError, double durationMs) {
    m_hasFeedback = true;
    m_feedbackIsError = isError;
    m_feedbackText = text;
    if (m_hHostWnd && IsWindow(m_hHostWnd)) {
        KillTimer(m_hHostWnd, FEEDBACK_TIMER_ID);
        SetTimer(m_hHostWnd, FEEDBACK_TIMER_ID, static_cast<UINT>(std::max(600.0, durationMs)), nullptr);
        RequestPaint();
    }
}

void MobileCanvasManager::SetFeedbackForTest(const std::wstring& text, bool isError) {
    m_hasFeedback = !text.empty();
    m_feedbackIsError = isError;
    m_feedbackText = text;
    RequestPaint();
}

void MobileCanvasManager::ExecuteScriptForTest(
    const std::wstring& script, std::function<void(bool, const std::wstring&)> onDone) {
    if (!m_webview) {
        if (onDone) onDone(false, L"");
        return;
    }
    const auto token = m_lifetime;
    auto handler = MakeCallback<ICoreWebView2ExecuteScriptCompletedHandler>(
        [token, onDone](HRESULT hr, LPCWSTR jsonRes) -> HRESULT {
            if (!token->alive.load()) return S_OK;
            if (onDone) onDone(SUCCEEDED(hr), jsonRes ? std::wstring(jsonRes) : L"");
            return S_OK;
        });
    m_webview->ExecuteScript(script.c_str(), handler.Get());
}

void MobileCanvasManager::RequestPaint() {
    if (m_hHostWnd && IsWindow(m_hHostWnd)) {
        InvalidateRect(m_hHostWnd, nullptr, FALSE);
    }
}

void MobileCanvasManager::DrawHostScene(D2DRenderer& renderer, ID2D1RenderTarget* rt) {
    const auto pal = CurrentPalette();
    const float w = m_layout.windowWidthDip;
    const float h = m_layout.windowHeightDip;
    const float tbH = kToolbarHeightDip;

    // Frame background + subtle border.
    if (auto* bg = renderer.GetBrush(rt, pal.background)) {
        rt->FillRectangle(D2D1::RectF(0, 0, w, h), bg);
    }
    if (auto* div = renderer.GetBrush(rt, pal.divider)) {
        rt->DrawLine(D2D1::Point2F(0, tbH - 0.5f), D2D1::Point2F(w, tbH - 0.5f), div, 1.0f);
    }

    // Toolbar controls
    const auto& preset = PortPeekCore::GetCanvasDevicePreset(m_deviceId);
    const std::wstring scaleLbl = PortPeekCore::CanvasScaleModeLabel(m_scaleMode);

    for (size_t i = 0; i < m_toolbarItems.size(); ++i) {
        const auto& it = m_toolbarItems[i];
        if (!it.visible) continue;
        const bool hov = (static_cast<int>(i) == m_hoveredToolbarIdx);
        const bool prs = (static_cast<int>(i) == m_pressedToolbarIdx);
        const bool foc = (m_showFocusRing && static_cast<int>(i) == m_focusedToolbarIdx);
        const bool activeToggle = (it.id == CanvasToolbarButtonId::PinTopmost && m_isTopmost) ||
                                  (it.id == m_activeDropdown && m_activeDropdown != CanvasToolbarButtonId::None);
        const D2D1_RECT_F rc = D2D1::RectF(it.rect.left, it.rect.top, it.rect.right, it.rect.bottom);

        if (prs) DrawFillRound(rt, renderer, rc, 6.0f, pal.pressed);
        else if (activeToggle) DrawFillRound(rt, renderer, rc, 6.0f, pal.selection);
        else if (hov) DrawFillRound(rt, renderer, rc, 6.0f, pal.hover);
        if (foc) DrawStrokeRound(rt, renderer, rc, 6.0f, pal.focusRing, 1.25f);

        const ColorRgba icCol = activeToggle ? pal.textPrimary : (hov ? pal.textPrimary : pal.textSecondary);
        if (it.id == CanvasToolbarButtonId::DeviceDropdown) {
            DrawStrokeRound(rt, renderer, rc, 6.0f, pal.border, 1.0f);
            renderer.DrawTextEllipsis(rt, preset.shortName, TextRole::Secondary,
                                      D2D1::RectF(rc.left + 8.0f, rc.top, rc.right - 18.0f, rc.bottom),
                                      pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            if (auto* b = renderer.GetBrush(rt, pal.textSecondary)) {
                PortPeekUi::DrawVectorIcon(rt, renderer.Factory(), UiIconId::ChevronDown,
                    D2D1::RectF(rc.right - 16.0f, (rc.top + rc.bottom) * 0.5f - 5.5f, rc.right - 5.0f, (rc.top + rc.bottom) * 0.5f + 5.5f), b, 1.4f);
            }
        } else if (it.id == CanvasToolbarButtonId::ScaleDropdown) {
            DrawStrokeRound(rt, renderer, rc, 6.0f, pal.border, 1.0f);
            renderer.DrawTextEllipsis(rt, scaleLbl, TextRole::MonoSmall,
                                      D2D1::RectF(rc.left + 6.0f, rc.top, rc.right - 16.0f, rc.bottom),
                                      pal.textPrimary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            if (auto* b = renderer.GetBrush(rt, pal.textSecondary)) {
                PortPeekUi::DrawVectorIcon(rt, renderer.Factory(), UiIconId::ChevronDown,
                    D2D1::RectF(rc.right - 15.0f, (rc.top + rc.bottom) * 0.5f - 5.0f, rc.right - 5.0f, (rc.top + rc.bottom) * 0.5f + 5.0f), b, 1.4f);
            }
        } else {
            UiIconId icon = UiIconId::None;
            switch (it.id) {
            case CanvasToolbarButtonId::Rotate:     icon = UiIconId::RotateDevice; break;
            case CanvasToolbarButtonId::Refresh:    icon = UiIconId::Refresh; break;
            case CanvasToolbarButtonId::Screenshot: icon = UiIconId::Copy; break;
            case CanvasToolbarButtonId::PinTopmost: icon = m_isTopmost ? UiIconId::PinFilled : UiIconId::Pin; break;
            case CanvasToolbarButtonId::Overflow:   icon = UiIconId::More; break;
            case CanvasToolbarButtonId::Close:      icon = UiIconId::Close; break;
            default: break;
            }
            if (auto* b = renderer.GetBrush(rt, it.id == CanvasToolbarButtonId::PinTopmost && m_isTopmost ? pal.healthy : icCol)) {
                const float cx = (rc.left + rc.right) * 0.5f;
                const float cy = (rc.top + rc.bottom) * 0.5f;
                PortPeekUi::DrawVectorIcon(rt, renderer.Factory(), icon,
                    D2D1::RectF(cx - 7.0f, cy - 7.0f, cx + 7.0f, cy + 7.0f), b, 1.45f);
            }
        }
    }

    // Inline feedback pill on toolbar edge when active (e.g., "Screenshot copied").
    if (m_hasFeedback && !m_feedbackText.empty()) {
        const float fw = std::min(w - 24.0f, renderer.MeasureText(m_feedbackText, TextRole::Secondary).width + 26.0f);
        const float fx = (w - fw) * 0.5f;
        const D2D1_RECT_F fr = D2D1::RectF(fx, h - 38.0f, fx + fw, h - 14.0f);
        DrawFillRound(rt, renderer, fr, 8.0f, pal.surface);
        DrawStrokeRound(rt, renderer, fr, 8.0f, m_feedbackIsError ? pal.destructive : pal.healthy, 1.0f);
        renderer.DrawTextEllipsis(rt, m_feedbackText, TextRole::Secondary, fr,
                                  m_feedbackIsError ? pal.destructive : pal.textPrimary,
                                  DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    // Content bezel border
    const D2D1_RECT_F cr = D2D1::RectF(
        m_layout.contentRectDip.left, m_layout.contentRectDip.top,
        m_layout.contentRectDip.right, m_layout.contentRectDip.bottom);
    DrawFillRound(rt, renderer, cr, 8.0f, pal.surface);
    DrawStrokeRound(rt, renderer, cr, 8.0f, pal.border, 1.0f);

    // Clear overlay buttons and populate if an overlay state is active.
    m_overlayButtons.clear();
    if (m_state == CanvasStateKind::Ready && !m_hasFeedback) return;

    const float cW = cr.right - cr.left;
    const float padX = 22.0f;
    const float centerY = (cr.top + cr.bottom) * 0.5f;

    auto addOverlayBtn = [&](int actionId, const std::wstring& label, float topY, bool primary) {
        const float bw = std::min(220.0f, cW - padX * 2.0f);
        const float bx = cr.left + (cW - bw) * 0.5f;
        D2D1_RECT_F br = D2D1::RectF(bx, topY, bx + bw, topY + 34.0f);
        DrawFillRound(rt, renderer, br, 8.0f, primary ? pal.selection : pal.surface);
        DrawStrokeRound(rt, renderer, br, 8.0f, pal.border, 1.0f);
        renderer.DrawTextEllipsis(rt, label, primary ? TextRole::BodySemibold : TextRole::Body, br,
                                  pal.textPrimary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        OverlayButton ob;
        ob.actionId = actionId;
        ob.rect = { br.left, br.top, br.right, br.bottom };
        ob.label = label;
        m_overlayButtons.push_back(ob);
    };

    if (m_state == CanvasStateKind::Initializing || m_state == CanvasStateKind::Loading) {
        renderer.DrawTextEllipsis(rt, L"Starting Mobile Canvas\u2026", TextRole::ServiceTitle,
                                  D2D1::RectF(cr.left + padX, centerY - 22.0f, cr.right - padX, centerY + 4.0f),
                                  pal.textPrimary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        renderer.DrawTextEllipsis(rt, std::wstring(preset.displayName) + L" (" + std::to_wstring(m_layout.cssViewportWidth) + L"\u00D7" + std::to_wstring(m_layout.cssViewportHeight) + L")",
                                  TextRole::MonoSmall,
                                  D2D1::RectF(cr.left + padX, centerY + 6.0f, cr.right - padX, centerY + 28.0f),
                                  pal.textSecondary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    } else if (m_state == CanvasStateKind::EmptyNoServices) {
        renderer.DrawTextEllipsis(rt, L"No local web service running", TextRole::ServiceTitle,
                                  D2D1::RectF(cr.left + padX, centerY - 46.0f, cr.right - padX, centerY - 20.0f),
                                  pal.textPrimary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        renderer.DrawTextEllipsis(rt, L"Start a local HTTP or HTTPS server to preview it in Mobile Canvas.",
                                  TextRole::Secondary,
                                  D2D1::RectF(cr.left + padX, centerY - 18.0f, cr.right - padX, centerY + 28.0f),
                                  pal.textSecondary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, true);
        addOverlayBtn(2, L"Close", centerY + 38.0f, false);
    } else if (m_state == CanvasStateKind::RuntimeMissing) {
        renderer.DrawTextEllipsis(rt, L"WebView2 Runtime required", TextRole::ServiceTitle,
                                  D2D1::RectF(cr.left + padX, centerY - 68.0f, cr.right - padX, centerY - 42.0f),
                                  pal.textPrimary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        renderer.DrawTextEllipsis(rt, L"Mobile Canvas uses Microsoft Edge WebView2 Evergreen Runtime. PortPeek works normally without it.",
                                  TextRole::Secondary,
                                  D2D1::RectF(cr.left + padX, centerY - 38.0f, cr.right - padX, centerY + 18.0f),
                                  pal.textSecondary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, true);
        addOverlayBtn(3, L"Open download page", centerY + 28.0f, true);
        addOverlayBtn(2, L"Cancel", centerY + 70.0f, false);
    } else if (m_state == CanvasStateKind::ServerError || m_state == CanvasStateKind::CertError || m_state == CanvasStateKind::ProcessFailed) {
        const wchar_t* title = (m_state == CanvasStateKind::CertError) ? L"Certificate error"
                             : (m_state == CanvasStateKind::ProcessFailed) ? L"Preview crashed"
                             : L"Server unavailable";
        renderer.DrawTextEllipsis(rt, title, TextRole::ServiceTitle,
                                  D2D1::RectF(cr.left + padX, centerY - 70.0f, cr.right - padX, centerY - 44.0f),
                                  pal.destructive, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        renderer.DrawTextEllipsis(rt, m_errorDetail, TextRole::Secondary,
                                  D2D1::RectF(cr.left + padX, centerY - 40.0f, cr.right - padX, centerY + 22.0f),
                                  pal.textSecondary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, true);
        addOverlayBtn(1, L"Retry", centerY + 32.0f, true);
        addOverlayBtn(2, L"Close", centerY + 74.0f, false);
    } else if (m_state == CanvasStateKind::ServicePicker) {
        float y = cr.top + 16.0f;
        renderer.DrawTextEllipsis(rt, L"Choose a web service", TextRole::ServiceTitle,
                                  D2D1::RectF(cr.left + 14.0f, y, cr.right - 14.0f, y + 24.0f),
                                  pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        y += 32.0f;
        for (size_t i = 0; i < m_pickerCandidates.size() && y + 48.0f < cr.bottom - 12.0f; ++i) {
            const auto& c = m_pickerCandidates[i];
            D2D1_RECT_F rr = D2D1::RectF(cr.left + 10.0f, y, cr.right - 10.0f, y + 48.0f);
            if (static_cast<int>(i) == m_pickerHoveredIdx) DrawFillRound(rt, renderer, rr, 8.0f, pal.hover);
            DrawStrokeRound(rt, renderer, rr, 8.0f, pal.border, 1.0f);
            renderer.DrawTextEllipsis(rt, c.displayName, TextRole::ServiceTitle,
                                      D2D1::RectF(rr.left + 12.0f, rr.top + 6.0f, rr.right - 66.0f, rr.top + 25.0f),
                                      pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            renderer.DrawTextEllipsis(rt, c.secondaryText.empty() ? c.url : c.secondaryText, TextRole::Secondary,
                                      D2D1::RectF(rr.left + 12.0f, rr.top + 25.0f, rr.right - 66.0f, rr.bottom - 6.0f),
                                      pal.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            renderer.DrawTextEllipsis(rt, L":" + std::to_wstring(c.port), TextRole::PortMono,
                                      D2D1::RectF(rr.right - 64.0f, rr.top, rr.right - 10.0f, rr.bottom),
                                      pal.textPrimary, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            OverlayButton ob;
            ob.actionId = 100 + static_cast<int>(i);
            ob.rect = { rr.left, rr.top, rr.right, rr.bottom };
            ob.label = c.displayName;
            m_overlayButtons.push_back(ob);
            y += 54.0f;
        }
    }
}

void MobileCanvasManager::ShowTooltipForButton(int toolbarIdx) {
    if (!m_hHostWnd || !IsWindow(m_hHostWnd) || m_activeDropdown != CanvasToolbarButtonId::None) {
        HideTooltip();
        return;
    }
    if (toolbarIdx < 0 || static_cast<size_t>(toolbarIdx) >= m_toolbarItems.size() ||
        !m_toolbarItems[static_cast<size_t>(toolbarIdx)].visible ||
        !m_toolbarItems[static_cast<size_t>(toolbarIdx)].tooltip ||
        !m_toolbarItems[static_cast<size_t>(toolbarIdx)].tooltip[0]) {
        HideTooltip();
        return;
    }
    const auto& it = m_toolbarItems[static_cast<size_t>(toolbarIdx)];
    if (m_tipText == it.tooltip && m_hTipWnd && IsWindow(m_hTipWnd)) return;
    m_tipText = it.tooltip;

    if (!m_tipClassRegistered) {
        WNDCLASSEXW tw{ sizeof(tw) };
        tw.lpfnWndProc = [](HWND hw, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            if (msg == WM_ERASEBKGND) return 1;
            if (msg == WM_PAINT) {
                PAINTSTRUCT ps;
                BeginPaint(hw, &ps);
                auto& mgr = MobileCanvasManager::Instance();
                if (ID2D1RenderTarget* rt = mgr.m_tipRenderer.BeginFrame(mgr.CurrentPalette().surface)) {
                    mgr.DrawTooltipScene(mgr.m_tipRenderer, rt);
                    mgr.m_tipRenderer.EndFrame();
                }
                EndPaint(hw, &ps);
                return 0;
            }
            return DefWindowProcW(hw, msg, wp, lp);
        };
        tw.hInstance = m_hInstance ? m_hInstance : GetModuleHandleW(nullptr);
        tw.lpszClassName = TIP_WINDOW_CLASS;
        tw.hCursor = LoadCursor(nullptr, IDC_ARROW);
        if (RegisterClassExW(&tw) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            m_tipClassRegistered = true;
        }
    }

    m_renderer.InitializeFactories();
    const float tipW = std::min(240.0f, m_renderer.MeasureText(m_tipText, TextRole::Secondary).width + 18.0f);
    const float tipH = 26.0f;
    const float anchorCx = (it.rect.left + it.rect.right) * 0.5f;
    POINT pt{ DipToPx(anchorCx - tipW * 0.5f, m_dpi), DipToPx(kToolbarHeightDip + 2.0f, m_dpi) };
    ClientToScreen(m_hHostWnd, &pt);

    const int wPx = DipToPx(tipW, m_dpi);
    const int hPx = DipToPx(tipH, m_dpi);
    HMONITOR hMon = MonitorFromWindow(m_hHostWnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(hMon, &mi);
    if (pt.x < mi.rcWork.left + 4) pt.x = mi.rcWork.left + 4;
    if (pt.x + wPx > mi.rcWork.right - 4) pt.x = mi.rcWork.right - wPx - 4;

    if (!m_hTipWnd || !IsWindow(m_hTipWnd)) {
        m_hTipWnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            TIP_WINDOW_CLASS, L"", WS_POPUP,
            pt.x, pt.y, wPx, hPx,
            m_hHostWnd, nullptr, m_hInstance ? m_hInstance : GetModuleHandleW(nullptr), nullptr);
        if (m_hTipWnd) {
            DWORD corner = 2;
            DwmSetWindowAttribute(m_hTipWnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
            m_tipRenderer.InitializeFactories();
            m_tipRenderer.AttachHwnd(m_hTipWnd, m_dpi);
        }
    } else {
        SetWindowPos(m_hTipWnd, HWND_TOPMOST, pt.x, pt.y, wPx, hPx, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        m_tipRenderer.Resize(static_cast<UINT>(wPx), static_cast<UINT>(hPx), m_dpi);
    }
    if (m_hTipWnd) {
        ShowWindow(m_hTipWnd, SW_SHOWNOACTIVATE);
        InvalidateRect(m_hTipWnd, nullptr, FALSE);
    }
}

void MobileCanvasManager::HideTooltip() {
    m_tipText.clear();
    if (m_hTipWnd && IsWindow(m_hTipWnd)) {
        m_tipRenderer.DetachHwnd();
        DestroyWindow(m_hTipWnd);
    }
    m_hTipWnd = nullptr;
}

void MobileCanvasManager::DrawTooltipScene(D2DRenderer& renderer, ID2D1RenderTarget* rt) {
    if (!m_hTipWnd) return;
    const auto pal = CurrentPalette();
    RECT rc{};
    GetClientRect(m_hTipWnd, &rc);
    const float w = PxToDip(rc.right - rc.left, m_dpi);
    const float h = PxToDip(rc.bottom - rc.top, m_dpi);
    DrawFillRound(rt, renderer, D2D1::RectF(0, 0, w, h), 6.0f, pal.surface);
    DrawStrokeRound(rt, renderer, D2D1::RectF(0, 0, w, h), 6.0f, pal.border, 1.0f);
    renderer.DrawTextEllipsis(rt, m_tipText, TextRole::Secondary,
                              D2D1::RectF(8.0f, 0.0f, w - 8.0f, h),
                              pal.textPrimary, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

void MobileCanvasManager::OpenDropdown(CanvasToolbarButtonId which) {
    HideTooltip();
    if (m_activeDropdown == which) {
        CloseDropdown();
        return;
    }
    CloseDropdown();
    if (!m_hHostWnd || !IsWindow(m_hHostWnd)) return;

    m_popupItems.clear();
    if (which == CanvasToolbarButtonId::DeviceDropdown) {
        for (const auto& p : PortPeekCore::GetCanvasDevicePresets()) {
            m_popupItems.push_back({
                p.displayName,
                std::to_wstring(p.cssWidth) + L"\u00D7" + std::to_wstring(p.cssHeight),
                p.id == m_deviceId,
                10 + static_cast<int>(p.id)
            });
        }
    } else if (which == CanvasToolbarButtonId::ScaleDropdown) {
        for (int s = 0; s < 4; ++s) {
            const auto m = static_cast<CanvasScaleMode>(s);
            m_popupItems.push_back({
                PortPeekCore::CanvasScaleModeLabel(m),
                (m == CanvasScaleMode::Fit) ? L"Auto" : L"",
                m == m_scaleMode,
                20 + s
            });
        }
    } else if (which == CanvasToolbarButtonId::Overflow) {
        m_popupItems.push_back({ L"Rotate", m_isLandscape ? L"Landscape" : L"Portrait", false, 30 });
        m_popupItems.push_back({ L"Refresh", L"F5", false, 31 });
        m_popupItems.push_back({ L"Copy screenshot", L"", false, 32 });
        m_popupItems.push_back({ L"Always on top", m_isTopmost ? L"On" : L"Off", m_isTopmost, 33 });
    } else {
        return;
    }

    m_activeDropdown = which;
    m_popupHoveredIdx = -1;

    float anchorX = 8.0f;
    for (const auto& it : m_toolbarItems) {
        if (it.id == which && it.visible) { anchorX = it.rect.left; break; }
    }
    const float popWDip = (which == CanvasToolbarButtonId::ScaleDropdown) ? 132.0f : 210.0f;
    const float popHDip = static_cast<float>(m_popupItems.size()) * 32.0f + 10.0f;

    POINT org{ DipToPx(anchorX, m_dpi), DipToPx(kToolbarHeightDip + 2.0f, m_dpi) };
    ClientToScreen(m_hHostWnd, &org);
    const int popWPx = DipToPx(popWDip, m_dpi);
    const int popHPx = DipToPx(popHDip, m_dpi);

    HMONITOR hMon = MonitorFromWindow(m_hHostWnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(hMon, &mi);
    if (org.x + popWPx > mi.rcWork.right - 8) org.x = mi.rcWork.right - popWPx - 8;
    if (org.y + popHPx > mi.rcWork.bottom - 8) org.y = mi.rcWork.bottom - popHPx - 8;

    m_hPopupWnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        POPUP_WINDOW_CLASS, L"",
        WS_POPUP,
        org.x, org.y, popWPx, popHPx,
        m_hHostWnd, nullptr, m_hInstance, nullptr);
    if (m_hPopupWnd) {
        DWORD corner = 2;
        DwmSetWindowAttribute(m_hPopupWnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        m_popupRenderer.InitializeFactories();
        m_popupRenderer.AttachHwnd(m_hPopupWnd, m_dpi);
        ShowWindow(m_hPopupWnd, SW_SHOWNOACTIVATE);
        InvalidateRect(m_hPopupWnd, nullptr, FALSE);
    }
    RequestPaint();
}

void MobileCanvasManager::CloseDropdown() {
    m_activeDropdown = CanvasToolbarButtonId::None;
    m_popupItems.clear();
    m_popupHoveredIdx = -1;
    if (m_hPopupWnd && IsWindow(m_hPopupWnd)) {
        m_popupRenderer.DetachHwnd();
        DestroyWindow(m_hPopupWnd);
    }
    m_hPopupWnd = nullptr;
    RequestPaint();
}

void MobileCanvasManager::DrawPopupScene(D2DRenderer& renderer, ID2D1RenderTarget* rt) {
    const auto pal = CurrentPalette();
    RECT rc{};
    GetClientRect(m_hPopupWnd, &rc);
    const float w = PxToDip(rc.right - rc.left, m_dpi);
    const float h = PxToDip(rc.bottom - rc.top, m_dpi);
    DrawFillRound(rt, renderer, D2D1::RectF(0, 0, w, h), 8.0f, pal.surface);
    DrawStrokeRound(rt, renderer, D2D1::RectF(0, 0, w, h), 8.0f, pal.border, 1.0f);

    float y = 5.0f;
    for (size_t i = 0; i < m_popupItems.size(); ++i) {
        const auto& it = m_popupItems[i];
        D2D1_RECT_F rr = D2D1::RectF(5.0f, y, w - 5.0f, y + 30.0f);
        if (static_cast<int>(i) == m_popupHoveredIdx) DrawFillRound(rt, renderer, rr, 6.0f, pal.hover);
        if (it.checked) {
            if (auto* b = renderer.GetBrush(rt, pal.healthy)) {
                PortPeekUi::DrawVectorIcon(rt, renderer.Factory(), UiIconId::Check,
                    D2D1::RectF(rr.left + 6.0f, y + 9.0f, rr.left + 18.0f, y + 21.0f), b, 1.6f);
            }
        }
        renderer.DrawTextEllipsis(rt, it.label, it.checked ? TextRole::BodySemibold : TextRole::Body,
                                  D2D1::RectF(rr.left + 24.0f, rr.top, rr.right - 74.0f, rr.bottom),
                                  pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (!it.detail.empty()) {
            renderer.DrawTextEllipsis(rt, it.detail, TextRole::MonoSmall,
                                      D2D1::RectF(rr.right - 72.0f, rr.top, rr.right - 8.0f, rr.bottom),
                                      pal.textSecondary, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        y += 32.0f;
    }
}

void MobileCanvasManager::HandlePopupSelection(int index) {
    if (index < 0 || static_cast<size_t>(index) >= m_popupItems.size()) return;
    const int cmd = m_popupItems[static_cast<size_t>(index)].commandId;
    CloseDropdown();
    if (cmd >= 10 && cmd <= 12) SelectDevice(static_cast<CanvasDeviceId>(cmd - 10));
    else if (cmd >= 20 && cmd <= 23) SelectScale(static_cast<CanvasScaleMode>(cmd - 20));
    else if (cmd == 30) Rotate();
    else if (cmd == 31) RefreshCanvas();
    else if (cmd == 32) CaptureScreenshotToClipboard();
    else if (cmd == 33) ToggleTopmost();
}

void MobileCanvasManager::DispatchToolbarButton(CanvasToolbarButtonId id) {
    switch (id) {
    case CanvasToolbarButtonId::DeviceDropdown: OpenDropdown(id); break;
    case CanvasToolbarButtonId::ScaleDropdown:  OpenDropdown(id); break;
    case CanvasToolbarButtonId::Overflow:       OpenDropdown(id); break;
    case CanvasToolbarButtonId::Rotate:         CloseDropdown(); Rotate(); break;
    case CanvasToolbarButtonId::Refresh:        CloseDropdown(); RefreshCanvas(); break;
    case CanvasToolbarButtonId::Screenshot:     CloseDropdown(); CaptureScreenshotToClipboard(); break;
    case CanvasToolbarButtonId::PinTopmost:     CloseDropdown(); ToggleTopmost(); break;
    case CanvasToolbarButtonId::Close:          CloseCanvas(); break;
    default: break;
    }
}

void MobileCanvasManager::DispatchOverlayClick(float xDip, float yDip) {
    for (const auto& ob : m_overlayButtons) {
        if (!ob.rect.Contains(xDip, yDip)) continue;
        if (ob.actionId == 1) { RefreshCanvas(); return; }
        if (ob.actionId == 2) { CloseCanvas(); return; }
        if (ob.actionId == 3) {
            ShellExecuteW(nullptr, L"open", PortPeekCore::kWebView2DownloadUrl, nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
        if (ob.actionId >= 100) {
            const size_t idx = static_cast<size_t>(ob.actionId - 100);
            if (idx < m_pickerCandidates.size()) {
                m_currentTitle = m_pickerCandidates[idx].displayName;
                OpenCanvas(m_pickerCandidates[idx].url);
            }
            return;
        }
    }
}

bool MobileCanvasManager::RenderHostOverlayToPng(const std::wstring& outputPath, UINT dpi) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(outputPath).parent_path(), ec);
    if (m_layout.windowWidthDip < 100.0f) RecalculateAndApplyLayout(true);
    D2DRenderer r;
    if (!r.InitializeFactories()) return false;
    return r.RenderToPng(
        static_cast<UINT>(m_layout.windowWidthDip),
        static_cast<UINT>(m_layout.windowHeightDip),
        dpi, CurrentPalette().background, outputPath,
        [this](D2DRenderer& rr, ID2D1RenderTarget* rt) {
            DrawHostScene(rr, rt);
            if (m_activeDropdown != CanvasToolbarButtonId::None && !m_popupItems.empty()) {
                float ax = 8.0f;
                for (const auto& it : m_toolbarItems) {
                    if (it.id == m_activeDropdown && it.visible) { ax = it.rect.left; break; }
                }
                const float popW = (m_activeDropdown == CanvasToolbarButtonId::ScaleDropdown) ? 132.0f : 210.0f;
                const float popH = static_cast<float>(m_popupItems.size()) * 32.0f + 10.0f;
                const auto pal = CurrentPalette();
                D2D1_RECT_F pr = D2D1::RectF(ax, kToolbarHeightDip + 2.0f, ax + popW, kToolbarHeightDip + 2.0f + popH);
                DrawFillRound(rt, rr, pr, 8.0f, pal.surface);
                DrawStrokeRound(rt, rr, pr, 8.0f, pal.border, 1.0f);
                float y = pr.top + 5.0f;
                for (const auto& it : m_popupItems) {
                    D2D1_RECT_F itemRc = D2D1::RectF(pr.left + 5.0f, y, pr.right - 5.0f, y + 30.0f);
                    if (it.checked) {
                        DrawFillRound(rt, rr, itemRc, 6.0f, pal.selection);
                        if (auto* b = rr.GetBrush(rt, pal.healthy)) {
                            PortPeekUi::DrawVectorIcon(rt, rr.Factory(), UiIconId::Check,
                                D2D1::RectF(itemRc.left + 6.0f, y + 9.0f, itemRc.left + 18.0f, y + 21.0f), b, 1.6f);
                        }
                    }
                    rr.DrawTextEllipsis(rt, it.label, it.checked ? TextRole::BodySemibold : TextRole::Body,
                                        D2D1::RectF(itemRc.left + 24.0f, itemRc.top, itemRc.right - 72.0f, itemRc.bottom),
                                        pal.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    if (!it.detail.empty()) {
                        rr.DrawTextEllipsis(rt, it.detail, TextRole::MonoSmall,
                                            D2D1::RectF(itemRc.right - 70.0f, itemRc.top, itemRc.right - 8.0f, itemRc.bottom),
                                            pal.textSecondary, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    }
                    y += 32.0f;
                }
            }
        });
}

LRESULT CALLBACK MobileCanvasManager::PopupWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    MobileCanvasManager& mgr = MobileCanvasManager::Instance();
    switch (uMsg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hWnd, &ps);
        if (ID2D1RenderTarget* rt = mgr.m_popupRenderer.BeginFrame(mgr.CurrentPalette().surface)) {
            mgr.DrawPopupScene(mgr.m_popupRenderer, rt);
            mgr.m_popupRenderer.EndFrame();
        }
        EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_dpi);
        const int idx = (my >= 5.0f) ? static_cast<int>((my - 5.0f) / 32.0f) : -1;
        const int clamped = (idx >= 0 && static_cast<size_t>(idx) < mgr.m_popupItems.size()) ? idx : -1;
        if (clamped != mgr.m_popupHoveredIdx) {
            mgr.m_popupHoveredIdx = clamped;
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        SetCursor(LoadCursor(nullptr, clamped >= 0 ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_LBUTTONUP: {
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_dpi);
        const int idx = (my >= 5.0f) ? static_cast<int>((my - 5.0f) / 32.0f) : -1;
        mgr.HandlePopupSelection(idx);
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) mgr.CloseDropdown();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK MobileCanvasManager::HostWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    MobileCanvasManager& mgr = MobileCanvasManager::Instance();
    switch (uMsg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hWnd, &ps);
        if (ID2D1RenderTarget* rt = mgr.m_renderer.BeginFrame(mgr.CurrentPalette().background)) {
            mgr.DrawHostScene(mgr.m_renderer, rt);
            if (!mgr.m_renderer.EndFrame()) InvalidateRect(hWnd, nullptr, FALSE);
        }
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_TIMER:
        if (wParam == FEEDBACK_TIMER_ID) {
            KillTimer(hWnd, FEEDBACK_TIMER_ID);
            mgr.m_hasFeedback = false;
            mgr.m_feedbackText.clear();
            mgr.RequestPaint();
        }
        return 0;

    case WM_MOVE: {
        RECT wr{};
        if (GetWindowRect(hWnd, &wr)) {
            mgr.m_userOriginPx = { wr.left, wr.top };
            mgr.m_hasUserPosition = true;
        }
        if (mgr.m_controller) mgr.m_controller->NotifyParentWindowPositionChanged();
        if (mgr.m_hPopupWnd) mgr.CloseDropdown();
        return 0;
    }

    case WM_DPICHANGED: {
        const UINT newDpi = HIWORD(wParam);
        if (newDpi > 0) {
            mgr.m_dpi = newDpi;
            mgr.RecalculateAndApplyLayout(false);
        }
        return 0;
    }

    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        mgr.ApplyDwmAndTheme();
        mgr.RequestPaint();
        return 0;

    case WM_MOUSEMOVE: {
        const float mx = PxToDip(GET_X_LPARAM(lParam), mgr.m_dpi);
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_dpi);
        if (!mgr.m_mouseTracking) {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hWnd, 0 };
            TrackMouseEvent(&tme);
            mgr.m_mouseTracking = true;
        }
        int hov = -1;
        if (my < kToolbarHeightDip) {
            for (size_t i = 0; i < mgr.m_toolbarItems.size(); ++i) {
                if (mgr.m_toolbarItems[i].visible && mgr.m_toolbarItems[i].rect.Contains(mx, my)) {
                    hov = static_cast<int>(i);
                    break;
                }
            }
        }
        if (hov != mgr.m_hoveredToolbarIdx) {
            mgr.m_hoveredToolbarIdx = hov;
            if (hov >= 0) mgr.ShowTooltipForButton(hov);
            else mgr.HideTooltip();
            mgr.RequestPaint();
        }
        int pHov = -1;
        if (mgr.m_state == CanvasStateKind::ServicePicker) {
            for (size_t i = 0; i < mgr.m_overlayButtons.size(); ++i) {
                if (mgr.m_overlayButtons[i].rect.Contains(mx, my)) { pHov = static_cast<int>(i); break; }
            }
            if (pHov != mgr.m_pickerHoveredIdx) {
                mgr.m_pickerHoveredIdx = pHov;
                mgr.RequestPaint();
            }
        }
        SetCursor(LoadCursor(nullptr, (hov >= 0 || pHov >= 0) ? IDC_HAND : IDC_ARROW));
        return 0;
    }

    case WM_MOUSELEAVE:
        mgr.m_mouseTracking = false;
        mgr.m_hoveredToolbarIdx = -1;
        mgr.m_pickerHoveredIdx = -1;
        mgr.HideTooltip();
        mgr.RequestPaint();
        return 0;

    case WM_LBUTTONDOWN: {
        const float mx = PxToDip(GET_X_LPARAM(lParam), mgr.m_dpi);
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_dpi);
        mgr.m_showFocusRing = false;

        if (my < kToolbarHeightDip) {
            for (size_t i = 0; i < mgr.m_toolbarItems.size(); ++i) {
                if (mgr.m_toolbarItems[i].visible && mgr.m_toolbarItems[i].rect.Contains(mx, my)) {
                    mgr.m_pressedToolbarIdx = static_cast<int>(i);
                    SetCapture(hWnd);
                    mgr.RequestPaint();
                    return 0;
                }
            }
            // Unused toolbar area initiates smooth native OS window dragging!
            mgr.CloseDropdown();
            ReleaseCapture();
            SendMessageW(hWnd, WM_NCLBUTTONDOWN, HTCAPTION, lParam);
            return 0;
        }
        mgr.CloseDropdown();
        mgr.DispatchOverlayClick(mx, my);
        return 0;
    }

    case WM_LBUTTONUP: {
        ReleaseCapture();
        const float mx = PxToDip(GET_X_LPARAM(lParam), mgr.m_dpi);
        const float my = PxToDip(GET_Y_LPARAM(lParam), mgr.m_dpi);
        const int prev = mgr.m_pressedToolbarIdx;
        mgr.m_pressedToolbarIdx = -1;
        if (prev >= 0 && static_cast<size_t>(prev) < mgr.m_toolbarItems.size()) {
            const auto& it = mgr.m_toolbarItems[static_cast<size_t>(prev)];
            if (it.visible && it.rect.Contains(mx, my)) {
                mgr.DispatchToolbarButton(it.id);
            }
        }
        mgr.RequestPaint();
        return 0;
    }

    case WM_KEYDOWN: {
        if (wParam == VK_ESCAPE) {
            if (mgr.m_activeDropdown != CanvasToolbarButtonId::None) mgr.CloseDropdown();
            else mgr.CloseCanvas();
            return 0;
        }
        if (wParam == VK_F5) { mgr.RefreshCanvas(); return 0; }
        if (wParam == VK_TAB) {
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            mgr.m_showFocusRing = true;
            const int n = static_cast<int>(mgr.m_toolbarItems.size());
            if (n > 0) {
                for (int step = 0; step < n; ++step) {
                    mgr.m_focusedToolbarIdx = (mgr.m_focusedToolbarIdx + (shift ? -1 : 1) + n) % n;
                    if (mgr.m_toolbarItems[static_cast<size_t>(mgr.m_focusedToolbarIdx)].visible) break;
                }
                mgr.RequestPaint();
            }
            return 0;
        }
        if (wParam == VK_RETURN && mgr.m_focusedToolbarIdx >= 0 &&
            static_cast<size_t>(mgr.m_focusedToolbarIdx) < mgr.m_toolbarItems.size()) {
            mgr.DispatchToolbarButton(mgr.m_toolbarItems[static_cast<size_t>(mgr.m_focusedToolbarIdx)].id);
            return 0;
        }
        break;
    }

    case WM_CLOSE:
        mgr.CloseCanvas();
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

} // namespace MobileCanvas
