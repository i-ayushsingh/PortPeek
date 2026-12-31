#include "ui/uia_provider.h"

#include <oleauto.h>
#include <cmath>

#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "oleaut32.lib")

namespace PortPeekUi {

namespace {

VARIANT MakeBstrVariant(const std::wstring& s) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(s.c_str());
    return v;
}

CONTROLTYPEID ControlTypeForNode(const SceneNode& node) {
    switch (node.kind) {
    case NodeKind::ServiceRow:       return UIA_ListItemControlTypeId;
    case NodeKind::ActionRow:
    case NodeKind::SubRowAction:
    case NodeKind::HeaderIconButton:
    case NodeKind::FooterButton:     return UIA_ButtonControlTypeId;
    case NodeKind::ToggleRow:        return UIA_CheckBoxControlTypeId;
    case NodeKind::SectionHeader:    return UIA_GroupControlTypeId;
    case NodeKind::SegmentedControl: return UIA_RadioButtonControlTypeId;
    case NodeKind::MetadataRow:
    case NodeKind::TextBlock:
    case NodeKind::StateBanner:      return UIA_TextControlTypeId;
    default:                         return UIA_CustomControlTypeId;
    }
}

float ScaleForHwnd(HWND hWnd) {
    UINT dpi = 96;
    if (hWnd) {
        typedef UINT(WINAPI* fnGetDpiForWindow)(HWND);
        static fnGetDpiForWindow pFn = reinterpret_cast<fnGetDpiForWindow>(
            GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
        if (pFn) dpi = pFn(hWnd);
    }
    return dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
}

} // namespace

class FlyoutUiaChildProvider : public IRawElementProviderSimple,
                               public IRawElementProviderFragment,
                               public IInvokeProvider,
                               public ISelectionItemProvider,
                               public IToggleProvider {
public:
    FlyoutUiaChildProvider(FlyoutUiaRootProvider* root, int nodeIndex)
        : m_root(root), m_nodeIndex(nodeIndex) {
        if (m_root) m_root->AddRef();
    }

    ~FlyoutUiaChildProvider() {
        if (m_root) m_root->Release();
    }

    int NodeIndex() const { return m_nodeIndex; }
    void Detach() { m_detached = true; }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple)) {
            *ppv = static_cast<IRawElementProviderSimple*>(this);
        } else if (riid == __uuidof(IRawElementProviderFragment)) {
            *ppv = static_cast<IRawElementProviderFragment*>(this);
        } else if (riid == __uuidof(IInvokeProvider)) {
            *ppv = static_cast<IInvokeProvider*>(this);
        } else if (riid == __uuidof(ISelectionItemProvider)) {
            *ppv = static_cast<ISelectionItemProvider*>(this);
        } else if (riid == __uuidof(IToggleProvider)) {
            *ppv = static_cast<IToggleProvider*>(this);
        } else {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    IFACEMETHODIMP_(ULONG) AddRef() override { return ++m_refCount; }
    IFACEMETHODIMP_(ULONG) Release() override {
        const ULONG c = --m_refCount;
        if (c == 0) delete this;
        return c;
    }

    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }

    IFACEMETHODIMP GetPatternProvider(PATTERNID patternId, IUnknown** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (m_detached || !m_root) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& nodes = m_root->CurrentScene().nodes;
        if (m_nodeIndex < 0 || static_cast<size_t>(m_nodeIndex) >= nodes.size()) return S_OK;
        const auto& node = nodes[m_nodeIndex];

        if (patternId == UIA_InvokePatternId && node.focusable && node.kind != NodeKind::ToggleRow) {
            *ppv_cast(pRetVal) = static_cast<IInvokeProvider*>(this);
            AddRef();
        } else if (patternId == UIA_SelectionItemPatternId && node.kind == NodeKind::ServiceRow) {
            *ppv_cast(pRetVal) = static_cast<ISelectionItemProvider*>(this);
            AddRef();
        } else if (patternId == UIA_TogglePatternId && node.kind == NodeKind::ToggleRow) {
            *ppv_cast(pRetVal) = static_cast<IToggleProvider*>(this);
            AddRef();
        }
        return S_OK;
    }

    IFACEMETHODIMP GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        VariantInit(pRetVal);
        if (m_detached || !m_root) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& scene = m_root->CurrentScene();
        if (m_nodeIndex < 0 || static_cast<size_t>(m_nodeIndex) >= scene.nodes.size()) return S_OK;
        const auto& node = scene.nodes[m_nodeIndex];

        switch (propertyId) {
        case UIA_ControlTypePropertyId:
            pRetVal->vt = VT_I4;
            pRetVal->lVal = ControlTypeForNode(node);
            break;
        case UIA_NamePropertyId: {
            std::wstring name = !node.accessibleName.empty() ? node.accessibleName : node.title;
            if (!node.rightText.empty() && node.kind == NodeKind::ServiceRow && node.accessibleName.empty()) {
                name += L" " + node.rightText;
            }
            *pRetVal = MakeBstrVariant(name);
            break;
        }
        case UIA_HelpTextPropertyId:
            *pRetVal = MakeBstrVariant(!node.accessibleDescription.empty() ? node.accessibleDescription : node.tooltip);
            break;
        case UIA_IsEnabledPropertyId:
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = node.enabled ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case UIA_IsKeyboardFocusablePropertyId:
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = (node.focusable && node.enabled) ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case UIA_HasKeyboardFocusPropertyId:
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = (scene.focusedIndex == m_nodeIndex) ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case UIA_IsOffscreenPropertyId: {
            const float top = node.rect.top - (node.isFixed ? 0.0f : scene.scrollYDip);
            const float bot = node.rect.bottom - (node.isFixed ? 0.0f : scene.scrollYDip);
            const bool off = bot <= scene.scrollTopDip || top >= scene.scrollBottomDip;
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = off ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        }
        default:
            break;
        }
        return S_OK;
    }

    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }

    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) override;

    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        int ids[2] = { UiaAppendRuntimeId, m_nodeIndex + 100 };
        SAFEARRAY* psa = SafeArrayCreateVector(VT_I4, 0, 2);
        if (!psa) return E_OUTOFMEMORY;
        for (LONG i = 0; i < 2; ++i) SafeArrayPutElement(psa, &i, &ids[i]);
        *pRetVal = psa;
        return S_OK;
    }

    IFACEMETHODIMP get_BoundingRectangle(UiaRect* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = {};
        if (m_detached || !m_root) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& scene = m_root->CurrentScene();
        if (m_nodeIndex < 0 || static_cast<size_t>(m_nodeIndex) >= scene.nodes.size()) return S_OK;
        const auto& node = scene.nodes[m_nodeIndex];
        const float scale = ScaleForHwnd(m_root->Hwnd());
        const float dy = node.isFixed ? 0.0f : -scene.scrollYDip;
        POINT tl{ static_cast<LONG>(std::lround(node.rect.left * scale)),
                  static_cast<LONG>(std::lround((node.rect.top + dy) * scale)) };
        ClientToScreen(m_root->Hwnd(), &tl);
        pRetVal->left = static_cast<double>(tl.x);
        pRetVal->top = static_cast<double>(tl.y);
        pRetVal->width = static_cast<double>(node.rect.Width() * scale);
        pRetVal->height = static_cast<double>(node.rect.Height() * scale);
        return S_OK;
    }

    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }

    IFACEMETHODIMP SetFocus() override {
        if (m_detached || !m_root) return UIA_E_ELEMENTNOTAVAILABLE;
        m_root->FocusNode(m_nodeIndex);
        return S_OK;
    }

    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        if (!m_root) { *pRetVal = nullptr; return E_FAIL; }
        *pRetVal = static_cast<IRawElementProviderFragmentRoot*>(m_root);
        m_root->AddRef();
        return S_OK;
    }

    IFACEMETHODIMP Invoke() override {
        if (m_detached || !m_root) return UIA_E_ELEMENTNOTAVAILABLE;
        m_root->InvokeNode(m_nodeIndex);
        return S_OK;
    }

    IFACEMETHODIMP Select() override {
        if (m_detached || !m_root) return UIA_E_ELEMENTNOTAVAILABLE;
        m_root->FocusNode(m_nodeIndex);
        return S_OK;
    }
    IFACEMETHODIMP AddToSelection() override { return Select(); }
    IFACEMETHODIMP RemoveFromSelection() override { return S_OK; }
    IFACEMETHODIMP get_IsSelected(BOOL* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = FALSE;
        if (!m_detached && m_root) {
            const auto& nodes = m_root->CurrentScene().nodes;
            if (m_nodeIndex >= 0 && static_cast<size_t>(m_nodeIndex) < nodes.size()) {
                *pRetVal = nodes[m_nodeIndex].isSelected ? TRUE : FALSE;
            }
        }
        return S_OK;
    }
    IFACEMETHODIMP get_SelectionContainer(IRawElementProviderSimple** pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = nullptr;
        if (m_root) { *pRetVal = static_cast<IRawElementProviderSimple*>(m_root); m_root->AddRef(); }
        return S_OK;
    }

    IFACEMETHODIMP Toggle() override { return Invoke(); }
    IFACEMETHODIMP get_ToggleState(ToggleState* pRetVal) override {
        if (!pRetVal) return E_POINTER;
        *pRetVal = ToggleState_Off;
        if (!m_detached && m_root) {
            const auto& nodes = m_root->CurrentScene().nodes;
            if (m_nodeIndex >= 0 && static_cast<size_t>(m_nodeIndex) < nodes.size()) {
                *pRetVal = nodes[m_nodeIndex].isChecked ? ToggleState_On : ToggleState_Off;
            }
        }
        return S_OK;
    }

private:
    static IUnknown** ppv_cast(IUnknown** p) { return p; }
    std::atomic<ULONG> m_refCount{ 1 };
    FlyoutUiaRootProvider* m_root = nullptr;
    int m_nodeIndex = -1;
    bool m_detached = false;
};

FlyoutUiaRootProvider::FlyoutUiaRootProvider(HWND hWnd, SceneGetter sceneGetter, InvokeHandler onInvoke, FocusHandler onFocus)
    : m_hWnd(hWnd), m_getScene(std::move(sceneGetter)), m_onInvoke(std::move(onInvoke)), m_onFocus(std::move(onFocus)) {}

FlyoutUiaRootProvider::~FlyoutUiaRootProvider() {
    InvalidateChildren();
}

void FlyoutUiaRootProvider::InvalidateChildren() {
    for (auto* c : m_children) {
        if (c) {
            c->Detach();
            c->Release();
        }
    }
    m_children.clear();
}

void FlyoutUiaRootProvider::NotifyFocusChanged(int nodeIndex) {
    if (!m_hWnd || !IsWindow(m_hWnd)) return;
    if (nodeIndex >= 0) {
        if (auto* child = GetOrCreateChild(nodeIndex)) {
            UiaRaiseAutomationEvent(static_cast<IRawElementProviderSimple*>(child), UIA_AutomationFocusChangedEventId);
        }
    }
}

void FlyoutUiaRootProvider::NotifySelectionChanged(int nodeIndex) {
    if (!m_hWnd || !IsWindow(m_hWnd)) return;
    if (nodeIndex >= 0) {
        if (auto* child = GetOrCreateChild(nodeIndex)) {
            UiaRaiseAutomationEvent(static_cast<IRawElementProviderSimple*>(child), UIA_SelectionItem_ElementSelectedEventId);
        }
    }
}

void FlyoutUiaRootProvider::NotifyStructureChanged() {
    if (!m_hWnd || !IsWindow(m_hWnd)) return;
    InvalidateChildren();
    UiaRaiseStructureChangedEvent(
        static_cast<IRawElementProviderSimple*>(this),
        StructureChangeType_ChildrenInvalidated, nullptr, 0);
}

FlyoutUiaChildProvider* FlyoutUiaRootProvider::GetOrCreateChild(int index) {
    const auto& nodes = CurrentScene().nodes;
    if (index < 0 || static_cast<size_t>(index) >= nodes.size()) return nullptr;
    for (auto* c : m_children) {
        if (c && c->NodeIndex() == index) return c;
    }
    auto* created = new FlyoutUiaChildProvider(this, index);
    m_children.push_back(created);
    return created;
}

std::vector<int> FlyoutUiaRootProvider::FocusableIndices() const {
    std::vector<int> out;
    const auto& nodes = CurrentScene().nodes;
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].focusable || nodes[i].kind == NodeKind::SectionHeader || nodes[i].kind == NodeKind::StateBanner) {
            out.push_back(static_cast<int>(i));
        }
    }
    return out;
}

IFACEMETHODIMP FlyoutUiaChildProvider::Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = nullptr;
    if (m_detached || !m_root) return UIA_E_ELEMENTNOTAVAILABLE;
    if (direction == NavigateDirection_Parent) {
        *pRetVal = static_cast<IRawElementProviderFragment*>(m_root);
        m_root->AddRef();
        return S_OK;
    }
    if (direction == NavigateDirection_NextSibling || direction == NavigateDirection_PreviousSibling) {
        *pRetVal = m_root->NavigateChildSibling(m_nodeIndex, direction == NavigateDirection_NextSibling);
        return S_OK;
    }
    return S_OK;
}

IRawElementProviderFragment* FlyoutUiaRootProvider::NavigateChildSibling(int nodeIndex, bool next) {
    const auto idxs = FocusableIndices();
    for (size_t i = 0; i < idxs.size(); ++i) {
        if (idxs[i] == nodeIndex) {
            if (next && i + 1 < idxs.size()) {
                if (auto* c = GetOrCreateChild(idxs[i + 1])) {
                    c->AddRef();
                    return static_cast<IRawElementProviderFragment*>(c);
                }
            } else if (!next && i > 0) {
                if (auto* c = GetOrCreateChild(idxs[i - 1])) {
                    c->AddRef();
                    return static_cast<IRawElementProviderFragment*>(c);
                }
            }
            return nullptr;
        }
    }
    return nullptr;
}

IFACEMETHODIMP FlyoutUiaRootProvider::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple)) {
        *ppv = static_cast<IRawElementProviderSimple*>(this);
    } else if (riid == __uuidof(IRawElementProviderFragment)) {
        *ppv = static_cast<IRawElementProviderFragment*>(this);
    } else if (riid == __uuidof(IRawElementProviderFragmentRoot)) {
        *ppv = static_cast<IRawElementProviderFragmentRoot*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

IFACEMETHODIMP_(ULONG) FlyoutUiaRootProvider::AddRef() { return ++m_refCount; }
IFACEMETHODIMP_(ULONG) FlyoutUiaRootProvider::Release() {
    const ULONG c = --m_refCount;
    if (c == 0) delete this;
    return c;
}

IFACEMETHODIMP FlyoutUiaRootProvider::get_ProviderOptions(ProviderOptions* pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::GetPatternProvider(PATTERNID, IUnknown** pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = nullptr;
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal) {
    if (!pRetVal) return E_POINTER;
    VariantInit(pRetVal);
    switch (propertyId) {
    case UIA_ControlTypePropertyId:
        pRetVal->vt = VT_I4;
        pRetVal->lVal = UIA_WindowControlTypeId;
        break;
    case UIA_NamePropertyId:
        *pRetVal = MakeBstrVariant(L"PortPeek");
        break;
    case UIA_IsEnabledPropertyId:
        pRetVal->vt = VT_BOOL;
        pRetVal->boolVal = VARIANT_TRUE;
        break;
    default:
        break;
    }
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) {
    if (!pRetVal) return E_POINTER;
    return UiaHostProviderFromHwnd(m_hWnd, pRetVal);
}

IFACEMETHODIMP FlyoutUiaRootProvider::Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = nullptr;
    const auto idxs = FocusableIndices();
    if (idxs.empty()) return S_OK;

    if (direction == NavigateDirection_FirstChild) {
        if (auto* c = GetOrCreateChild(idxs.front())) {
            *pRetVal = static_cast<IRawElementProviderFragment*>(c);
            c->AddRef();
        }
    } else if (direction == NavigateDirection_LastChild) {
        if (auto* c = GetOrCreateChild(idxs.back())) {
            *pRetVal = static_cast<IRawElementProviderFragment*>(c);
            c->AddRef();
        }
    }
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::GetRuntimeId(SAFEARRAY** pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = nullptr;
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::get_BoundingRectangle(UiaRect* pRetVal) {
    if (!pRetVal) return E_POINTER;
    RECT rc{};
    if (m_hWnd) GetWindowRect(m_hWnd, &rc);
    pRetVal->left = rc.left;
    pRetVal->top = rc.top;
    pRetVal->width = rc.right - rc.left;
    pRetVal->height = rc.bottom - rc.top;
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = nullptr;
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::SetFocus() {
    if (m_hWnd) ::SetFocus(m_hWnd);
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = static_cast<IRawElementProviderFragmentRoot*>(this);
    AddRef();
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = nullptr;
    if (!m_hWnd) return S_OK;
    POINT pt{ static_cast<LONG>(x), static_cast<LONG>(y) };
    ScreenToClient(m_hWnd, &pt);
    const float scale = ScaleForHwnd(m_hWnd);
    const float dx = static_cast<float>(pt.x) / scale;
    const float dy = static_cast<float>(pt.y) / scale;
    const auto& scene = CurrentScene();
    for (int i = static_cast<int>(scene.nodes.size()) - 1; i >= 0; --i) {
        const auto& n = scene.nodes[i];
        const float offY = n.isFixed ? 0.0f : -scene.scrollYDip;
        if (dx >= n.rect.left && dx < n.rect.right && dy >= n.rect.top + offY && dy < n.rect.bottom + offY) {
            if (auto* c = GetOrCreateChild(i)) {
                *pRetVal = static_cast<IRawElementProviderFragment*>(c);
                c->AddRef();
            }
            return S_OK;
        }
    }
    return S_OK;
}

IFACEMETHODIMP FlyoutUiaRootProvider::GetFocus(IRawElementProviderFragment** pRetVal) {
    if (!pRetVal) return E_POINTER;
    *pRetVal = nullptr;
    const int idx = CurrentScene().focusedIndex;
    if (idx >= 0) {
        if (auto* c = GetOrCreateChild(idx)) {
            *pRetVal = static_cast<IRawElementProviderFragment*>(c);
            c->AddRef();
        }
    }
    return S_OK;
}

} // namespace PortPeekUi
