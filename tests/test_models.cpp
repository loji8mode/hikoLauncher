#include "core/AppState.h"
#include <QCoreApplication>
#include <iostream>

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    hiko::AppState state;

    if (state.targets().size() < 15) {
        std::cerr << "Expected >= 15 unified profiles\n";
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
    if (state.serverResourceHistory().size() < 10) {
        std::cerr << "Expected initial server resource usage history\n";
        return 5;
    }

    // 1. Verify unified profile creation
    hiko::LaunchTarget inst;
    inst.name = "UnitTest Profile";
    inst.mcVersion = "1.21.4";
    inst.loader = hiko::LoaderType::Fabric;
    const QString id = state.addInstance(inst);
    if (!state.findTarget(id)) {
        std::cerr << "Failed to create mock profile\n";
        return 6;
    }

    // 2. Verify installing a ready-made Modpack creates a new independent profile
    const int beforeTargets = state.targets().size();
    hiko::ContentProject pack;
    pack.canonicalId = "canon:test-pack";
    pack.name = "Test Modpack";
    pack.type = hiko::ContentType::Modpack;
    pack.primarySource = "Modrinth";
    pack.latestVersion = "1.0.0";
    pack.supportedMcVersions = {"1.21.4"};
    pack.supportedLoaders = {"Fabric"};
    const QString packId = state.installContentToProfile(id, pack, "Modrinth", "1.0.0");
    if (state.targets().size() != beforeTargets + 1 || !state.findTarget(packId) ||
        state.findTarget(packId)->origin != hiko::ProfileOrigin::Modpack) {
        std::cerr << "Expected modpack install to create a new independent Modpack profile\n";
        return 7;
    }

    // 3. Verify compatible mod update preserves MC version & loader
    auto* sakura = state.findTarget("inst-sakura-fabric");
    if (!sakura) {
        std::cerr << "Expected default Sakura profile\n";
        return 8;
    }
    const QString origMc = sakura->mcVersion;
    const auto origLoader = sakura->loader;
    const int updatedMods = state.updateAllCompatibleContentMock(sakura->id, hiko::ContentType::Mod);
    if (updatedMods < 1 || sakura->mcVersion != origMc || sakura->loader != origLoader) {
        std::cerr << "Expected compatible mod update to update >=1 mod while preserving MC version and loader\n";
        return 9;
    }

    // 4. Verify preset creation and application
    const QString presetId = state.createPresetFromProfile(sakura->id, "UnitTest Preset");
    if (presetId.isEmpty()) {
        std::cerr << "Failed to create preset from profile\n";
        return 10;
    }
    const int applied = state.applyPresetToProfileMock(presetId, id);
    if (applied < 1) {
        std::cerr << "Expected preset application to add content items\n";
        return 11;
    }

    // 5. Verify server resource policy enforcement
    QString refusal;
    const bool allowedUnderMax1 = state.canStartAnotherServer(
        state.systemInfo(), 1, hiko::ResourcePolicy::MaxOneServer, &refusal);
    if (allowedUnderMax1 || refusal.isEmpty()) {
        std::cerr << "Expected MaxOneServer policy to refuse second server\n";
        return 12;
    }

    std::cout << "hiko_models_test PASSED (" << state.targets().size()
              << " profiles, " << state.servers().size() << " servers, "
              << state.providers().size() << " providers, "
              << state.serverResourceHistory().size() << " metric samples)\n";
    return 0;
}
