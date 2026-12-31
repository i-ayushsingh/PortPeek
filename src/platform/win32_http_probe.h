#pragma once

#include "core/http_probe.h"
#include <memory>

namespace PortPeekPlatform {

std::unique_ptr<PortPeekCore::IHttpProbe> CreateWin32HttpProbe();

} // namespace PortPeekPlatform
