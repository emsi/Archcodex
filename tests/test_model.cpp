// SPDX-License-Identifier: GPL-3.0-or-later
#include "sessionmodel.h"
#include <QAbstractItemModelTester>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest>
#include <tuple>
using namespace Archcodex;
class ModelTests : public QObject {
    Q_OBJECT
  private slots:
    void parentStatusPrioritySurvivesIncrementalChanges_data() {
        QTest::addColumn<bool>("waitingFirst");
        QTest::newRow("waiting-then-running") << true;
        QTest::newRow("running-then-waiting") << false;
    }
    void parentStatusPrioritySurvivesIncrementalChanges() {
        QFETCH(bool, waitingFirst);
        SessionModel model;
        model.backendGroup("b", "local", "Local");
        auto running = Session::fromThread("b", {{"id", "running"},
                                                 {"cwd", "/work/project"},
                                                 {"path", "/saved/run"},
                                                 {"status", QJsonObject{{"type", "active"}}}});
        auto waiting = running;
        waiting.id = "waiting";
        waiting.status = {{"type", "idle"}};
        model.upsert(waitingFirst ? waiting : running);
        model.upsert(waitingFirst ? running : waiting);
        const auto checkAncestors = [&](int expected, const QColor &color) {
            for (auto parent = model.sessionIndex(sessionKey("b", "running")).parent();
                 parent.isValid(); parent = parent.parent()) {
                QCOMPARE(parent.data(AttentionRole).toInt(), expected);
                QCOMPARE(qvariant_cast<QIcon>(parent.data(Qt::DecorationRole))
                             .pixmap(16, 16)
                             .toImage()
                             .pixelColor(8, 8),
                         color);
            }
        };
        checkAncestors(running.attention(), QColor("#3986cc"));
        auto error = running;
        error.id = "error";
        error.status = {{"type", "systemError"}};
        model.upsert(error); // Incremental addition into an existing directory.
        checkAncestors(error.attention(), QColor("#c64b4b"));
        error.status = {{"type", "idle"}};
        model.upsert(error); // Full ancestor recomputation after a status change.
        checkAncestors(running.attention(), QColor("#3986cc"));
        model.remove("b", "running");
        const auto folder = model.sessionIndex(sessionKey("b", "waiting")).parent();
        QCOMPARE(folder.data(AttentionRole).toInt(), waiting.attention());
        QCOMPARE(qvariant_cast<QIcon>(folder.data(Qt::DecorationRole))
                     .pixmap(16, 16)
                     .toImage()
                     .pixelColor(8, 8),
                 QColor("#27ae60"));
    }
    void flatRowsSortAcrossSourcesAndKeepIdentity() {
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        QAbstractItemModelTester tester(&filter,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.backendLabel("local", {"Local", "myCodex", "archcodex-codex", "emsi@desktop"});
        model.backendLabel("watson", {"watson", "myCodex", "kotlintest-codex (2)", "emsi@watson"});
        model.backendLabel("ubu", {"ubu", "Codex", "Main", "emsi@ubu"});
        model.backendDetails("watson", "Socket: /tmp/codex.sock");
        QList<Session> sessions;
        for (const auto &[backend, id, title, recency] :
             {std::tuple{"local", "local-first", "Creating issues", 100},
              std::tuple{"local", "local-next", "Review agent", 50},
              std::tuple{"watson", "remote", "kredentials sweep", 90},
              std::tuple{"ubu", "ubu-first", "Analyze macOS VM setup sessions", 80},
              std::tuple{"ubu", "ubu-next", "Analyze infrastructure projects", 60}}) {
            auto s = Session::fromThread(
                backend,
                {{"id", id}, {"name", title}, {"cwd", "/work/project"}, {"path", "/saved"}});
            s.recency = recency;
            sessions << s;
        }
        sessions[1].opened = 85; // Visits, not just remote activity, determine order.
        sessions[2].unread = true;
        model.upsertMany(sessions);
        filter.setView(SessionView::All, {}, true);
        QCOMPARE(filter.rowCount(), 5);
        const auto keys = [&] {
            QStringList result;
            for (int i = 0; i < filter.rowCount(); ++i) {
                const auto row = filter.index(i, 0);
                if (row.parent().isValid() || filter.rowCount(row))
                    return QStringList{"Unexpected hierarchy"};
                result << row.data(KeyRole).toString();
            }
            return result;
        };
        const QStringList order{sessionKey("local", "local-first"), sessionKey("watson", "remote"),
                                sessionKey("local", "local-next"), sessionKey("ubu", "ubu-first"),
                                sessionKey("ubu", "ubu-next")};
        QCOMPARE(keys(), order);
        QCOMPARE(filter.index(0, 0).data().toString(), "Local · archcodex-codex — Creating issues");
        QCOMPARE(filter.index(1, 0).data().toString(),
                 "watson · kotlintest-codex (2) — kredentials sweep");
        QVERIFY(filter.index(1, 0)
                    .data(Qt::AccessibleDescriptionRole)
                    .toString()
                    .contains("emsi@watson"));
        QVERIFY(filter.index(1, 0).data(Qt::ToolTipRole).toString().contains("/tmp/codex.sock"));
        QVERIFY(filter.index(1, 0).data(Qt::FontRole).value<QFont>().bold());
        const QPersistentModelIndex retained(model.sessionIndex(order[1]));
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        model.setShowBackendType(true);
        QCOMPARE(keys(), order);
        QCOMPARE(filter.index(1, 0).data().toString(),
                 "watson · myCodex · kotlintest-codex (2) — kredentials sweep");
        QCOMPARE(filter.index(3, 0).data().toString(),
                 "ubu · Codex · Main — Analyze macOS VM setup sessions");
        model.backendLabel("watson", {"renamed", "myCodex", "Other", "emsi@watson"});
        QVERIFY(retained.isValid());
        QCOMPARE(keys(), order);
        QCOMPARE(resets.size(), 0);
        sessions[2].recency = 100;
        model.upsert(sessions[2]);
        QCOMPARE(keys().first(), sessionKey("watson", "remote")); // Descending stable identity tie.
        filter.setView(SessionView::All);
        QVERIFY(model.sessionIndex(order[1]).parent().isValid());
    }
    void flatVisibilityMatchesTree_data() {
        QTest::addColumn<int>("view");
        for (int i = 0; i <= int(SessionView::Opened); ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void flatVisibilityMatchesTree() {
        QFETCH(int, view);
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        model.setContainerWorkdir("container", "/work");
        QList<Session> all;
        for (int i = 0; i < 10; ++i) {
            auto s =
                Session::fromThread(i % 2 ? "container" : "host",
                                    {{"id", QString::number(i)},
                                     {"name", "Title"},
                                     {"cwd", i < 6 ? "/work/subdir" : "/outside"},
                                     {"path", "/saved"},
                                     {"status", QJsonObject{{"type", i < 4 ? "active" : "idle"},
                                                            {"activeFlags", QJsonArray{}}}}});
            s.unread = i == 2;
            s.terminalOpen = i >= 6;
            s.unavailable = i == 4 || i == 8;
            s.known = i != 9;
            all << s;
        }
        model.upsertMany(all);
        const auto collect = [&] {
            QSet<QString> result;
            for (const auto &s : all)
                if (model.sessionIndex(sessionKey(s.backendId, s.id)).isValid())
                    result.insert(sessionKey(s.backendId, s.id));
            return result;
        };
        for (const auto &query :
             {SessionQuery{}, SessionQuery{"Title", true, {"container"}, "/work"}}) {
            filter.setView(SessionView(view), query);
            const auto expected = collect();
            filter.setView(SessionView(view), query, true);
            QCOMPARE(collect(), expected);
            QCOMPARE(filter.rowCount(), expected.size());
            QCOMPARE(model.visibleSessionCount(), expected.size());
        }
    }
    void flatDuplicatesAndLiveUpdatesStayIncremental() {
        SessionModel model;
        model.setView(SessionView::All, {}, true);
        QAbstractItemModelTester tester(&model,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto a = Session::fromThread("b", {{"id", "first-12345678"},
                                           {"name", "Same title"},
                                           {"cwd", "/work"},
                                           {"path", "/saved"}});
        auto b = a;
        b.id = "second-12345678";
        model.upsertMany({a, b});
        const auto first = sessionKey(a.backendId, a.id), second = sessionKey(b.backendId, b.id);
        QVERIFY(model.sessionIndex(first).data() != model.sessionIndex(second).data());
        QVERIFY(model.sessionIndex(first).data().toString().contains(a.id));
        QPersistentModelIndex retained(model.sessionIndex(second));
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);
        a.cwd = "/changed";
        a.unread = true;
        model.upsert(a);
        QVERIFY(model.sessionIndex(first).data().toString().contains("/changed"));
        QVERIFY(retained.isValid());
        QVERIFY(reset.isEmpty() && inserted.isEmpty() && removed.isEmpty());
        a.title = "Renamed";
        model.upsert(a);
        QCOMPARE(retained.data().toString(), "b — Same title");
        model.remove("b", a.id);
        QVERIFY(retained.isValid());
        QCOMPARE(model.rowCount(), 1);
        model.removeBackend("b");
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(!retained.isValid());
    }
    void unreadAndUnresolvedAreIndependentOfExecutionState_data() {
        QTest::addColumn<bool>("flat");
        QTest::newRow("tree") << false;
        QTest::newRow("flat") << true;
    }
    void unreadAndUnresolvedAreIndependentOfExecutionState() {
        QFETCH(bool, flat);
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        QAbstractItemModelTester tester(&filter,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.backendGroup("b", "host", "Host");
        auto s = Session::fromThread("b", {{"id", "thread"},
                                           {"name", "Title"},
                                           {"cwd", "/work/project"},
                                           {"path", "/saved/thread"},
                                           {"status", QJsonObject{{"type", "idle"}}}});
        const auto key = sessionKey(s.backendId, s.id);
        model.upsert(s);
        filter.setView(SessionView::Unread, {}, flat);
        QCOMPARE(filter.rowCount(), 0); // A snapshot of an idle prompt is not new work.
        s.unread = true;
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1);
        const auto icon = model.sessionIndex(key).data(Qt::DecorationRole).value<QIcon>();
        QVERIFY(!icon.isNull());
        for (auto i = model.sessionIndex(key); i.isValid(); i = i.parent()) {
            QCOMPARE(i.data(UnreadCountRole).toInt(), 1);
            QCOMPARE(i.data(NeedsAttentionCountRole).toInt(), 1);
            QVERIFY(i.data(Qt::FontRole).value<QFont>().bold());
        }
        s.known = false;
        s.status = {{"type", "active"}, {"activeFlags", QJsonArray{}}};
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1); // Neither disconnect nor a new turn acknowledges it.
        s.status["activeFlags"] = QJsonArray{"waitingOnApproval"};
        s.known = true;
        s.unread = false;
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1); // Reading cannot answer an approval.
        QVERIFY(!model.sessionIndex(key).data(Qt::FontRole).value<QFont>().bold());
        QCOMPARE(model.sessionIndex(key).data(NeedsAttentionCountRole).toInt(), 1);
        s.known = false;
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1); // Last-known request stays visible, with an unknown dot.
        model.setReviewedSession(key);
        s.status = {{"type", "idle"}};
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1);
        QCOMPARE(model.sessionIndex(key).data(NeedsAttentionCountRole).toInt(), 0);
        QVERIFY(model.sessionIndex(key).data().toString().endsWith(" · Read"));
        model.setReviewedSession({});
        QCOMPARE(filter.rowCount(), 0);
        model.setContainerWorkdir("b", "/different");
        s.unread = true;
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 0);
        model.setMyCodexWorkdirOnly(false);
        QCOMPARE(filter.rowCount(), 1);
    }
    void hostsFollowVisibleSessionRecency_data() {
        QTest::addColumn<int>("view");
        for (int view = 0; view <= int(SessionView::Opened); ++view)
            QTest::newRow(qPrintable(QString::number(view))) << view;
    }
    void hostsFollowVisibleSessionRecency() {
        QFETCH(int, view);
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        QAbstractItemModelTester tester(&filter,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.backendGroup("local", "local-host", "Local");
        model.backendGroup("alpha", "ssh-alpha", "Alpha");
        model.backendGroup("remote", "ssh-zeta", "Zeta");
        model.backendGroup("sibling", "ssh-zeta", "Zeta");
        auto make = [&](const QString &backend, const QString &id, qint64 time) {
            auto s = Session::fromThread(
                backend,
                {{"id", id},
                 {"cwd", "/work/" + id},
                 {"name", "Unchanged title"},
                 {"path", "/saved/" + id},
                 {"updatedAt", time},
                 {"status",
                  QJsonObject{{"type", view == int(SessionView::Running) ? "active" : "idle"}}}});
            s.terminalOpen = true;
            s.unread = view == int(SessionView::Unread);
            return s;
        };
        auto selected = make("remote", "selected", 100);
        auto local = make("local", "local", 400);
        model.upsertMany({local, make("alpha", "alpha", 300), make("sibling", "sibling", 200),
                          selected, make("remote", "other-project", 150)});
        filter.setView(SessionView(view));
        auto topHost = [&] { return filter.index(0, 0).data(KeyRole).toString(); };
        QCOMPARE(topHost(), "group:local-host");
        const auto key = sessionKey(selected.backendId, selected.id);
        const QPersistentModelIndex persistent(filter.mapFromSource(model.sessionIndex(key)));
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QSignalSpy topology(&model, &SessionModel::topologyChanged);
        selected.opened = 1000;
        model.upsert(selected);
        QCOMPARE(topHost(), "group:ssh-zeta");
        auto index = filter.mapFromSource(model.sessionIndex(key));
        QCOMPARE(persistent, index);
        for (auto parent = index.parent(); parent.isValid(); parent = parent.parent()) {
            QCOMPARE(parent.row(), 0);
            QCOMPARE(parent.data(RecencyRole).toLongLong(), 1000);
        }
        QCOMPARE(reset.size(), 0);
        QCOMPARE(topology.size(), 0); // A visit sorts existing rows, without rebuilding them.
        model.upsert(selected);       // Duplicate metadata does not alter the result.
        QCOMPARE(topHost(), "group:ssh-zeta");
        local.recency = 1100; // Existing background-activity semantics apply to hosts too.
        model.upsert(local);
        QCOMPARE(topHost(), "group:local-host");
        QCOMPARE(persistent.data(KeyRole).toString(), key);

        // Removing the newest visible descendant must lower its ancestors again.
        model.remove(local.backendId, local.id);
        QCOMPARE(topHost(), "group:ssh-zeta");
        model.remove(selected.backendId, selected.id);
        QCOMPARE(topHost(), "group:ssh-alpha");

        SessionQuery query;
        query.scoped = true;
        query.backends = {"remote", "sibling"};
        filter.setView(SessionView(view), query);
        QCOMPARE(filter.index(0, 0).data(KeyRole).toString(), "group:ssh-zeta");
        QCOMPARE(filter.index(0, 0).data(RecencyRole).toLongLong(), 200);
    }
    void hostRecencyTiesAndFilteringAreStable() {
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        model.backendGroup("a", "a", "Zeta");
        model.backendGroup("z", "z", "Alpha");
        auto make = [](const QString &backend, const QString &id, qint64 time) {
            auto s = Session::fromThread(
                backend,
                {{"id", id}, {"cwd", "/work"}, {"path", "/saved/" + id}, {"updatedAt", time}});
            s.terminalOpen = true;
            return s;
        };
        auto a = make("a", "opened", 100), z = make("z", "opened", 100);
        model.upsertMany({a, z});
        auto topHost = [&] { return filter.index(0, 0).data(KeyRole).toString(); };
        QCOMPARE(topHost(), "group:z"); // Same stable key tie-breaker as other rows.
        model.backendGroup("a", "a", "AAA renamed host");
        model.backendGroup("z", "z", "ZZZ renamed host");
        model.upsertMany({z, a});
        QCOMPARE(topHost(), "group:z");
        auto history = make("a", "history", 1000);
        history.terminalOpen = false;
        model.upsert(history);
        QCOMPARE(topHost(), "group:a");
        filter.setView(SessionView::Opened);
        QCOMPARE(topHost(), "group:z"); // Closed history cannot promote a host in Opened.
        a.opened = 200;
        model.upsert(a);
        QCOMPARE(topHost(), "group:a");
        a.terminalOpen = false;
        model.upsert(a);
        QCOMPARE(topHost(), "group:z");
        filter.setView(SessionView::All);
        QCOMPARE(topHost(), "group:a");
    }
    void pagesAppendWithoutRegrouping() {
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        QAbstractItemModelTester tester(&filter,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto make = [](const QString &backend, const QString &id, const QString &path) {
            return Session::fromThread(backend, {{"id", id},
                                                 {"cwd", path},
                                                 {"name", id},
                                                 {"path", "/saved/" + id},
                                                 {"status", QJsonObject{{"type", "idle"}}}});
        };
        QList<Session> records{make("a", "first", "/work/project/deep"),
                               make("b", "first", "/elsewhere")};
        model.upsertMany(records);
        const QPersistentModelIndex first(model.sessionIndex(sessionKey("a", "first")));
        const QPersistentModelIndex folder(first.parent());
        QSignalSpy regrouped(&model, &SessionModel::topologyChanged);
        QList<Session> page;
        for (int i = 0; i < 100; ++i)
            page << make("a", QString("page-%1").arg(i), "/work/project/deep");
        auto hidden = make("a", "hidden", "/outside/hidden");
        hidden.ephemeral = true;
        page << hidden;
        records.append(page);
        model.upsertMany(page);
        QCOMPARE(regrouped.size(), 0);
        QVERIFY(first.isValid() && folder.isValid());
        QCOMPARE(first.parent(), folder);
        QCOMPARE(folder.data(CountRole).toInt(), 101);
        QVERIFY(!model.sessionIndex(sessionKey("a", "hidden")).isValid());
        // Compare complete compact topology/aggregates with a fresh model, not
        // insertion order (the proxy provides ordering independently).
        auto snapshot = [](SessionModel &source) {
            QMap<QString, QVariantList> entries;
            const auto visit = [&](auto &&self, const QModelIndex &parent) -> void {
                for (int i = 0; i < source.rowCount(parent); ++i) {
                    const auto index = source.index(i, 0, parent);
                    QVariantList fields{parent.data(KeyRole)};
                    for (int role : {int(Qt::DisplayRole), int(KindRole), int(BackendRole),
                                     int(PathRole), int(CountRole), int(WaitingCountRole),
                                     int(RecencyRole), int(EnvironmentRole)})
                        fields << index.data(role);
                    entries[index.data(KeyRole).toString()] = fields;
                    self(self, index);
                }
            };
            visit(visit, {});
            return entries;
        };
        auto compare = [&] {
            SessionModel reference;
            reference.upsertMany(records);
            QCOMPARE(snapshot(model), snapshot(reference));
        };
        compare();
        auto branching = make("a", "branch", "/work/other/deep/path");
        records << branching;
        model.upsert(branching);
        QCOMPARE(regrouped.size(), 0);
        compare();
        records[0].cwd = "/new/common/root";
        model.upsert(records[0]);
        compare();
        model.remove("a", "first");
        records.removeFirst();
        compare();
        model.resetResults();
        model.upsertMany(records);
        compare();
        model.removeBackend("a");
        records.removeIf([](const Session &s) { return s.backendId == "a"; });
        compare();
    }
    void incrementalDirectoriesMatchRegrouping() {
        const QStringList paths{"/",      "",     "/a",     "/a/b", "/a/b/c", "/a/b/d",    "/a-b/c",
                                "/a/c/d", "/a/c", "/x/y/z", "/x/y", "/x",     "/unrelated"};
        auto snapshot = [](SessionModel &model) {
            QMap<QString, QVariantList> result;
            const auto walk = [&](auto &&self, const QModelIndex &parent) -> void {
                for (int i = 0; i < model.rowCount(parent); ++i) {
                    const auto index = model.index(i, 0, parent);
                    QVariantList values{parent.data(KeyRole)};
                    for (int role :
                         {int(Qt::DisplayRole), int(KindRole), int(PathRole), int(CountRole),
                          int(WaitingCountRole), int(ActiveCountRole), int(UnknownCountRole),
                          int(RecencyRole), int(AttentionRole), int(BackendsRole)})
                        values << index.data(role);
                    result[index.data(KeyRole).toString()] = values;
                    self(self, index);
                }
            };
            walk(walk, {});
            return result;
        };
        for (int seed = 0; seed < 20; ++seed) {
            SessionModel model;
            SessionFilter filter;
            filter.setSourceModel(&model);
            QAbstractItemModelTester tester(&filter,
                                            QAbstractItemModelTester::FailureReportingMode::QtTest);
            QRandomGenerator random(seed);
            auto order = paths;
            std::shuffle(order.begin(), order.end(), random);
            QList<Session> all;
            for (const auto &path : order) {
                auto s = Session::fromThread(
                    "a",
                    {{"id", QString::number(all.size())},
                     {"cwd", path},
                     {"name", path},
                     {"path", "/saved/rollout"},
                     {"updatedAt", random.bounded(1000)},
                     {"status", QJsonObject{{"type", all.size() % 2 ? "idle" : "notLoaded"}}}});
                all << s;
                model.upsert(s);
                SessionModel reference;
                reference.upsertMany(all); // Empty model uses the independent regroup algorithm.
                const auto actual = snapshot(model), expected = snapshot(reference);
                QCOMPARE(actual.keys(), expected.keys());
                for (auto it = expected.cbegin(); it != expected.cend(); ++it)
                    QVERIFY2(
                        actual.value(it.key()) == it.value(),
                        qPrintable(
                            QString("seed %1, path %2, node %3").arg(seed).arg(path, it.key())));
            }
            // An existing session moving and disappearing must also reset the path index.
            all[0].cwd = "/new/top/project";
            model.upsert(all[0]);
            model.remove("a", all[1].id);
            all.removeAt(1);
            auto s = all.last();
            s.id = "after-removal";
            s.cwd = "/new/top/project/child";
            all << s;
            model.upsert(s);
            SessionModel reference;
            reference.upsertMany(all);
            QCOMPARE(snapshot(model), snapshot(reference));
            SessionModel batched;
            for (int offset = 0; offset < all.size(); offset += 3) {
                batched.upsertMany(all.mid(offset, 3));
                SessionModel prefix;
                prefix.upsertMany(all.mid(0, qMin(offset + 3, int(all.size()))));
                QCOMPARE(snapshot(batched), snapshot(prefix));
            }
        }
    }
    void newRowsArePopulatedAndInsertedTogether() {
        SessionModel model;
        auto make = [](int id) {
            return Session::fromThread("a", {{"id", QString::number(id)},
                                             {"cwd", "/work"},
                                             {"name", "Session"},
                                             {"path", "/saved/rollout"},
                                             {"updatedAt", 100 - id}});
        };
        model.upsert(make(0));
        SessionFilter filter;
        filter.setSourceModel(&model);
        int insertions = 0;
        connect(&model, &QAbstractItemModel::rowsInserted, &model,
                [&](const QModelIndex &parent, int first, int last) {
                    ++insertions;
                    for (int row = first; row <= last; ++row) {
                        const auto index = model.index(row, 0, parent);
                        QCOMPARE(index.data(KindRole).toInt(), int(NodeKind::Session));
                        QVERIFY(!index.data(ThreadRole).toString().isEmpty());
                        QCOMPARE(index.data(Qt::DisplayRole).toString(), "Session");
                        QVERIFY(index.flags().testFlag(Qt::ItemNeverHasChildren));
                    }
                });
        QSignalSpy layouts(&filter, &QAbstractItemModel::layoutChanged);
        QList<Session> page;
        for (int i = 1; i <= 32; ++i)
            page << make(i);
        model.upsertMany(page);
        QCOMPARE(insertions, 1);
        QCOMPARE(layouts.size(), 0);
        QCOMPARE(model.sessionIndex(sessionKey("a", "0")).parent().data(CountRole).toInt(), 33);
    }
    void cachedFiltersIntersectMembershipScopeAndVisibility() {
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        QAbstractItemModelTester tester(&filter,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.backendGroup("a", "host", "alice @ host");
        model.backendGroup("b", "host", "alice @ host");
        model.backendName("a", "Main");
        model.backendName("b", "Other");
        QList<Session> records;
        auto add = [&](const QString &backend, const QString &id, const QString &path,
                       const QString &status) {
            auto s = Session::fromThread(
                backend,
                {{"id", id},
                 {"cwd", path},
                 {"name", "Needle [literal]"},
                 {"path", "/saved/" + id},
                 {"ephemeral", false},
                 {"status", QJsonObject{{"type", status}, {"activeFlags", QJsonArray{}}}}});
            s.unread = status == "idle";
            records << s;
        };
        add("a", "waiting", "/work/project/deep", "idle");
        add("a", "running", "/work/project/build", "active");
        add("a", "history", "/other/history", "notLoaded");
        add("a", "sibling", "/work/project-other", "idle");
        add("b", "other-server", "/work/project", "idle");
        model.upsertMany(records);
        SessionQuery query{"nEeDlE [literal]", true, {"a"}, "/work/project"};
        filter.setView(SessionView::Unread, query);
        auto group = [&] { return filter.index(0, 0); };
        auto server = [&] { return filter.index(0, 0, group()); };
        auto folder = [&] { return filter.index(0, 0, server()); };
        auto session = [&] { return filter.index(0, 0, folder()); };
        QCOMPARE(filter.rowCount(), 1);
        QCOMPARE(group().data(KindRole).toInt(), int(NodeKind::Group));
        QCOMPARE(group().data(CountRole).toInt(), 1);
        QCOMPARE(server().data(BackendRole).toString(), "a");
        QCOMPARE(folder().data(BaseTitleRole).toString(), "deep");
        QCOMPARE(session().data(ThreadRole).toString(), "waiting");
        filter.setView(SessionView::Running, query);
        QCOMPARE(session().data(ThreadRole).toString(), "running");
        records[1].status = {{"type", "idle"}};
        model.upsert(records[1]);
        QCOMPARE(filter.rowCount(), 0);
        records[1].status = {{"type", "active"}, {"activeFlags", QJsonArray{}}};
        model.upsert(records[1]);
        QCOMPARE(session().data(ThreadRole).toString(), "running");
        filter.setView(SessionView::Active, query);
        QCOMPARE(group().data(CountRole).toInt(), 2);
        query.text = "WAITING"; // Session IDs are searchable even if not in the title.
        filter.setView(SessionView::Unread, query);
        QCOMPARE(session().data(ThreadRole).toString(), "waiting");
        query.text = "/PROJECT/DEEP";
        filter.setView(SessionView::Unread, query);
        QCOMPARE(group().data(CountRole).toInt(), 1);
        records[0].status = {{"type", "active"}, {"activeFlags", QJsonArray{}}};
        records[0].unread = false;
        model.upsert(records[0]);
        QCOMPARE(filter.rowCount(), 0);
        records[0].status = {{"type", "idle"}};
        records[0].unread = true;
        model.upsert(records[0]);
        QCOMPARE(group().data(CountRole).toInt(), 1);
        query.text = "Needle";
        filter.setView(SessionView::Unread, query);
        records[0].title = "Renamed";
        model.upsert(records[0]);
        QCOMPARE(filter.rowCount(), 0);
        records[0].title = "Needle";
        records[0].rolloutPath.clear();
        records[0].ephemeral = true;
        model.upsert(records[0]);
        QCOMPARE(filter.rowCount(), 0); // Text matching never bypasses unsaved visibility.
        model.setContainerWorkdir("a", "/elsewhere");
        records[0].terminalOpen = true;
        model.upsert(records[0]);
        QCOMPARE(filter.rowCount(), 0); // Nor the container WORKDIR restriction.
        filter.setView(SessionView::Opened, query);
        QCOMPARE(session().data(ThreadRole).toString(), "waiting"); // Opened's existing exception.
        records[0].terminalOpen = false;
        model.upsert(records[0]);
        QCOMPARE(filter.rowCount(), 0);
        query.backends.clear();
        filter.setView(SessionView::Unread, query);
        QCOMPARE(filter.rowCount(), 0); // Missing scope fails closed.
        model.setMyCodexWorkdirOnly(false);
        filter.setView(SessionView::Unread);
        QCOMPARE(group().data(CountRole).toInt(), 2);
    }
    void groupedActivityViewsKeepAncestryAndResortOnEvents_data() {
        QTest::addColumn<bool>("running");
        QTest::newRow("waiting") << false;
        QTest::newRow("running") << true;
    }
    void groupedActivityViewsKeepAncestryAndResortOnEvents() {
        QFETCH(bool, running);
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        QAbstractItemModelTester tester(&filter,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        QList<Session> sessions;
        for (const auto &backend : {"local", "container"}) {
            model.backendGroup(backend, backend, QString("Host %1").arg(backend));
            model.backendName(backend, backend);
            for (int i = 0; i < 2; ++i) {
                auto s = Session::fromThread(backend, {{"id", QString::number(i)},
                                                       {"cwd", "/work/project"},
                                                       {"name", "Unchanged title"},
                                                       {"status", QJsonObject{{"type", "idle"}}}});
                s.recency = i + 1;
                s.unread = true;
                sessions << s;
            }
        }
        model.upsertMany(sessions);
        for (const auto view : {SessionView::Unread, SessionView::Running, SessionView::All,
                                running ? SessionView::Running : SessionView::Unread}) {
            filter.setView(view);
            for (int i = 0; i < filter.rowCount(); ++i) {
                const auto group = filter.index(i, 0);
                QCOMPARE(group.data(KindRole).toInt(), int(NodeKind::Group));
                QCOMPARE(filter.index(0, 0, group).data(KindRole).toInt(), int(NodeKind::Server));
            }
        }
        for (auto &s : sessions)
            s.status = {{"type", running ? "active" : "idle"}, {"activeFlags", QJsonArray{}}};
        model.upsertMany(sessions);
        QCOMPARE(filter.rowCount(), 2);
        auto first = [&] {
            const auto group = filter.index(0, 0);
            const auto server = filter.index(0, 0, group);
            const auto folder = filter.index(0, 0, server);
            return filter.index(0, 0, folder);
        };
        QCOMPARE(filter.index(0, 0).data(KindRole).toInt(), int(NodeKind::Group));
        QCOMPARE(first().data(ThreadRole).toString(), "1");
        for (auto &s : sessions)
            if (s.id == "0")
                s.recency = 100;
        model.upsertMany(sessions);
        QCOMPARE(first().data(ThreadRole).toString(), "0");
        for (auto &s : sessions)
            s.known = false;
        model.upsertMany(sessions);
        QCOMPARE(filter.rowCount(), running ? 0 : 2);
        for (auto &s : sessions)
            s.known = true;
        model.upsertMany(sessions);
        QCOMPARE(filter.rowCount(), 2);
        QCOMPARE(filter.index(0, 0).data(KindRole).toInt(), int(NodeKind::Group));
        QCOMPARE(first().data(ThreadRole).toString(), "0");
    }
    void hostGroupsAggregateReparentAndPreserveBackendRouting() {
        SessionModel model;
        QAbstractItemModelTester tester(&model,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.backendGroup("local", "host", "alice @ workstation");
        model.backendGroup("a", "containers", "myCodex @ workstation");
        model.backendGroup("b", "containers", "myCodex @ workstation");
        model.backendName("local", "Main");
        model.backendName("a", "project-a");
        model.backendName("b", "project-b");
        for (const auto &backend : {"local", "a", "b"})
            model.upsert(Session::fromThread(
                backend,
                {{"id", "same-id"}, {"cwd", "/work"}, {"status", QJsonObject{{"type", "idle"}}}}));
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.item(0)->data(KindRole).toInt(), int(NodeKind::Group));
        QCOMPARE(model.item(0)->text(), "alice @ workstation");
        QCOMPARE(model.item(1)->text(), "myCodex @ workstation");
        QCOMPARE(model.item(1)->data(CountRole).toInt(), 2);
        QCOMPARE(model.item(1)->data(BackendsRole).toStringList(), (QStringList{"a", "b"}));
        QCOMPARE(model.item(1)->child(0)->text(), "project-a");
        QCOMPARE(model.item(1)->child(0)->child(0)->child(0)->data(BackendRole).toString(), "a");
        model.backendGroup("b", "remote", "myCodex @ remote");
        QCOMPARE(model.rowCount(), 3);
        QCOMPARE(model.item(1)->data(CountRole).toInt(), 1);
        QCOMPARE(model.item(2)->data(CountRole).toInt(), 1);
        model.removeBackend("b");
        QCOMPARE(model.rowCount(), 2);
        model.removeBackend("a");
        QCOMPARE(model.rowCount(), 1);
        model.resetResults();
        model.upsert(Session::fromThread("local", {{"id", "result"}, {"cwd", "/work"}}));
        QCOMPARE(model.item(0)->data(KindRole).toInt(), int(NodeKind::Group));
        QCOMPARE(model.item(0)->child(0)->data(BackendRole).toString(), "local");
    }
    void openedIncludesRetainedTerminalsRegardlessOfHistoryFilters() {
        SessionModel model;
        model.backendGroup("b", "host", "myCodex @ host");
        model.setContainerWorkdir("b", "/work/one");
        model.setView(SessionView::Opened);
        auto s = Session::fromThread("b", {{"id", "t"},
                                           {"cwd", "/work/other"},
                                           {"ephemeral", true},
                                           {"status", QJsonObject{{"type", "idle"}}}});
        s.terminalOpen = true;
        s.clientIssue = "Terminal client exited";
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 1);
        model.setView(SessionView::All);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 0);
        model.setView(SessionView::Opened);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 1);
        s.terminalOpen = false;
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 0);
    }
    void eightySessionsAndActiveFiltering() {
        SessionModel model;
        model.backendName("one", "Host one");
        model.backendName("two", "Host two");
        SessionFilter filter;
        filter.setSourceModel(&model);
        for (int i = 0; i < 80; ++i) {
            Session s = Session::fromThread(
                i < 40 ? "one" : "two", {{"id", QString::number(i)},
                                         {"cwd", "/same/path"},
                                         {"name", QString("Session %1").arg(i)},
                                         {"status", QJsonObject{{"type", i % 2 ? "idle" : "active"},
                                                                {"activeFlags", QJsonArray{}}}}});
            model.upsert(s);
        }
        QCOMPARE(filter.rowCount(), 2);
        QCOMPARE(filter.rowCount(filter.index(0, 0, filter.index(0, 0))), 40);
        filter.setView(SessionFilter::View::Active);
        QCOMPARE(filter.rowCount(), 2);
        QCOMPARE(filter.rowCount(filter.index(0, 0, filter.index(0, 0))), 40);
        filter.setView(SessionFilter::View::Running);
        QCOMPARE(filter.rowCount(filter.index(0, 0, filter.index(0, 0))), 20);
        QCOMPARE(filter.rowCount(filter.index(0, 0, filter.index(1, 0))), 20);
        model.removeBackend("one");
        QCOMPARE(filter.rowCount(), 1);
    }
    void unknownAndWaitingRemainVisible() {
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        filter.setView(SessionFilter::View::Active);
        auto s = Session::fromThread(
            "b", {{"id", "t"},
                  {"cwd", "/work"},
                  {"status", QJsonObject{{"type", "active"},
                                         {"activeFlags", QJsonArray{"waitingOnApproval"}}}}});
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1);
        QCOMPARE(s.stateText(), "Waiting for approval");
        s.known = false;
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1);
        QCOMPARE(model.item(0)->child(0)->child(0)->data(AttentionRole).toInt(), 0);
        s.known = true;
        s.status = {{"type", "idle"}};
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1);
        filter.setView(SessionFilter::View::Unread);
        QCOMPARE(filter.rowCount(), 0);
        s.unread = true;
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1);
        s.status = {{"type", "notLoaded"}};
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 1); // Unloading does not acknowledge the update.
        s.unread = false;
        model.upsert(s);
        QCOMPARE(filter.rowCount(), 0);
        filter.setView(SessionFilter::View::Active);
        QCOMPARE(filter.rowCount(), 0);
        filter.setView(SessionFilter::View::All);
        QCOMPARE(filter.rowCount(), 1);
    }
    void predicates_data() {
        QTest::addColumn<QString>("type");
        QTest::addColumn<QStringList>("flags");
        QTest::addColumn<bool>("known");
        QTest::addColumn<bool>("active");
        QTest::addColumn<bool>("running");
        QTest::addColumn<bool>("waiting");
        QTest::newRow("saved") << "notLoaded" << QStringList{} << true << false << false << false;
        QTest::newRow("prompt") << "idle" << QStringList{} << true << true << false << true;
        QTest::newRow("running") << "active" << QStringList{} << true << true << true << false;
        QTest::newRow("approval") << "active" << QStringList{"waitingOnApproval"} << true << true
                                  << false << true;
        QTest::newRow("answer") << "active" << QStringList{"waitingOnUserInput"} << true << true
                                << false << true;
        QTest::newRow("error") << "systemError" << QStringList{} << true << true << false << false;
        QTest::newRow("future-flag")
            << "active" << QStringList{"futureActivity"} << true << true << false << false;
        QTest::newRow("disconnected-running")
            << "active" << QStringList{} << false << true << false << false;
        QTest::newRow("disconnected-prompt")
            << "idle" << QStringList{} << false << true << false << false;
        QTest::newRow("unknown") << "" << QStringList{} << false << false << false << false;
    }
    void predicates() {
        QFETCH(QString, type);
        QFETCH(QStringList, flags);
        QFETCH(bool, known);
        QFETCH(bool, active);
        QFETCH(bool, running);
        QFETCH(bool, waiting);
        auto s = Session::fromThread(
            "b", {{"id", "t"},
                  {"cwd", "/work"},
                  {"status", QJsonObject{{"type", type},
                                         {"activeFlags", QJsonArray::fromStringList(flags)}}}});
        s.known = known;
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        model.upsert(s);
        for (const auto [view, visible] :
             {std::pair{SessionFilter::View::All, true},
              {SessionFilter::View::Active, active},
              {SessionFilter::View::Running, running},
              {SessionFilter::View::Unread, waiting && type == "active"}}) {
            filter.setView(view);
            QCOMPARE(filter.rowCount(), visible ? 1 : 0);
            if (visible)
                QCOMPARE(filter.rowCount(filter.index(0, 0, filter.index(0, 0))), 1);
        }
    }
    void identicalUpdatesDoNotDisturbTheView() {
        SessionModel model;
        const auto s = Session::fromThread(
            "b", {{"id", "t"}, {"cwd", "/work"}, {"status", QJsonObject{{"type", "idle"}}}});
        model.upsert(s);
        QSignalSpy changes(&model, &QAbstractItemModel::dataChanged);
        QSignalSpy layouts(&model, &QAbstractItemModel::layoutChanged);
        for (int i = 0; i < 80; ++i)
            model.upsert(s);
        QCOMPARE(changes.size(), 0);
        QCOMPARE(layouts.size(), 0);
    }
    void separateServerRootsAndCompactFolders() {
        SessionModel model;
        QAbstractItemModelTester tester(&model,
                                        QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.backendName("a", "Main");
        model.backendName("b", "Work");
        model.backendEnvironment("a", "local-host");
        model.backendEnvironment("b", "local-host");
        auto put = [&](const QString &backend, const QString &id, const QString &cwd) {
            model.upsert(Session::fromThread(backend, {{"id", id}, {"cwd", cwd}}));
        };
        put("a", "one", "/home/user/git/team/alpha");
        put("a", "two", "/home/user/git/team/beta");
        put("a", "three", "/home/user/docs/notes");
        put("b", "one", "/home/user/git/team/alpha");
        QCOMPARE(model.rowCount(), 2);
        auto *main = model.item(0);
        QCOMPARE(main->text(), "Main");
        QCOMPARE(main->data(PathRole).toString(), "/home/user");
        QCOMPARE(main->rowCount(), 2);
        auto find = [&](const QString &path) -> QStandardItem * {
            for (int i = 0; i < main->rowCount(); ++i)
                if (main->child(i)->data(PathRole) == path)
                    return main->child(i);
            return nullptr;
        };
        auto *team = find("/home/user/git/team");
        QVERIFY(team);
        QCOMPARE(team->text(), "git/team");
        QCOMPARE(team->rowCount(), 2);
        QVERIFY(find("/home/user/docs/notes"));
        QCOMPARE(find("/home/user/docs/notes")->text(), "docs/notes");
        // A folder with its own session remains an explicit node.
        put("a", "four", "/home/user/git");
        auto *git = find("/home/user/git");
        QVERIFY(git);
        QCOMPARE(git->text(), "git");
        QCOMPARE(team->parent(), git);
        QCOMPARE(team->text(), "team");
        model.remove("a", "four");
        QCOMPARE(team->parent(), main);
        QCOMPARE(team->text(), "git/team");
        // Removing a branch recompresses ancestors without losing remaining sessions.
        model.remove("a", "three");
        QCOMPARE(main->data(PathRole).toString(), "/home/user/git/team");
        QCOMPARE(main->data(CountRole).toInt(), 2);
        QCOMPARE(model.item(1)->data(CountRole).toInt(), 1);
        QCOMPARE(model.item(1)->child(0)->child(0)->data(BackendRole).toString(), "b");
        put("a", "outside", "/home/username/work");
        QCOMPARE(main->data(PathRole).toString(), "/home");
        put("a", "unknown", "");
        QVERIFY(find(""));
        put("a", "root", "/");
        QCOMPARE(main->data(PathRole).toString(), "/");
        model.removeBackend("a");
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.item(0)->text(), "Work");
    }
    void compressionAndAggregatesFollowEachView() {
        QTemporaryDir data;
        QVERIFY(data.isValid());
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        QAbstractItemModelTester modelTester(
            &model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QAbstractItemModelTester proxyTester(
            &filter, QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto put = [&](const QString &id, const QString &cwd, const QString &state) {
            auto s = Session::fromThread(
                "b", {{"id", id},
                      {"cwd", cwd},
                      {"status", QJsonObject{{"type", state}, {"activeFlags", QJsonArray{}}}}});
            s.unread = state == "idle";
            model.upsert(s);
            return s;
        };
        for (const auto &path :
             {data.filePath("home"), data.filePath("home/user"),
              data.filePath("home/user/Documents"), data.filePath("var/history")})
            put(path, path, "notLoaded");
        auto waiting = put("waiting", data.filePath("home/user/Documents/Chats"), "idle");
        auto running =
            put("running", data.filePath("home/user/Documents/Chats/work/build"), "active");
        auto root = [&] { return filter.index(0, 0); };
        auto folder = [&] { return filter.index(0, 0, root()); };
        QCOMPARE(root().data(PathRole).toString(), data.path());
        QCOMPARE(root().data(CountRole).toInt(), 6);
        filter.setView(SessionFilter::View::Active);
        QCOMPARE(root().data(PathRole).toString(), waiting.cwd);
        QCOMPARE(root().data(CountRole).toInt(), 2);
        bool foundCompact = false;
        for (int i = 0; i < filter.rowCount(root()); ++i) {
            const auto row = filter.index(i, 0, root());
            if (row.data(KindRole).toInt() == int(NodeKind::Folder)) {
                QCOMPARE(row.data(Qt::DisplayRole).toString(), "work/build");
                foundCompact = true;
            }
        }
        QVERIFY(foundCompact);
        filter.setView(SessionFilter::View::Running);
        QCOMPARE(folder().data(Qt::DisplayRole).toString(), "build");
        QCOMPARE(root().data(PathRole).toString(), data.filePath("home/user/Documents/Chats/work"));
        QCOMPARE(root().data(CountRole).toInt(), 1);
        QCOMPARE(root().data(WaitingCountRole).toInt(), 0);
        QCOMPARE(root().data(AttentionRole), running.attention());
        QCOMPARE(filter.index(0, 0, folder()).data(ThreadRole).toString(), "running");
        filter.setView(SessionFilter::View::Unread);
        QCOMPARE(folder().data(BaseTitleRole).toString(), "Chats");
        QCOMPARE(root().data(PathRole).toString(), data.filePath("home/user/Documents"));
        QCOMPARE(root().data(CountRole).toInt(), 1);
        QCOMPARE(root().data(RunningCountRole).toInt(), 0);
        QCOMPARE(root().data(AttentionRole), waiting.attention());
        const auto leaf = QPersistentModelIndex(filter.index(0, 0, folder()));
        QSignalSpy topology(&model, &SessionModel::topologyChanged);
        for (int i = 0; i < 80; ++i)
            model.upsert(waiting);
        QCOMPARE(topology.size(), 0);
        QVERIFY(leaf.isValid());
        // A pushed status change adds/removes a branch and recomputes the common root.
        running.status = {{"type", "idle"}};
        running.unread = true;
        running.cwd = data.filePath("srv/work");
        model.upsert(running);
        QCOMPARE(root().data(PathRole).toString(), data.path());
        QCOMPARE(root().data(CountRole).toInt(), 2);
        QSet<QString> labels;
        for (int i = 0; i < filter.rowCount(root()); ++i)
            labels.insert(filter.index(i, 0, root()).data(BaseTitleRole).toString());
        QCOMPARE(labels, (QSet<QString>{"home/user/Documents/Chats", "srv/work"}));
        running.status = {{"type", "active"}};
        running.unread = false;
        model.upsert(running);
        QCOMPARE(folder().data(BaseTitleRole).toString(), "Chats");
        QCOMPARE(root().data(CountRole).toInt(), 1);
        filter.setView(SessionFilter::View::All);
        QCOMPARE(root().data(CountRole).toInt(), 6); // Hidden history was never discarded.
        QCOMPARE(root().data(PathRole).toString(), data.path());
    }
    void waitingIconsAreGreenAndHistoryRemainsNeutral() {
        SessionModel model;
        auto s = Session::fromThread(
            "b", {{"id", "t"}, {"cwd", "/work"}, {"status", QJsonObject{{"type", "idle"}}}});
        const auto color = [](const QStandardItem *item) {
            return item->icon().pixmap(16, 16).toImage().pixelColor(8, 8);
        };
        model.upsert(s);
        const auto idle = color(model.item(0)->child(0)->child(0));
        QVERIFY(idle.green() > idle.red() && idle.green() > idle.blue());
        QCOMPARE(color(model.item(0)), idle);
        s.status = {{"type", "active"}, {"activeFlags", QJsonArray{"waitingOnApproval"}}};
        model.upsert(s);
        QCOMPARE(color(model.item(0)), idle);
        s.status = {{"type", "active"}, {"activeFlags", QJsonArray{"waitingOnUserInput"}}};
        model.upsert(s);
        QCOMPARE(color(model.item(0)), idle);
        s.status = {{"type", "active"}};
        model.upsert(s);
        const auto running = color(model.item(0));
        QVERIFY(running.blue() > running.green() && running.blue() > running.red());
        s.status = {{"type", "notLoaded"}};
        model.upsert(s);
        QVERIFY(color(model.item(0)) != idle);
        s.known = false;
        model.upsert(s);
        QCOMPARE(color(model.item(0)).alpha(), 0);
    }
    void savedVisibilityAndRetainedErrors() {
        SessionModel model;
        SessionFilter filter;
        filter.setSourceModel(&model);
        auto s = Session::fromThread("b", {{"id", "t"},
                                           {"cwd", "/work"},
                                           {"ephemeral", false},
                                           {"path", QJsonValue::Null},
                                           {"status", QJsonObject{{"type", "idle"}}}});
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 0);
        model.setHideUnsaved(false);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 1);
        model.setHideUnsaved(true);
        s.historyMode = "paginated";
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 1);
        s.ephemeral = true;
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 0);
        s.terminalOpen = true;
        s.clientIssue = "Terminal client exited with code 1";
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 1);
        filter.setView(SessionFilter::View::Active);
        QCOMPARE(filter.rowCount(), 1);
        filter.setView(SessionFilter::View::Running);
        QCOMPARE(filter.rowCount(), 0);
        filter.setView(SessionFilter::View::Unread);
        QCOMPARE(filter.rowCount(), 0);
        filter.setView(SessionFilter::View::All);
        auto restored = Session::fromThread("b", s.metadata());
        QVERIFY(!restored.terminalOpen);
        QVERIFY(restored.clientIssue.isEmpty());
        s.terminalOpen = false;
        s.clientIssue.clear();
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 0);
        s.ephemeral = false;
        s.rolloutPath = "/saved/file.jsonl";
        s.historyMode.clear();
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 1);
        s.unavailable = true;
        model.upsert(s);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 0);
    }
    void statusIconsKeepTheirColoursAcrossSelectionAndFocus() {
        SessionModel model;
        auto s = Session::fromThread(
            "b", {{"id", "fork"}, {"cwd", "/work"}, {"status", QJsonObject{{"type", "idle"}}}});
        for (const auto type : {"idle", "active", "notLoaded", "systemError"}) {
            s.status = {{"type", type}};
            model.upsert(s);
            for (const auto *item :
                 {model.item(0), model.item(0)->child(0), model.item(0)->child(0)->child(0)}) {
                const auto icon = item->icon();
                const auto expected = icon.pixmap(16, 16, QIcon::Normal).toImage();
                for (const auto mode : {QIcon::Selected, QIcon::Active, QIcon::Disabled})
                    for (const auto state : {QIcon::Off, QIcon::On})
                        QCOMPARE(icon.pixmap(16, 16, mode, state).toImage(), expected);
            }
        }
    }
    void sameTitleForksRemainIndependentWhenOneClientFails() {
        SessionModel model;
        auto first = Session::fromThread("b", {{"id", "fork-1"},
                                               {"name", "Shared ancestor title"},
                                               {"cwd", "/work"},
                                               {"path", "/saved/first.jsonl"},
                                               {"status", QJsonObject{{"type", "idle"}}}});
        auto second = first;
        second.id = "fork-2";
        second.unread = true;
        model.upsertMany({first, second});
        first.terminalOpen = true;
        first.clientIssue = "Terminal client exited with code 1";
        model.upsert(first);
        for (const auto view : {SessionView::All, SessionView::Active}) {
            model.setView(view);
            QCOMPARE(model.item(0)->data(CountRole).toInt(), 2);
            QSet<QString> ids;
            const auto *folder = model.item(0)->child(0);
            for (int i = 0; i < folder->rowCount(); ++i) {
                const auto *row = folder->child(i);
                QCOMPARE(row->text(), first.title);
                ids.insert(row->data(ThreadRole).toString());
            }
            QCOMPARE(ids, (QSet<QString>{first.id, second.id}));
        }
        model.setView(SessionView::Unread);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 1);
        QCOMPARE(model.item(0)->child(0)->child(0)->data(ThreadRole).toString(), second.id);
        first.terminalOpen = false;
        first.clientIssue.clear();
        first.unread = true;
        model.upsert(first);
        QCOMPARE(model.item(0)->data(CountRole).toInt(), 2);
        QCOMPARE(model.item(0)->data(WaitingCountRole).toInt(), 2);
    }
    void containerWorkdirScopeIsPerBackendAndPreservesHiddenHistory() {
        SessionModel model;
        model.backendName("container", "myCodex");
        model.backendName("other", "Remote myCodex");
        model.backendName("host", "Host");
        model.setContainerWorkdir("container", "/workspace/project/");
        model.setContainerWorkdir("other", "/elsewhere");
        const QStringList paths{"/workspace/project",
                                "/workspace/project/sub",
                                "/workspace/project-other",
                                "/workspace/project/../other",
                                "/elsewhere",
                                "relative"};
        for (const auto &backend : {"container", "other", "host"})
            for (qsizetype i = 0; i < paths.size(); ++i) {
                auto s = Session::fromThread(backend, {{"id", QString::number(i)},
                                                       {"cwd", paths[i]},
                                                       {"path", "/saved/file"},
                                                       {"status", QJsonObject{{"type", "idle"}}}});
                s.unread = true;
                model.upsert(s);
            }
        const auto count = [&](const QString &backend) {
            for (int i = 0; i < model.rowCount(); ++i)
                if (model.item(i)->data(BackendRole) == backend)
                    return model.item(i)->data(CountRole).toInt();
            return -1;
        };
        for (const auto view : {SessionView::All, SessionView::Active, SessionView::Unread}) {
            model.setView(view);
            QCOMPARE(count("container"), 2);
            QCOMPARE(count("other"), 1);
            QCOMPARE(count("host"), 6);
        }
        model.setMyCodexWorkdirOnly(false);
        QCOMPARE(count("container"), 6);
        QCOMPARE(count("other"), 6);
        model.setMyCodexWorkdirOnly(true);
        QCOMPARE(count("container"), 2);
        model.setContainerWorkdir("container", "/elsewhere");
        QCOMPARE(count("container"), 1);
        model.setContainerWorkdir("container", ""); // Older cached profiles need rediscovery.
        QCOMPARE(count("container"), 0);
        model.setContainerWorkdir("container", "/");
        QCOMPARE(count("container"), 5); // Root covers absolute paths, not unknown/relative paths.
        model.setView(SessionView::All);
        model.resetResults(); // Search clears records but must keep backend scopes.
        model.upsert(
            Session::fromThread("other", {{"id", "search"}, {"cwd", "/workspace/project"}}));
        QCOMPARE(count("other"), 0);
        model.setMyCodexWorkdirOnly(false);
        QCOMPARE(count("other"), 1);
    }
    void manualNamesRemainAndEmptyRootsAreAllowed() {
        SessionModel model;
        model.backendName("b", "Before");
        model.project({"b", "/work", "My project"});
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.item(0)->rowCount(), 0);
        model.upsert(Session::fromThread("b", {{"id", "t"}, {"cwd", "/work"}}));
        QCOMPARE(model.item(0)->child(0)->text(), "My project");
        model.backendName("b", "After");
        QCOMPARE(model.item(0)->text(), "After");
        model.remove("b", "t");
        QCOMPARE(model.item(0)->rowCount(), 0);
    }
};
QTEST_MAIN(ModelTests)
#include "test_model.moc"
