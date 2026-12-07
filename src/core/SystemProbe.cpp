#include "SystemProbe.h"
#include "ZeroTierService.h"

#include <QFile>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>

namespace hiko {

SystemProbeInfo SystemProbe::probeReadOnly() {
    SystemProbeInfo info;
    info.cpuCores = qMax(1, QThread::idealThreadCount());

    QFile memFile("/proc/meminfo");
    if (memFile.open(QIODevice::ReadOnly)) {
        const QString content = QString::fromUtf8(memFile.readAll());
        for (const QString& line : content.split('\n')) {
            if (line.startsWith("MemTotal:")) {
                const auto parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (parts.size() >= 2) info.totalRamMb = parts[1].toInt() / 1024;
            } else if (line.startsWith("MemAvailable:")) {
                const auto parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (parts.size() >= 2) info.availableRamMb = parts[1].toInt() / 1024;
            }
        }
    }

    QFile cpuFile("/proc/cpuinfo");
    if (cpuFile.open(QIODevice::ReadOnly)) {
        const QString content = QString::fromUtf8(cpuFile.readAll());
        for (const QString& line : content.split('\n')) {
            if (line.startsWith("model name")) {
                const int idx = line.indexOf(':');
                if (idx >= 0) {
                    info.cpuModel = line.mid(idx + 1).trimmed();
                    break;
                }
            }
        }
    }

    info.hasGameMode = !QStandardPaths::findExecutable("gamemoderun").isEmpty();
    info.hasMangoHud = !QStandardPaths::findExecutable("mangohud").isEmpty();
    info.hasZeroTier = !QStandardPaths::findExecutable("zerotier-cli").isEmpty();
    info.localLanIp = ZeroTierService::detectPrimaryLanIp();
    return info;
}

} // namespace hiko
