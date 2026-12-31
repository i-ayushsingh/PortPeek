#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct DiscoveredSession {
    std::wstring applicationId;    // e.g. "ephe"
    std::wstring applicationName;  // e.g. "Ephe"
    std::wstring sessionId;        // e.g. "abc123"
    std::wstring sessionName;      // e.g. "College Notes"
    std::wstring version;          // e.g. "0.8.0"
    uint16_t     port = 0;         // e.g. 5500
    std::wstring localUrl;         // e.g. "http://localhost:5500"
    std::wstring hostUrl;          // e.g. "http://localhost:5500/?role=desktop"
    std::wstring status;           // e.g. "active"
    int          connectedDevices = 0;

    // Helper to get the preferred launch URL for opening desktop host experience
    std::wstring GetLaunchUrl() const {
        return !hostUrl.empty() ? hostUrl : localUrl;
    }
};

enum class EpheIntegrationStatus {
    NotInstalled,
    InstalledInactive,
    Active,
    StaleOnly,
    MalformedManifest,
    UnsupportedProtocol,
    Timeout
};

struct EpheDiscoveryReport {
    EpheIntegrationStatus status = EpheIntegrationStatus::NotInstalled;
    bool epheInstalled = false;
    std::vector<DiscoveredSession> sessions;
    size_t staleCount = 0;
    size_t malformedCount = 0;
    size_t unsupportedVersionCount = 0;
    std::wstring detail;
};

class IAppDiscoveryProvider {
public:
    virtual ~IAppDiscoveryProvider() = default;
    virtual std::wstring GetProviderId() const = 0;
    virtual std::vector<DiscoveredSession> DiscoverSessions() = 0;
};

class EpheDiscoveryProvider : public IAppDiscoveryProvider {
public:
    std::wstring GetProviderId() const override { return L"ephe"; }
    std::vector<DiscoveredSession> DiscoverSessions() override;

    // Detailed report distinguishing NotInstalled, InstalledInactive, Stale, Malformed, Unsupported, Active.
    static EpheDiscoveryReport DiscoverDetailed(const std::wstring& directoryPath = L"",
                                                bool verifyReachability = true,
                                                bool verifyEpheHttp = true);

    // Public helpers for verification, testing, and custom directory probing
    static std::vector<DiscoveredSession> DiscoverFromDirectory(const std::wstring& directoryPath, bool verifyReachability = true);
    static bool ParseAndValidateManifest(const std::string& jsonContent, DiscoveredSession& outSession,
                                         std::wstring* outReason = nullptr);
    static bool VerifyLocalPortReachable(uint16_t port, int timeoutMs = 40);
    // Bounded loopback HTTP sanity probe confirming endpoint looks like Ephe (not just any TCP listener).
    static bool VerifyEpheHttpResponse(uint16_t port, int timeoutMs = 150);
};

class EpheLauncher {
public:
    static std::wstring FindEpheExecutable();
    static bool IsEpheAvailable();
    static bool LaunchNewSession(const std::wstring& customExePath = L"");
};

class AppDiscoveryManager {
public:
    static AppDiscoveryManager& Instance();

    void RegisterProvider(std::unique_ptr<IAppDiscoveryProvider> provider);
    std::vector<DiscoveredSession> DiscoverAllVerifiedSessions();
    std::vector<DiscoveredSession> GetCachedSessions() const;
    void Refresh();

private:
    AppDiscoveryManager();
    mutable std::mutex m_mutex;
    std::vector<std::unique_ptr<IAppDiscoveryProvider>> m_providers;
    std::vector<DiscoveredSession> m_cachedSessions;
};
