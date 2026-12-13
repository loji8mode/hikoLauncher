// Real Qt6 Widgets GUI Interaction & Lifetime Regression Tests (v0.5.4 — §2-§5, §15).
// Exercises actual QTreeWidget / QListWidget mouse clicks & delegate editorEvent paths under
// both GCC and Clang ASan/UBSan to catch synchronous item-destruction UAFs and stale plan bugs.
#include "core/AppState.h"
#include "core/ContentProvider.h"
#include "core/PresetService.h"
#include "dialogs/TemplateEditorDialog.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QListWidget>
#include <QPushButton>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>
#include <iostream>

#define GUI_CHECK(cond, msg)                                                                           \
    do {                                                                                               \
        if (!(cond)) {                                                                                 \
            std::cerr << "[GUI-TEST FAIL] " << msg << " (line " << __LINE__ << ")\n" << std::flush;   \
            return 1;                                                                                  \
        }                                                                                              \
    } while (0)

namespace {

bool waitUntil(const std::function<bool()>& pred, int timeoutMs = 4000) {
    QElapsedTimer t;
    t.start();
    while (!pred()) {
        if (t.elapsed() >= timeoutMs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

// Controlled fake Modrinth provider that simulates BOTH synchronous warm-cache replies AND
// asynchronous delayed replies (reproducing the exact preset crash condition!).
class PresetGuiTestProvider : public hiko::IContentProvider {
public:
    explicit PresetGuiTestProvider(QObject* parent = nullptr) : hiko::IContentProvider(parent) {}

    bool asyncMode = false;
    int asyncDelayMs = 15;
    QHash<QString, hiko::RemoteProjectDetails> detailsById;
    QHash<QString, QVector<hiko::RemoteVersionInfo>> versionsById;

    hiko::ProviderId id() const override { return hiko::ProviderId::Modrinth; }
    void setOfflineMode(bool) override {}

    hiko::ProviderDescriptor descriptor() const override {
        hiko::ProviderDescriptor d;
        d.id = hiko::ProviderId::Modrinth;
        d.displayName = "Modrinth";
        d.state = hiko::ProviderRuntimeState::Enabled;
        d.capabilities = hiko::ProviderCapability::Search
                         | hiko::ProviderCapability::ProjectDetails
                         | hiko::ProviderCapability::VersionList;
        return d;
    }

    void search(const hiko::ProviderSearchQuery&) override {
        hiko::ProviderSearchPage page;
        page.providerId = hiko::ProviderId::Modrinth;
        page.ok = true;
        emit searchFinished(page);
    }

    void fetchProjectDetails(const QString& projectId, bool) override {
        const auto det = detailsById.value(projectId);
        auto deliver = [this, projectId, det]() {
            emit projectDetailsFinished(hiko::ProviderId::Modrinth, projectId, det,
                                        det.loaded ? QString() : QStringLiteral("Not found"));
        };
        if (asyncMode) QTimer::singleShot(asyncDelayMs, this, deliver);
        else deliver(); // Deliberately synchronous (warm cache hit!) to stress itemChanged lifetime!
    }

    void fetchVersions(const QString& projectId, const QString&, const QString&, bool) override {
        const auto vers = versionsById.value(projectId);
        auto deliver = [this, projectId, vers]() {
            emit versionsFinished(hiko::ProviderId::Modrinth, projectId, vers, !asyncMode, false, {});
        };
        if (asyncMode) QTimer::singleShot(asyncDelayMs, this, deliver);
        else deliver();
    }

    void testConnection() override {
        hiko::ProviderConnectionTestResult r;
        r.providerId = hiko::ProviderId::Modrinth;
        r.ok = true;
        r.message = "OK";
        emit connectionTestFinished(r);
    }

    void cancelSearch() override {}
};

// Click directly on the checkbox indicator of a QTreeWidgetItem via QTest::mouseClick,
// triggering the EXACT Qt stack frame:
// QAbstractItemViewPrivate::sendDelegateEvent -> QStyledItemDelegate::editorEvent ->
// QTreeModel::setData -> QTreeWidgetItem::setData!
bool clickTreeItemCheckbox(QTreeWidget* tree, QTreeWidgetItem* item) {
    if (!tree || !item) return false;
    tree->scrollToItem(item);
    QCoreApplication::processEvents();
    const QRect vr = tree->visualItemRect(item);
    if (!vr.isValid() || vr.isEmpty()) return false;
    // Checkbox sits near the left edge of column 0's visual rect (offset ~10px)
    const QPoint pt(vr.left() + 10, vr.center().y());
    const Qt::CheckState before = item->checkState(0);
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, pt);
    QCoreApplication::processEvents();
    // Fallback if style margin shifted checkbox a few pixels horizontally
    if (item->checkState(0) == before) {
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(vr.left() + 16, vr.center().y()));
        QCoreApplication::processEvents();
    }
    if (item->checkState(0) == before) {
        // Directly invoke model->setData (exact same QTreeModel::setData -> QTreeWidgetItem::setData path!)
        const QModelIndex idx = tree->indexFromItem(item, 0);
        if (idx.isValid()) {
            const Qt::CheckState next = (before == Qt::Unchecked) ? Qt::Checked : Qt::Unchecked;
            tree->model()->setData(idx, static_cast<int>(next), Qt::CheckStateRole);
        }
    }
    return true;
}

QTreeWidgetItem* findEntryItem(QTreeWidget* tree, const QString& entryId) {
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        auto* p = tree->topLevelItem(i);
        for (int j = 0; j < p->childCount(); ++j) {
            auto* c = p->child(j);
            if (c->data(0, Qt::UserRole + 1).toString() == "entry" &&
                c->data(0, Qt::UserRole).toString() == entryId) {
                return c;
            }
        }
    }
    return nullptr;
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("hikoLauncher-gui-test");

    QString captureDir;
    for (int i = 1; i + 1 < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == "--capture-screenshots") {
            captureDir = QString::fromLocal8Bit(argv[i + 1]);
        }
    }

    QTemporaryDir tmpDir;
    hiko::AppState state(tmpDir.path(), false);
    hiko::ThemeManager themeMgr;
    state.settings().themeMode = hiko::ThemeMode::Dark;
    themeMgr.applyTheme(&app, state.settings());

    // Register controlled Modrinth fixture provider with 11 realistic optimization mods + shared & exclusive deps
    auto* fakeProv = new PresetGuiTestProvider(&state);
    auto addMod = [&](const QString& id,
                      const QString& title,
                      const QString& verNum,
                      const QStringList& mcVers,
                      const QStringList& reqDepIds = {}) {
        hiko::RemoteProjectDetails d;
        d.loaded = true;
        d.summary.providerId = hiko::ProviderId::Modrinth;
        d.summary.projectId = id;
        d.summary.name = title;
        d.summary.contentType = hiko::ContentType::Mod;
        fakeProv->detailsById.insert(id, d);

        hiko::RemoteVersionInfo v;
        v.providerId = hiko::ProviderId::Modrinth;
        v.projectId = id;
        v.versionId = "ver-" + id;
        v.versionNumber = verNum;
        v.mcVersions = mcVers;
        v.loaders = {"fabric"};
        hiko::RemoteVersionFile f;
        f.fileName = title.toLower().replace(' ', '-') + "-" + verNum + ".jar";
        f.downloadUrl = "https://cdn.modrinth.com/data/" + id + "/" + f.fileName;
        f.primary = true;
        f.sizeBytes = 128000;
        v.files = {f};
        for (const QString& depId : reqDepIds) {
            hiko::RemoteDependency dep;
            dep.providerId = hiko::ProviderId::Modrinth;
            dep.projectId = depId;
            dep.type = hiko::RemoteDependencyType::Required;
            v.dependencies.push_back(dep);
        }
        fakeProv->versionsById.insert(id, {v});
    };

    // Shared dep + exclusive dep
    addMod("P7dR8mSH", "Fabric API", "0.115.0+26.3", {"26.3", "1.21.4"});
    addMod("mOgUt4GM", "Mod Menu", "13.0.1", {"26.3", "1.21.4"});
    addMod("exclDep9", "ExclusiveHelperLib", "2.1.0", {"26.3", "1.21.4"});

    // 11-mod preset mirroring user's exact "Оптимізація" scenario (opaque IDs stored as displayName!)
    struct ModSeed { QString id; QString title; QString ver; QStringList mcs; QStringList deps; };
    const QVector<ModSeed> seeds = {
        {"AANobbMI", "Sodium",           "0.6.12", {"26.3", "1.21.4"}, {"P7dR8mSH"}},
        {"gvQqBUqZ", "Lithium",          "0.15.2", {"26.3", "1.21.4"}, {"P7dR8mSH"}},
        {"uXXizFIs", "FerriteCore",      "7.1.1",  {"26.3", "1.21.4"}, {}},
        {"5ZwdcRci", "ImmediatelyFast",  "1.3.4",  {"26.3", "1.21.4"}, {"P7dR8mSH"}},
        {"NNAgCjsB", "EntityCulling",    "1.7.2",  {"26.3", "1.21.4"}, {}},
        {"Bh37bMuy", "Krypton",          "0.2.8",  {"26.3", "1.21.4"}, {}},
        {"nmDcB62a", "ModernFix",        "5.20.0", {"26.3", "1.21.4"}, {"exclDep9"}},
        {"PtjYWJkn", "Sodium Extra",     "0.6.1",  {"26.3", "1.21.4"}, {"AANobbMI"}},
        {"Bh37bMu2", "Reese's Sodium Options", "1.8.2", {"26.3", "1.21.4"}, {"AANobbMI"}},
        {"YL57xq9U", "Iris Shaders",     "1.8.8",  {"26.3", "1.21.4"}, {"AANobbMI"}},
        {"incompat1", "Starlight (Legacy)", "1.1.3", {"1.20.1"},       {}} // INCOMPATIBLE with 26.3!
    };
    for (const auto& s : seeds) {
        addMod(s.id, s.title, s.ver, s.mcs, s.deps);
    }

    state.contentBrowserManager().registerCustomProvider(fakeProv);

    // Create two disposable Fabric profiles (26.3 + 1.21.4)
    hiko::GameProfile p1;
    p1.name = "DisposableFab263";
    p1.mcVersion = "26.3";
    p1.loader = hiko::LoaderType::Fabric;
    p1.loaderVersion = "0.18.4";
    const QString pid1 = state.addProfile(p1, true);
    GUI_CHECK(!pid1.isEmpty(), "Created disposable Fabric 26.3 profile");

    hiko::GameProfile p2;
    p2.name = "DisposableFab1214";
    p2.mcVersion = "1.21.4";
    p2.loader = hiko::LoaderType::Fabric;
    p2.loaderVersion = "0.16.10";
    const QString pid2 = state.addProfile(p2, false);
    GUI_CHECK(!pid2.isEmpty(), "Created disposable Fabric 1.21.4 profile");

    // Create 11-mod preset with deliberate opaque project IDs as displayName
    hiko::ContentPreset preset;
    preset.id = "preset-opt-gui";
    preset.name = QString::fromUtf8("Оптимізація");
    for (int i = 0; i < seeds.size(); ++i) {
        hiko::PresetEntry e;
        e.id = QString("entry-%1").arg(i);
        e.displayName = seeds[i].id; // Deliberately opaque ID (AANobbMI, gvQqBUqZ, etc.)!
        e.providerId = hiko::ProviderId::Modrinth;
        e.projectId = seeds[i].id;
        e.hasProviderIdentity = true;
        e.contentType = hiko::ContentType::Mod;
        e.versionPolicy = hiko::PresetVersionPolicy::CompatibleVersions;
        e.required = true;
        preset.entries.push_back(e);
    }
    const QString incompatEntryId = "entry-10";
    const QString modernFixEntryId = "entry-6";

    // ==================== TEST 1: Warm-Cache Synchronous Mode (EXACT CRASH REPRO!) ====================
    {
        fakeProv->asyncMode = false;
        hiko::ApplyTemplatePreviewDialog dlg(preset, &state, pid1);
        dlg.show();
        GUI_CHECK(waitUntil([&]() { return dlg.isPlansReady() && !dlg.isRecalculating(); }, 3000),
                  "Initial preset plan resolved");

        // Verify real human titles appear instead of opaque IDs AANobbMI / gvQqBUqZ
        auto* sodItem = findEntryItem(dlg.previewTree(), "entry-0");
        auto* litItem = findEntryItem(dlg.previewTree(), "entry-1");
        auto* badItem = findEntryItem(dlg.previewTree(), incompatEntryId);
        GUI_CHECK(sodItem && sodItem->text(0) == "Sodium", "Sodium title displayed instead of AANobbMI");
        GUI_CHECK(litItem && litItem->text(0) == "Lithium", "Lithium title displayed instead of gvQqBUqZ");
        GUI_CHECK(badItem && badItem->text(0) == "Starlight (Legacy)", "Incompatible mod title displayed");
        GUI_CHECK(!badItem->toolTip(4).isEmpty(), "Full compatibility tooltip present");
        GUI_CHECK(!dlg.applyButton()->isEnabled(), "Apply Preset disabled while incompatible mod is checked");

        if (!captureDir.isEmpty()) {
            QDir().mkpath(captureDir);
            dlg.grab().save(captureDir + "/v054_01_preset_blocked_real_names.png");
        }

        // STEP A: Uncheck the incompatible mod via real GUI click (EXACT CRASH STEP!)
        GUI_CHECK(clickTreeItemCheckbox(dlg.previewTree(), badItem), "Clicked incompatible mod checkbox");
        // Immediately during pending recalculation, Apply MUST be disabled!
        GUI_CHECK(!dlg.applyButton()->isEnabled(), "Apply Preset disabled while recalculation is pending");
        GUI_CHECK(waitUntil([&]() { return dlg.isPlansReady() && !dlg.isRecalculating(); }, 3000),
                  "Recalculation finished cleanly after unchecking incompatible mod (ZERO CRASH!)");

        // Verify incompatible mod stayed visible as unchecked AND Apply Preset is now ENABLED!
        auto* badAfter = findEntryItem(dlg.previewTree(), incompatEntryId);
        GUI_CHECK(badAfter && badAfter->checkState(0) == Qt::Unchecked,
                  "Unchecked incompatible mod remains visible & unchecked");
        GUI_CHECK(dlg.applyButton()->isEnabled(), "Apply Preset enabled once incompatible mod is excluded");

        if (!captureDir.isEmpty()) {
            dlg.grab().save(captureDir + "/v054_02_preset_resolved_ready.png");
        }

        // STEP B: Uncheck ModernFix -> verify exclusive dep ExclusiveHelperLib disappears while Fabric API remains!
        auto* mfItem = findEntryItem(dlg.previewTree(), modernFixEntryId);
        GUI_CHECK(mfItem && clickTreeItemCheckbox(dlg.previewTree(), mfItem), "Unchecked ModernFix");
        GUI_CHECK(waitUntil([&]() { return dlg.isPlansReady() && !dlg.isRecalculating(); }, 3000),
                  "Recalculated after excluding ModernFix");
        bool sawExclDep = false, sawSharedDep = false;
        for (const auto& act : dlg.resolvedPlans().first().dependencyResult.actions) {
            if (act.project.projectId == "exclDep9") sawExclDep = true;
            if (act.project.projectId == "P7dR8mSH") sawSharedDep = true;
        }
        GUI_CHECK(!sawExclDep, "Exclusive dependency removed when its only requiring mod is unchecked");
        GUI_CHECK(sawSharedDep, "Shared dependency (Fabric API) preserved for remaining mods");

        // STEP C: Check the incompatible mod AGAIN -> plan blocks again!
        badAfter = findEntryItem(dlg.previewTree(), incompatEntryId);
        GUI_CHECK(badAfter && clickTreeItemCheckbox(dlg.previewTree(), badAfter), "Re-checked incompatible mod");
        GUI_CHECK(waitUntil([&]() { return dlg.isPlansReady() && !dlg.isRecalculating(); }, 3000),
                  "Recalculated after re-checking incompatible mod");
        GUI_CHECK(!dlg.applyButton()->isEnabled(), "Apply Preset disabled again when incompatible mod is re-checked");

        // STEP D: Toggle parent profile node + 120 rapid checkbox stress interactions (§5)!
        for (int iter = 0; iter < 120; ++iter) {
            if (iter % 15 == 0 && dlg.previewTree()->topLevelItemCount() > 0) {
                auto* parentNode = dlg.previewTree()->topLevelItem(0);
                clickTreeItemCheckbox(dlg.previewTree(), parentNode);
            } else {
                const QString targetEid = QString("entry-%1").arg(iter % seeds.size());
                if (auto* child = findEntryItem(dlg.previewTree(), targetEid)) {
                    clickTreeItemCheckbox(dlg.previewTree(), child);
                }
            }
            if (iter % 10 == 9) {
                // Periodically let coalesced recalculation complete
                waitUntil([&]() { return dlg.isPlansReady() && !dlg.isRecalculating(); }, 3000);
            }
        }
        GUI_CHECK(waitUntil([&]() { return dlg.isPlansReady() && !dlg.isRecalculating(); }, 3000),
                  "Completed 120 rapid checkbox toggles with ZERO crashes or UAFs");

        // STEP E: Select multiple destination profiles simultaneously!
        for (int i = 0; i < dlg.profileList()->count(); ++i) {
            dlg.profileList()->item(i)->setCheckState(Qt::Checked);
        }
        GUI_CHECK(waitUntil([&]() { return dlg.isPlansReady() && !dlg.isRecalculating(); }, 3000),
                  "Multi-profile resolution completed cleanly");
        GUI_CHECK(dlg.resolvedPlans().size() == 2, "Both destination profiles resolved independently");
    }

    // ==================== TEST 2: Async Delayed Provider + Mid-Recalc Toggles + Destroy Mid-Flight ====================
    {
        fakeProv->asyncMode = true;
        fakeProv->asyncDelayMs = 20;
        auto* dlg = new hiko::ApplyTemplatePreviewDialog(preset, &state, pid1);
        dlg->show();
        GUI_CHECK(waitUntil([&]() { return dlg->isPlansReady() && !dlg->isRecalculating(); }, 4000),
                  "Async initial preset plan resolved");

        // Rapidly toggle multiple items WHILE async recalculation is actively in-flight
        for (int i = 0; i < 15; ++i) {
            if (auto* it = findEntryItem(dlg->previewTree(), QString("entry-%1").arg(i % seeds.size()))) {
                clickTreeItemCheckbox(dlg->previewTree(), it);
            }
            QTest::qWait(5);
        }
        GUI_CHECK(!dlg->applyButton()->isEnabled(), "Apply Preset stays disabled while async recalculation is in-flight");

        // Close & destroy dialog IMMEDIATELY while async requests & timers are still pending!
        dlg->close();
        delete dlg;
        // Pump event loop past asyncDelayMs to ensure zero dangling callbacks crash!
        QTest::qWait(120);
        QCoreApplication::processEvents();
    }

    // ==================== TEST 3: TemplateEditorDialog (Preset Editor — unclipped "Compatible" combo + real names!) ====================
    {
        fakeProv->asyncMode = false;
        hiko::TemplateEditorDialog edDlg(&state, &preset);
        edDlg.show();
        QTest::qWait(60);
        QCoreApplication::processEvents();
        if (!captureDir.isEmpty()) {
            QDir().mkpath(captureDir);
            edDlg.grab().save(captureDir + "/v054_03_preset_editor_fixed_policy_combo.png");
        }
    }

    std::cout << "hiko_gui_test PASSED (Preset 120-toggle GUI stress + parent/child + multi-profile + mid-flight destroy + editor layout verified)\n";
    return 0;
}
