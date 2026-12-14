// SPDX-License-Identifier: GPL-3.0-or-later
#include "asyncstore.h"
#include "projectsmodel.h"
#include <QMimeData>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTreeView>
#include <QtTest>

using namespace Archcodex;
namespace {
struct Fixture {
    SessionModel catalog;
    ProjectsModel projects{&catalog};
    BackendProfile local{"local", "Archcodex", "local-unix", "/local.sock"};
    BackendProfile remote{"remote", "Main", "ssh-unix", "/remote.sock"};
    Fixture() {
        remote.sshHost = "ubu";
        for (auto *p : {&local, &remote}) {
            p->identity = {{"codexHome", "/home/test/.codex"}};
            catalog.backendName(p->id, p->name);
            catalog.backendDetails(p->id, p->name + "\nSocket: " + p->socketPath);
            catalog.backendLabel(
                p->id, {p->id == "local" ? "Local" : "ubu", p->id == "local" ? "myCodex" : "Codex",
                        p->id == "local" ? "archcodex-codex" : "Main", "test@" + p->id});
            projects.setProfile(*p);
        }
        projects.load({});
    }
    Session session(const QString &id, const QString &path = "/git/Archcodex",
                    const QString &title = "Title", const QString &backend = "local") {
        Session s{backend, id, path, title};
        s.known = true;
        s.persistenceKnown = true;
        s.rolloutPath = "/history/" + id;
        s.status = {{"type", "idle"}};
        catalog.upsert(s);
        return s;
    }
    QString add(const QString &project, NodeKind kind, const QString &backend = "local",
                const QString &path = "/git/Archcodex", const QString &thread = {}) {
        return projects.addMember(project,
                                  projects.reference(kind, backend, path, thread, "Title"));
    }
};
QModelIndex find(QAbstractItemModel &model, int role, const QVariant &value,
                 const QModelIndex &parent = {}) {
    for (int i = 0; i < model.rowCount(parent); ++i) {
        const auto index = model.index(i, 0, parent);
        if (index.data(role) == value)
            return index;
        const auto nested = find(model, role, value, index);
        if (nested.isValid())
            return nested;
    }
    return {};
}
QStringList childKeys(QAbstractItemModel &model, const QModelIndex &parent = {},
                      int role = KeyRole) {
    QStringList out;
    for (int i = 0; i < model.rowCount(parent); ++i)
        out << model.index(i, 0, parent).data(role).toString();
    return out;
}
void events() {
    QCoreApplication::processEvents();
}
} // namespace
class ProjectsTests : public QObject {
    Q_OBJECT
  private slots:
    void collapsedAncestorsPropagateMixedStatus_data() {
        QTest::addColumn<int>("kind");
        QTest::newRow("direct-sessions") << int(NodeKind::Session);
        QTest::newRow("linked-directory") << int(NodeKind::Folder);
        QTest::newRow("linked-configuration") << int(NodeKind::Server);
    }
    void collapsedAncestorsPropagateMixedStatus() {
        QFETCH(int, kind);
        Fixture f;
        auto idle = f.session("idle", "/work/one", "Waiting");
        auto work = f.session("work", "/work/two", "Working");
        work.status = {{"type", "active"}, {"activeFlags", QJsonArray{}}};
        f.catalog.upsert(work);
        const auto project = f.projects.createProject("Archcodex");
        const auto direct = f.add(project, NodeKind::Session, "local", work.cwd, work.id);
        QString occurrence = "member:" + direct;
        if (NodeKind(kind) == NodeKind::Session) {
            f.add(project, NodeKind::Session, "local", idle.cwd, idle.id);
        } else {
            const auto scope = f.add(project, NodeKind(kind), "local", "/work");
            occurrence = "member:" + scope + ":session:" + work.id;
        }
        f.projects.setActive(true);
        QTreeView tree;
        tree.setModel(&f.projects);
        const QPersistentModelIndex root(f.projects.nodeIndex("project:" + project));
        const auto order = childKeys(f.projects, root);
        const auto pixel = [](const QModelIndex &index, int x = 8, int y = 8) {
            return qvariant_cast<QIcon>(index.data(Qt::DecorationRole))
                .pixmap(16, 16, QIcon::Normal, QIcon::Off)
                .toImage()
                .pixelColor(x, y);
        };
        tree.expand(root);
        QCOMPARE(pixel(root), QColor("#3986cc"));
        QCOMPARE(root.data(CountRole).toInt(), 2); // Linked overlap is counted once.
        QCOMPARE(root.data(RunningCountRole).toInt(), 1);
        QCOMPARE(root.data(WaitingCountRole).toInt(), 1);
        tree.collapse(root);
        QVERIFY(!tree.isExpanded(root));
        QCOMPARE(pixel(root), QColor("#3986cc"));
        QSignalSpy topology(&f.projects, &ProjectsModel::topologyChanged);
        work.clientIssue = "Client failed";
        f.catalog.upsert(work);
        QTRY_COMPARE(pixel(root), QColor("#c64b4b"));
        for (auto parent = f.projects.nodeIndex(occurrence).parent(); parent.isValid();
             parent = parent.parent())
            QCOMPARE(pixel(parent), QColor("#c64b4b"));
        // Blocking requests retain their independent marker even alongside an error.
        idle.status = {{"type", "active"}, {"activeFlags", QJsonArray{"waitingOnUserInput"}}};
        f.catalog.upsert(idle);
        QTRY_COMPARE(root.data(NeedsAttentionCountRole).toInt(), 1);
        QCOMPARE(pixel(root), QColor("#c64b4b"));
        QCOMPARE(pixel(root, 12, 3), QColor("#f0b232"));
        work.clientIssue.clear();
        work.unread = true;
        f.catalog.upsert(work);
        QTRY_COMPARE(pixel(root), QColor("#3986cc"));
        QCOMPARE(root.data(UnreadCountRole).toInt(), 1);
        QCOMPARE(root.data(NeedsAttentionCountRole).toInt(), 2);
        QCOMPARE(pixel(root, 12, 3), QColor("#f0b232"));
        work.unread = false;
        work.status = idle.status = {{"type", "idle"}};
        f.catalog.upsertMany({work, idle});
        QTRY_COMPARE(pixel(root), QColor("#27ae60"));
        QCOMPARE(root.data(NeedsAttentionCountRole).toInt(), 0);
        work.known = idle.known = false;
        f.catalog.upsertMany({work, idle});
        QTRY_COMPARE(root.data(AttentionRole).toInt(), 0);
        QCOMPARE(pixel(root).alpha(), 0);
        QCOMPARE(childKeys(f.projects, root), order);
        QCOMPARE(topology.count(), 0);
        QVERIFY(!tree.isExpanded(root));
    }
    void directLeavesAndLinkedSubtreesUseCanonicalMembership() {
        Fixture f;
        f.session("creating", "/git/Archcodex", "Creating issues");
        f.session("review", "/git/Archcodex", "Review agent");
        f.session("nested", "/git/Archcodex/sub", "Nested");
        f.session("outside", "/git/Archcodex-other", "Outside");
        f.session("remote", "/git/Infrasecture-monitor", "Analyze infrastructure projects",
                  "remote");
        // Adding a directory from a filtered tab still links its entire eligible scope.
        f.catalog.setView(SessionView::Running);
        QCOMPARE(f.catalog.visibleSessionCount(), 0);
        const auto daily = f.projects.createProject("Daily work");
        const auto work = f.projects.createProject("Archcodex work");
        const auto envs = f.projects.createProject("Environments");
        f.add(daily, NodeKind::Session, "local", "/git/Archcodex", "creating");
        f.add(daily, NodeKind::Session, "local", "/git/Archcodex", "review");
        f.add(daily, NodeKind::Session, "remote", "/git/Infrasecture-monitor", "remote");
        const auto directory = f.add(work, NodeKind::Folder);
        const auto configuration = f.add(envs, NodeKind::Server, "remote", {});
        f.projects.setActive(true);
        QCOMPARE(f.projects.rowCount(), 3);
        const auto root = f.projects.index(0, 0);
        QCOMPARE(childKeys(f.projects, root, Qt::DisplayRole),
                 (QStringList{"Local · archcodex-codex — Creating issues",
                              "Local · archcodex-codex — Review agent",
                              "ubu · Main — Analyze infrastructure projects"}));
        for (int i = 0; i < 3; ++i) {
            const auto leaf = f.projects.index(i, 0, root);
            QCOMPARE(f.projects.rowCount(leaf), 0);
            QCOMPARE(leaf.data(KindRole).toInt(), int(NodeKind::Session));
        }
        const auto dir = f.projects.nodeIndex("member:" + directory);
        QCOMPARE(dir.data().toString(), "Local · archcodex-codex — Archcodex");
        QCOMPARE(dir.data(CountRole).toInt(), 3);
        QVERIFY(find(f.projects, ThreadRole, "nested", dir).isValid());
        QVERIFY(!find(f.projects, ThreadRole, "outside", dir).isValid());
        const auto config = f.projects.nodeIndex("member:" + configuration);
        QCOMPARE(config.data().toString(), "ubu · Main");
        QCOMPARE(f.projects.index(0, 0, config).data().toString(), "Infrasecture-monitor");
        f.catalog.setShowBackendType(true);
        QTRY_COMPARE(f.projects.nodeIndex("member:" + directory).data().toString(),
                     "Local · myCodex · archcodex-codex — Archcodex");
        QCOMPARE(f.projects.nodeIndex("member:" + configuration).data().toString(),
                 "ubu · Codex · Main");
        QVERIFY(dir.data(Qt::ToolTipRole).toString().contains("test@local"));
        QCOMPARE(f.catalog.currentView(), SessionView::Running);
    }
    void overlapsShareStateAndCountsButKeepTheirOccurrences() {
        Fixture f;
        auto s = f.session("thread");
        auto second = f.session("second");
        const auto p = f.projects.createProject("One");
        const auto other = f.projects.createProject("Two");
        auto ref = f.projects.reference(NodeKind::Session, "local", s.cwd, s.id);
        const auto member = f.projects.addMember(p, ref);
        QCOMPARE(f.projects.addMember(p, ref), member);
        const auto sibling = f.projects.addMember(other, ref);
        QVERIFY(member != sibling);
        f.add(p, NodeKind::Folder);
        f.projects.setActive(true);
        QPersistentModelIndex leaf(f.projects.nodeIndex("member:" + member));
        const auto order = childKeys(f.projects, f.projects.index(0, 0));
        QSignalSpy topology(&f.projects, &ProjectsModel::topologyChanged);
        s.unread = true;
        f.catalog.upsert(s);
        QTRY_COMPARE(leaf.data(UnreadRole).toBool(), true);
        QCOMPARE(topology.count(), 0);
        QCOMPARE(f.projects.index(0, 0).data(CountRole).toInt(), 2);
        QCOMPARE(f.projects.index(0, 0).data(UnreadCountRole).toInt(), 1);
        QCOMPARE(f.projects.index(1, 0).data(UnreadCountRole).toInt(), 1);
        QCOMPARE(f.projects.visibleSessionCount(), 2);
        QCOMPARE(childKeys(f.projects, f.projects.index(0, 0)), order);
        QCOMPARE(f.projects.nodeIndex("member:" + sibling).data(SessionKeyRole),
                 leaf.data(SessionKeyRole));
        QCOMPARE(f.projects.sessionIndex(sessionKey("local", s.id), "member:" + sibling),
                 f.projects.nodeIndex("member:" + sibling));
        f.projects.removeMember(member);
        QCOMPARE(f.catalog.sessionRecords().size(), 2);
        QVERIFY(f.projects.sessionIndex(sessionKey("local", s.id)).isValid());
        f.projects.removeProject(p);
        QCOMPARE(f.catalog.sessionRecords().size(), 2);
        QCOMPARE(f.projects.rowCount(), 1);
    }
    void manualOrderSurvivesEveryLevelAndNewArrivals() {
        Fixture f;
        auto a = f.session("a", "/work/one", "A");
        auto b = f.session("b", "/work/one", "B");
        auto c = f.session("c", "/work/two", "C");
        const auto p = f.projects.createProject("First");
        const auto q = f.projects.createProject("Second");
        const auto scope = f.add(p, NodeKind::Server, "local", {});
        const auto direct = f.add(p, NodeKind::Session, "local", c.cwd, c.id);
        const auto independent = f.add(q, NodeKind::Server, "local", {});
        f.projects.setActive(true);
        QVERIFY(f.projects.move("project:" + q, -1));
        QVERIFY(f.projects.move("member:" + direct, -1));
        auto first = f.projects.nodeIndex("project:" + p);
        QCOMPARE(childKeys(f.projects, first).first(), "member:" + direct);
        const auto scopeKey = "member:" + scope;
        const auto aKey = scopeKey + ":session:a", bKey = scopeKey + ":session:b";
        QVERIFY(f.projects.move(bKey, -1));
        const auto oneKey = scopeKey + ":dir:/work/one", twoKey = scopeKey + ":dir:/work/two";
        QVERIFY(f.projects.move(twoKey, -1));
        QCOMPARE(childKeys(f.projects, f.projects.nodeIndex(oneKey)), (QStringList{bKey, aKey}));
        const auto otherOne = f.projects.nodeIndex("member:" + independent + ":dir:/work/one");
        QCOMPARE(childKeys(f.projects, otherOne, ThreadRole), (QStringList{"a", "b"}));
        a.title = "Renamed to Z";
        a.opened = 9999;
        a.unread = true;
        f.catalog.upsert(a);
        QTRY_VERIFY(f.projects.nodeIndex(aKey).data().toString().contains("Renamed to Z"));
        f.projects.renameProject(p, "Renamed");
        QCOMPARE(childKeys(f.projects).first(), "project:" + q);
        QCOMPARE(childKeys(f.projects, f.projects.nodeIndex(oneKey)), (QStringList{bKey, aKey}));
        f.session("0-new", "/work/one", "First alphabetically");
        QTRY_COMPARE(childKeys(f.projects, f.projects.nodeIndex(oneKey)),
                     (QStringList{bKey, aKey, scopeKey + ":session:0-new"}));
        const auto before = f.projects.snapshot().childOrders;
        f.projects.setQuery("Renamed to Z");
        QCOMPARE(f.projects.visibleSessionCount(), 1);
        f.projects.setQuery({});
        QCOMPARE(f.projects.snapshot().childOrders, before);
        b.rolloutPath.clear();
        b.historyMode.clear();
        f.catalog.upsert(b);
        QTRY_VERIFY(!f.projects.nodeIndex(bKey).isValid());
        b.rolloutPath = "/history/b";
        f.catalog.upsert(b);
        QTRY_COMPARE(childKeys(f.projects, f.projects.nodeIndex(oneKey)),
                     (QStringList{bKey, aKey, scopeKey + ":session:0-new"}));
        ProjectsModel restarted(&f.catalog);
        restarted.setProfile(f.local);
        restarted.setProfile(f.remote);
        restarted.load(UserProjects::fromJson(f.projects.snapshot().json()));
        restarted.setActive(true);
        QCOMPARE(childKeys(restarted), childKeys(f.projects));
        QCOMPARE(childKeys(restarted, restarted.nodeIndex(oneKey)),
                 childKeys(f.projects, f.projects.nodeIndex(oneKey)));
        QCOMPARE(childKeys(restarted, restarted.nodeIndex(twoKey).parent()),
                 childKeys(f.projects, f.projects.nodeIndex(twoKey).parent()));
    }
    void sourceChangesStayUnresolvedUntilExplicitRepair() {
        Fixture f;
        f.session("thread", "/git/Archcodex", "Recognizable name");
        const auto p = f.projects.createProject("Saved");
        const auto direct = f.add(p, NodeKind::Session, "local", "/git/Archcodex", "thread");
        const auto scope = f.add(p, NodeKind::Server);
        f.projects.setActive(true);
        auto changed = f.local;
        changed.socketPath = "/replacement.sock";
        f.projects.setProfile(changed);
        QTRY_VERIFY(!f.projects.nodeIndex("member:" + direct).data(SourceValidRole).toBool());
        QVERIFY(f.projects.nodeIndex("member:" + direct)
                    .data()
                    .toString()
                    .contains("Recognizable name"));
        QVERIFY(
            f.projects.nodeIndex("member:" + scope).data().toString().contains("Source changed"));
        QCOMPARE(f.projects.rowCount(f.projects.nodeIndex("member:" + scope)), 0);
        f.catalog.removeBackend("local");
        f.projects.removeProfile("local");
        QTRY_VERIFY(f.projects.nodeIndex("member:" + scope)
                        .data()
                        .toString()
                        .contains("Source unavailable"));
        QCOMPARE(f.projects.snapshot().projects[0].members.size(), 2);
        f.catalog.backendLabel("local", {"Local", "myCodex", "archcodex-codex", "test@local"});
        f.projects.setProfile(changed);
        f.session("thread", "/git/Archcodex", "Replacement session");
        events();
        QVERIFY(!f.projects.sourceMatches(direct));
        f.projects.replaceMember(
            direct, f.projects.reference(NodeKind::Session, "local", "/git/Archcodex", "thread"));
        QVERIFY(f.projects.sourceMatches(direct));
        QCOMPARE(f.projects.nodeIndex("member:" + direct).data(SourceValidRole).toBool(), true);
        QVERIFY(f.projects.nodeIndex("member:" + direct)
                    .data()
                    .toString()
                    .contains("Replacement session"));
        QVERIFY(!f.projects.sourceMatches(scope));
    }
    void mimeMovesOnlySiblingsAndRejectsOtherModels() {
        Fixture f;
        f.session("a");
        f.session("b");
        const auto p = f.projects.createProject("Project");
        const auto scope = f.add(p, NodeKind::Server);
        const auto q = f.projects.createProject("Other");
        f.projects.setActive(true);
        const auto b = f.projects.nodeIndex("member:" + scope + ":session:b");
        const auto a = f.projects.nodeIndex("member:" + scope + ":session:a");
        std::unique_ptr<QMimeData> data(f.projects.mimeData({b}));
        QVERIFY(!f.projects.canDropMimeData(data.get(), Qt::MoveAction, 0, 0,
                                            f.projects.nodeIndex("project:" + q)));
        QVERIFY(!f.projects.canDropMimeData(data.get(), Qt::CopyAction, 0, 0, a.parent()));
        QVERIFY(f.projects.dropMimeData(data.get(), Qt::MoveAction, 0, 0, a.parent()));
        QCOMPARE(childKeys(f.projects,
                           f.projects.nodeIndex("member:" + scope + ":session:a").parent(),
                           ThreadRole),
                 (QStringList{"b", "a"}));
        QCOMPARE(f.projects.visibleSessionCount(), 2);
        ProjectsModel other(&f.catalog);
        other.load(f.projects.snapshot());
        other.setActive(true);
        QVERIFY(!other.canDropMimeData(data.get(), Qt::MoveAction, 0, 0, {}));
        f.projects.setWritable(false);
        QVERIFY(!f.projects.canMove("project:" + q, -1));
    }
    void unknownDirectoriesAndInactiveUpdatesRespectManualOrder() {
        Fixture f;
        auto a = f.session("a", {}, "Unknown one");
        f.session("b", {}, "Unknown two");
        const auto p = f.projects.createProject("Scope");
        const auto scope = f.add(p, NodeKind::Server, "local", {});
        QSignalSpy topology(&f.projects, &ProjectsModel::topologyChanged);
        events();
        QCOMPARE(topology.count(), 0); // Hidden Projects does no display work.
        f.projects.setActive(true);
        const auto root = "member:" + scope;
        QVERIFY(f.projects.move(root + ":session:b", -1));
        QCOMPARE(childKeys(f.projects, f.projects.nodeIndex(root), ThreadRole),
                 (QStringList{"b", "a"}));
        f.projects.setQuery("Unknown one");
        QCOMPARE(f.projects.visibleSessionCount(), 1);
        f.projects.setQuery({});
        QCOMPARE(childKeys(f.projects, f.projects.nodeIndex(root), ThreadRole),
                 (QStringList{"b", "a"}));
        f.projects.setActive(false);
        const auto count = topology.count();
        a.unread = true;
        f.catalog.upsert(a);
        events();
        QCOMPARE(topology.count(), count);
        f.projects.setActive(true);
        QVERIFY(f.projects.nodeIndex(root + ":session:a").data(UnreadRole).toBool());
        QCOMPARE(topology.count(), count);
    }
    void containerReferencesIgnoreRelayChangesButNotOtherInstances() {
        Fixture f;
        auto container = f.local;
        container.kind = "mycodex";
        container.containerId = QString(64, 'a');
        container.environmentId = "shared-home";
        container.discoveryHost = "local-mycodex";
        container.runtimeUser = "test";
        container.runtimeHome = "/home/test";
        f.projects.setProfile(container);
        f.catalog.setContainerWorkdir(container.id, "/git/Archcodex");
        f.session("shared", "/git/Archcodex");
        f.session("outside", "/git/Other");
        const auto p = f.projects.createProject("Container");
        const auto member = f.add(p, NodeKind::Server);
        f.projects.setActive(true);
        QCOMPARE(f.projects.visibleSessionCount(), 1);
        container.containerEpoch = "ordinary-restart";
        container.relaySocket = "/temporary-relay.sock";
        container.identity["pid"] = 234;
        f.projects.setProfile(container);
        events();
        QVERIFY(f.projects.sourceMatches(member));
        f.catalog.setMyCodexWorkdirOnly(false);
        QTRY_COMPARE(f.projects.visibleSessionCount(), 2);
        container.containerId = QString(64, 'b');
        f.projects.setProfile(container);
        QTRY_COMPARE(f.projects.visibleSessionCount(), 0);
        QVERIFY(!f.projects.sourceMatches(member));
        QCOMPARE(f.projects.snapshot().projects.first().members.size(), 1);
    }
    void changedDirectoriesAndDuplicateTitlesRetainIdentity() {
        Fixture f;
        auto a = f.session("a", "/work/one", "Same");
        auto b = f.session("b", "/work/two", "Same");
        const auto p = f.projects.createProject("Project");
        const auto ma = f.add(p, NodeKind::Session, "local", a.cwd, a.id);
        const auto mb = f.add(p, NodeKind::Session, "local", b.cwd, b.id);
        const auto scope = f.add(p, NodeKind::Server);
        f.projects.setActive(true);
        QVERIFY(f.projects.nodeIndex("member:" + ma).data().toString().contains("[a]"));
        QVERIFY(f.projects.nodeIndex("member:" + mb).data().toString().contains("[b]"));
        a.cwd = "/work/two";
        f.catalog.upsert(a);
        QTRY_COMPARE(
            f.projects.nodeIndex("member:" + scope + ":session:a").data(PathRole).toString(),
            "/work/two");
        QCOMPARE(f.projects.nodeIndex("member:" + scope + ":session:a").parent(),
                 f.projects.nodeIndex("member:" + scope + ":session:b").parent());
        QCOMPARE(f.projects.index(0, 0).data(CountRole).toInt(), 2);
        f.projects.removeMember(mb);
        QVERIFY(!f.projects.nodeIndex("member:" + ma).data().toString().contains("[a]"));
    }
    void organizationSurvivesCacheRetirementAndOlderWrites() {
        Fixture f;
        f.session("thread");
        const auto p = f.projects.createProject("Durable");
        f.add(p, NodeKind::Session, "local", "/git/Archcodex", "thread");
        f.add(p, NodeKind::Folder);
        f.projects.setActive(true);
        const auto snapshot = f.projects.snapshot();
        QTemporaryDir directory;
        const auto path = directory.filePath("metadata.sqlite");
        {
            Store store(path);
            store.save(f.local);
            store.save(snapshot);
            store.removeBackend(f.local.id);
            QCOMPARE(store.userProjects().json(), snapshot.json());
            auto older = snapshot;
            --older.revision;
            older.projects.clear();
            older.childOrders.clear();
            store.save(older);
            QCOMPARE(store.userProjects().json(), snapshot.json());
        }
        Store reopened(path);
        QCOMPARE(reopened.userProjects().json(), snapshot.json());
        QVERIFY(reopened.backends().isEmpty());
        auto invalid = snapshot;
        invalid.projects << invalid.projects.first();
        QVERIFY_EXCEPTION_THROWN(reopened.save(invalid), std::runtime_error);
        auto future = snapshot.json();
        future["schema"] = 2;
        QVERIFY_EXCEPTION_THROWN(UserProjects::fromJson(future), std::runtime_error);
    }
    void unreadableOrganizationIsPreservedWithoutBlockingSessions() {
        QTemporaryDir directory;
        const auto path = directory.filePath("metadata.sqlite");
        {
            Store store(path);
            store.save(BackendProfile{"local", "Local"});
        }
        const QString connection = "corrupt-projects-fixture";
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("INSERT INTO user_projects VALUES(1,1,'{broken')"));
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
        {
            Store store(path);
            QVERIFY_EXCEPTION_THROWN(store.userProjects(), std::runtime_error);
            QVERIFY_EXCEPTION_THROWN(store.save(UserProjects{}), std::runtime_error);
            QCOMPARE(store.backends().size(), 1);
        }
        {
            AsyncStore store(path);
            QSignalSpy loaded(&store, &AsyncStore::loaded), failure(&store, &AsyncStore::failed);
            QTRY_COMPARE(loaded.count(), 1);
            const auto snapshot = qvariant_cast<StoreSnapshot>(loaded[0][0]);
            QCOMPARE(snapshot.profiles.size(), 1);
            QVERIFY(!snapshot.projectsError.isEmpty());
            QCOMPARE(failure.count(), 0);
        }
        QVERIFY(Worker::finishPending());
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(path);
        QVERIFY(db.open());
        {
            QSqlQuery q(db);
            QVERIFY(q.exec("SELECT data FROM user_projects"));
            QVERIFY(q.next());
            QCOMPARE(q.value(0).toString(), "{broken");
        }
        db.close();
        db = {};
        QSqlDatabase::removeDatabase(connection);
    }
};
QTEST_MAIN(ProjectsTests)
#include "test_projects.moc"
