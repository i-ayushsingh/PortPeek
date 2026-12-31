#pragma once

#include "core/discovery_engine.h"
#include "core/discovery_model.h"

#include <memory>

namespace PortPeekPlatform {

// Raw endpoint/process observation adapter over documented Windows APIs
// (GetExtendedTcpTable / GetExtendedUdpTable / NtQueryInformationProcess).
std::unique_ptr<PortPeekCore::IDiscoverySource> CreateWin32DiscoverySource();

// Demand-driven process resource sampler (working set, private bytes, uptime,
// valid-interval CPU). Never fabricates zero values on failure.
std::unique_ptr<PortPeekCore::IResourceSampler> CreateWin32ResourceSampler();

// Demand-driven Windows service description lookup (called only when user opens
// a service details panel). Never modifies or controls Windows services.
std::wstring QueryWindowsServiceDescription(const std::wstring& serviceName);

} // namespace PortPeekPlatform
