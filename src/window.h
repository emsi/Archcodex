// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "asyncstore.h"
#include "backend.h"
#include "discovery.h"
#include "hostconnection.h"
#include "hosts.h"
#include "projectsmodel.h"
#include "sessionmodel.h"
#include "store.h"
#include <QMainWindow>
#include <QModelIndex>
#include <QPointer>
#include <memory>
#include <optional>

class QTreeView;
class QTabBar;
class QLineEdit;
class QComboBox;
class QLabel;
class QPushButton;
class QSplitter;
class QToolButton;
class QDialog;
class QAction;
class QMenu;
class KSqueezedTextLabel;
class WindowTests;
namespace Archcodex {
class TerminalArea;
class DiscoveryDialog;
class ConnectionsDialog;
class Commands;
class OpeningCoordinator;
class Notifications;
class Updater;
class UpdateDialog;
class SshPromptDialog;
class Window : public QMainWindow {
    Q_OBJECT
    friend class ::WindowTests;

  public:
    explicit Window(const QString &dataDirectory, bool connectOnStart = true);
    ~Window() override;
    bool smokeTest(QString *error);
  signals:
    void connectionSummaryChanged();

  protected:
    bool event(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

  private:
    std::unique_ptr<AsyncStore> store;
    QString dataDirectory;
    QHash<QString, BackendProfile> profiles;
    QHash<QString, Backend *> backends;
    QHash<QString, Session> sessions, searchSessions;
    QHash<QString, SessionReadState> readStates;
    QHash<QString, quint64> readThrough;
    QSet<QString> attentionKeys;
    bool unreadCountScheduled = false;
    QString viewedSession;
    void applyReadState(Session &session);
    void setUnread(const QString &key, bool unread);
    void receivedAttention(SessionAttention event);
    void updateUnreadCount();
    QHash<QString, ConnectionState> connectionStates;
    QHash<QString, bool> connectionReady, more;
    QSet<QString> searching;
    QMap<QString, QStringList> searchErrors; // Backend identity -> distinct diagnostics.
    QString submittedQuery;
    quint64 searchToken = 0;
    QSet<QString> scopeBackends;
    bool scopedSearch = false;
    QString scopePath;
    QSet<QString> pendingForks;
    quint64 nextStartToken = 0;
    QHash<quint64, QPointer<Backend>> pendingStarts;
    QString localUser, localHost;
    QString configuredLocalCodex, discoveredLocalCodex;
    bool localIdentityDiscovered = false;
    QHash<QString, QString> hostNames, hostUsers;
    DiscoveryReport discoveryReport;
    QPointer<DiscoveryDialog> discoveryDialog;
    QPointer<ConnectionsDialog> connectionsWindow;
    QHash<QString, QPointer<QDialog>> connectionEditors, connectionRemovals;
    QToolButton *discoveryStatus;
    QToolButton *hostStatus;
    QHash<QString, SharedHostDiscovery *> hostDiscovery;
    QMap<QString, HostProfile> hosts;
    QPointer<QDialog> hostsWindow;
    QHash<QString, QPointer<SshPromptDialog>> authenticationDialogs;
    QStringList authenticationQueue;
    QHash<QString, QString> cancelledAuthentication;
    void updateHost(const HostProfile &host);
    void updateAuthentication(const QString &id, const QJsonArray &prompts);
    void showNextAuthentication();
    QHash<QString, QString> hostFeedback;
    QSet<QString> emptyContainers, hostProblems;
    void hostsDialog();
    void addHost(const HostProfile &host, bool start);
    void refreshHost(const QString &id, const QString &revision = {}, bool interactive = false);
    void setHostEnabled(const QString &id, bool enabled);
    void removeHost(const QString &id);
    void applyHostInventory(const QString &id, const QJsonObject &inventory);
    QStringList applyRemoteServers(const QString &id, const QJsonObject &inventory);
    QString hostId(const BackendProfile &profile) const;
    void saveHosts();
    void applyContainers(const QString &host, const QJsonObject &inventory);
    void updateHostSummary();
    void applySessions(const QList<Session> &items);
    QList<Session> cachePending;
    void restoreCache(bool connectOnStart);
    void showDiscoveryDetails();
    QSet<QString> paused, ignoredSockets, discoveredPresent;
    QHash<QString, QString> discoveredPaths;
    QString refreshRevision;
    QSet<QString> refreshScopes, refreshAdded, refreshUpdated, savedWorkspaceBackends;
    QHash<QString, quint64> retirements;
    quint64 nextRetirement = 0;
    int refreshRemoved = 0;
    bool refreshQueued = false;
    QTimer refreshDeadline;
    bool protectsConnection(const QString &id) const;
    void retireConnection(const QString &id);
    void cancelRetirement(const QString &id);
    void forgetConnection(const QString &id);
    void refreshScopeFinished(const QString &id, const QStringList &issues = {});
    void updateRefreshSummary();
    // A submitted All search may continue while a different tab is visible.
    bool globalSearchActive = false, storageFailed = false;
    bool changingExplorer = false;
    SessionModel *model, *results;
    ProjectsModel *userProjects;
    QString projectsError;
    void addToProjectMenu(QMenu *menu, const QModelIndex &index);
    void projectActions(QMenu *menu, const QModelIndex &index);
    void editUserProject(const QString &id = {});
    void addProjectReference(const QString &project, const ProjectMember &member);
    void repairProjectMember(const QString &id);
    bool projectTargetAvailable(const QString &occurrence, const QString &backend,
                                const QString &thread, const QString &path) const;
    SessionFilter *filter;
    QTreeView *tree;
    QTabBar *tabs;
    QLineEdit *searchBox;
    QComboBox *scope;
    QLabel *connections;
    KSqueezedTextLabel *searchNotice, *searchProgress;
    QWidget *searchFeedback;
    QToolButton *searchDetailsButton;
    QPointer<QDialog> searchDetails;
    void recordSearchError(const QString &backend, const QString &message);
    void showSearchDetails();
    void updateSearchDetails();
    void closeSearchDetails();
    QPushButton *loadMore;
    QSplitter *splitter;
    TerminalArea *terminal = nullptr;
    OpeningCoordinator *opening;
    Notifications *notifications = nullptr;
    Updater *updater = nullptr;
    QPointer<UpdateDialog> updateDialog;
    QToolButton *updateStatus;
    void showUpdates(bool check = true);
    void updateUpdateStatus();
    void updateViewedSession(bool visit = false);
    QToolButton *workspaceStatus;
    bool workspaceLoaded = false, workspaceWritable = false, workspaceSaving = false;
    bool closing = false;
    qint64 workspaceRevision = 0;
    QString workspaceError;
    void queueWorkspaceSave();
    void saveWorkspace();
    void freezeWorkspace();
    void updateWorkspaceStatus();
    void showWorkspaceDetails();
    void openSession(const QString &backend, const Session &session);
    Commands *commands;
    QWidget *projectPane;
    bool projectsContext = true;
    struct CommandTarget {
        QString backend, thread, path, key;
        NodeKind kind = NodeKind::Group;
        QString occurrence = {};
    };
    std::optional<CommandTarget> paletteTarget;
    CommandTarget commandTarget() const;
    void updateCommandAvailability();
    void showCommandPalette();
    void contextualCommand(const QString &name);
    HostDiscovery *discovery;
    struct NavigationState {
        QStringList expanded;
        QSet<QString> collapsed;
        QString selected;
        bool saved = false;
    };
    struct ExplorerState {
        QString query;
        int scopeIndex = 0;
        SessionQuery selection;
        QString scopeLabel;
        bool scopeCaptured = false, filtering = false;
        bool flat = false;
        NavigationState navigation, unfiltered;
        // Automatic server collapses are a presentation overlay, not manual choices.
        QSet<QString> autoCollapsedServers, browsedServers;
    };
    QHash<int, ExplorerState> explorer;
    QAction *autoCollapseServers = nullptr;
    QAction *flatView = nullptr;
    void setFlatView(bool enabled);
    QString expansionSession;
    void projectsContextMenu(QWidget *widget, const QPoint &position);
    void updateServerExpansion();
    QStringList navigationExpansion(int tab) const;
    void rememberNavigation(int tab);
    void beginFiltering();
    void endFiltering();
    bool captureScope();
    void queryChanged(const QString &text);
    void switchExplorer(int tab);
    void showExplorer(bool preserveSelection = false);
    void updateSearchControls();
    bool showingSearch() const;
    void expandActivityViews();
    int previousTab = 0;
    QStringList topologyExpanded, movingExpanded;
    QString movingSelected;
    QString topologySelected;
    QSet<QString> seenRoots;
    void refreshNames();
    QString groupKey(const BackendProfile &profile) const;
    QString groupLabel(const BackendProfile &profile) const;
    QString compactLocation(const BackendProfile &profile) const;
    void presentProfile(const BackendProfile &profile, const QString &label = {},
                        const QString &suffix = {}, const QString &location = {});
    void terminalFocused(const QString &key);
    void syncCurrentSession();
    void clientStateChanged(const Session &session);
    void restartTerminal(const Session &session);
    void showSettings();
    void attach(const BackendProfile &profile, bool start);
    void connectionsDialog();
    void updateConnections();
    void removeConnection(const QString &id);
    void editConnection(const QString &id = {});
    void discover(bool reconcile = true, bool interactive = false);
    void applyDiscovery(const QJsonArray &endpoints, const QJsonArray &issues,
                        const QString &revision = {});
    void activate(const QModelIndex &index);
    void activateSession(const QString &backend, const QString &thread,
                         bool requireConnected = false);
    void sessionContextMenu(const QPoint &position);
    void newSession(const QString &backend, const QString &path);
    void forkSession(const QString &backend, const QString &thread);
    void search();
    void clearSearch();
    void updateSummary();
    void updateSearchSummary();
    bool persist(const std::function<void()> &operation);
    void error(const QString &message);
};
} // namespace Archcodex
