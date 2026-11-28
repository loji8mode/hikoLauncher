#pragma once

#include "Models.h"
#include <QString>
#include <QVector>

namespace hiko {

// Architectural boundary interfaces for future Prism Launcher / hiko-core integration.
// Milestone 1 implements GUI + interactive mock services in AppState without heavy
// placeholder backend layers; future milestones will bind real services behind these contracts.

class ILaunchBackend {
public:
    virtual ~ILaunchBackend() = default;
    virtual bool isMockBackend() const { return true; }
    virtual QString backendLabel() const { return "Mock GUI Prototype (Prism backend planned)"; }
};

class IResourceProviderRegistry {
public:
    virtual ~IResourceProviderRegistry() = default;
    virtual QVector<ProviderConfig> listProviders() const = 0;
};

class ILocalServerBackend {
public:
    virtual ~ILocalServerBackend() = default;
    virtual bool canStartAnotherServer(const SystemProbeInfo& sys,
                                       int runningCount,
                                       ResourcePolicy policy,
                                       QString* reasonOut) const = 0;
};

} // namespace hiko
