#include "core/AppState.h"
#include <QCoreApplication>
#include <iostream>

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    hiko::AppState state;

    if (state.targets().size() < 15) {
        std::cerr << "Expected >= 15 mock launch targets\n";
        return 1;
    }
    if (state.accounts().isEmpty()) {
        std::cerr << "Expected mock accounts\n";
        return 2;
    }
    if (state.servers().size() < 2) {
        std::cerr << "Expected mock local servers\n";
        return 3;
    }
    if (state.providers().size() < 8) {
        std::cerr << "Expected unified provider configs\n";
        return 4;
    }

    // Verify instance creation & server policy enforcement
    hiko::LaunchTarget inst;
    inst.name = "UnitTest Instance";
    inst.mcVersion = "1.21.4";
    inst.loader = hiko::LoaderType::Fabric;
    const QString id = state.addInstance(inst);
    if (!state.findTarget(id)) {
        std::cerr << "Failed to create mock instance\n";
        return 5;
    }

    QString refusal;
    const bool allowedUnderMax1 = state.canStartAnotherServer(
        state.systemInfo(), 1, hiko::ResourcePolicy::MaxOneServer, &refusal);
    if (allowedUnderMax1 || refusal.isEmpty()) {
        std::cerr << "Expected MaxOneServer policy to refuse second server\n";
        return 6;
    }

    std::cout << "hiko_models_test PASSED (" << state.targets().size()
              << " targets, " << state.servers().size() << " servers, "
              << state.providers().size() << " providers)\n";
    return 0;
}
