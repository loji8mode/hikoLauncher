#pragma once

#include "Models.h"

namespace hiko {

// Read-only Linux host hardware & tool discovery (/proc/meminfo, /proc/cpuinfo, PATH).
class SystemProbe {
public:
    static SystemProbeInfo probeReadOnly();
};

} // namespace hiko
