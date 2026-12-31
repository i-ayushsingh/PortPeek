#include "core/service_share.h"

namespace PortPeekCore {

namespace {

std::wstring StripQueryAndFragment(const std::wstring& url) {
    const size_t q = url.find_first_of(L"?#");
    return (q == std::wstring::npos) ? url : url.substr(0, q);
}

} // namespace

std::wstring FormatQuickShareDetails(const QuickShareDetailsInput& in) {
    std::wstring out;
    if (!in.displayName.empty()) {
        out += in.displayName + L"\n";
    }
    if (in.isWebEligible && !in.localUrl.empty()) {
        out += L"URL: " + StripQueryAndFragment(in.localUrl) + L"\n";
    }
    if (!in.framework.empty()) {
        out += L"Framework: " + in.framework + L"\n";
    }
    if (!in.runtime.empty()) {
        out += L"Runtime: " + in.runtime + L"\n";
    }
    if (!in.isWebEligible && !in.transport.empty()) {
        out += L"Protocol: " + in.transport + L"\n";
    }
    if (in.port > 0) {
        out += L"Port: " + std::to_wstring(in.port) + L"\n";
    }
    if (!in.verificationStatus.empty()) {
        out += L"Status: " + in.verificationStatus + L"\n";
    }
    while (!out.empty() && out.back() == L'\n') {
        out.pop_back();
    }
    return out;
}

} // namespace PortPeekCore
