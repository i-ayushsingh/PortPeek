#pragma once

#include "core/process_platform.h"
#include <memory>

namespace PortPeekPlatform {

std::unique_ptr<PortPeekCore::IProcessPlatform> CreateWin32ProcessPlatform();

} // namespace PortPeekPlatform
