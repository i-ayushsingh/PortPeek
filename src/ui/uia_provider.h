#pragma once

#include <windows.h>
#include <ole2.h>
#include <uiautomation.h>
#include <atomic>
#include <functional>
#include <vector>

#include "ui/components.h"

namespace PortPeekUi {

class FlyoutUiaChildProvider;

class FlyoutUiaRootProvider : public IRawElementProviderSimple,
                              public IRawElementProviderFragment,
                              public IRawElementProviderFragmentRoot {
public:
    using SceneGetter = std::function<const SceneModel&()>;
    using InvokeHandler = std::function<void(int nodeIndex)>;
    using FocusHandler = std::function<void(int nodeIndex)>;

    FlyoutUiaRootProvider(HWND hWnd, SceneGetter sceneGetter, InvokeHandler onInvoke, FocusHandler onFocus);
    ~FlyoutUiaRootProvider();

    void InvalidateChildren();
    void NotifyFocusChanged(int nodeIndex);
    void NotifySelectionChanged(int nodeIndex);
    void NotifyStructureChanged();
    IRawElementProviderFragment* NavigateChildSibling(int nodeIndex, bool next);

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    // IRawElementProviderSimple
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* pRetVal) override;
    IFACEMETHODIMP GetPatternProvider(PATTERNID patternId, IUnknown** pRetVal) override;
    IFACEMETHODIMP GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal) override;
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) override;

    // IRawElementProviderFragment
    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) override;
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** pRetVal) override;
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* pRetVal) override;
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal) override;
    IFACEMETHODIMP SetFocus() override;
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal) override;

    // IRawElementProviderFragmentRoot
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** pRetVal) override;
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** pRetVal) override;

    HWND Hwnd() const { return m_hWnd; }
    const SceneModel& CurrentScene() const { return m_getScene(); }
    void InvokeNode(int index) { if (m_onInvoke) m_onInvoke(index); }
    void FocusNode(int index) { if (m_onFocus) m_onFocus(index); }

private:
    FlyoutUiaChildProvider* GetOrCreateChild(int index);
    std::vector<int> FocusableIndices() const;

    std::atomic<ULONG> m_refCount{ 1 };
    HWND m_hWnd = nullptr;
    SceneGetter m_getScene;
    InvokeHandler m_onInvoke;
    FocusHandler m_onFocus;
    std::vector<FlyoutUiaChildProvider*> m_children;
};

} // namespace PortPeekUi
