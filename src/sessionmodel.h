// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "types.h"
#include <QHash>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>

namespace Archcodex {
enum ModelRole {
    KeyRole = Qt::UserRole + 1,
    BackendRole,
    PathRole,
    ThreadRole,
    ActiveRole,
    RunningRole,
    WaitingRole,
    RecencyRole,
    AttentionRole,
    ProjectNameRole,
    EnvironmentRole,
    BackendsRole,
    KindRole,
    CountRole,
    ActiveCountRole,
    RunningCountRole,
    WaitingCountRole,
    UnknownCountRole,
    UnreadRole,
    UnreadCountRole,
    NeedsAttentionCountRole,
    BaseTitleRole,
    SessionKeyRole,
    UserProjectRole,
    MemberRole,
    SourceValidRole,
    SessionTitleRole,
    DisambiguationRole
};
enum class SessionView { All, Active, Running, Unread, Opened, Projects };
enum class NodeKind { Server, Folder, Session, Group, UserProject };
// Literal, case-insensitive matching of metadata already held in memory.
// An empty selected scope deliberately matches nothing, never all backends.
struct SessionQuery {
    QString text;
    bool scoped = false;
    QSet<QString> backends;
    QString path;
    bool operator==(const SessionQuery &) const = default;
};
class SessionModel : public QStandardItemModel {
    Q_OBJECT
  public:
    explicit SessionModel(QObject *parent = nullptr);
    void backendName(const QString &id, const QString &name);
    void backendGroup(const QString &backend, const QString &group, const QString &label);
    void backendDetails(const QString &id, const QString &details);
    void backendLabel(const QString &id, const SessionSourceLabel &label);
    void setShowBackendType(bool show);
    void backendEnvironment(const QString &id, const QString &environment);
    QString environment(const QString &backend) const;
    void project(const Project &project);
    void upsert(const Session &session);
    void upsertMany(const QList<Session> &sessions);
    void remove(const QString &backend, const QString &thread);
    void removeBackend(const QString &backend);
    void resetResults();
    void setHideUnsaved(bool hide);
    void setContainerWorkdir(const QString &backend, const QString &path);
    void setMyCodexWorkdirOnly(bool enabled);
    void setView(SessionView view, const SessionQuery &query = {}, bool flat = false);
    void setReviewedSession(const QString &key);
    bool passesVisibilitySettings(const Session &session) const;
    const QHash<QString, Session> &sessionRecords() const {
        return records;
    }
    QSet<QString> sessionKeys(const QString &backend) const {
        return backendRecords.value(backend);
    }
    SessionSourceLabel sourceLabel(const QString &backend) const {
        return sourceLabels.value(backend);
    }
    QString sourceDetails(const QString &backend) const {
        return details.value(backend);
    }
    bool showsBackendType() const {
        return showBackendType;
    }
    QMap<int, QVariant> sessionRoles(const Session &session, const QString &caption, bool qualified,
                                     bool reviewed = false) const;
    static QIcon statusIcon(int attention, bool unread = false);
    QModelIndex sessionIndex(const QString &key) const;
    QModelIndex nodeIndex(const QString &key) const;
    SessionView currentView() const {
        return view;
    }
    bool isFlat() const {
        return flat;
    }
    int visibleSessionCount() const {
        return threads.size();
    }
  signals:
    void branchAboutToMove(const QModelIndex &index);
    void branchMoved(const QModelIndex &index);
    void topologyAboutToChange();
    void topologyChanged();
    // Canonical data changes, independent of the currently displayed tree/filter.
    // An empty set means visibility/label preferences changed for all sources.
    void catalogChanged(const QSet<QString> &backends);
    void recordsChanged(const QSet<QString> &keys);

  private:
    bool hideUnsaved = true;
    bool myCodexWorkdirOnly = true;
    bool flat = false, showBackendType = false;
    QHash<QString, SessionSourceLabel> sourceLabels;
    QHash<QString, QSet<QString>> flatLabels;
    QHash<QString, QString> rowLabels, rowSuffixes;
    QString flatLabel(const Session &session) const;
    void updateFlatRows(const QSet<QString> &keys);
    void clearRows();
    SessionView view = SessionView::All;
    SessionQuery query;
    QString reviewedSession;
    QHash<QString, QString> backendNames, details, environments, projectNames;
    QHash<QString, QString> containerWorkdirs;
    QHash<QString, QStandardItem *> roots, folders, threads;
    QHash<QString, QString> backendGroups, groupLabels;
    QHash<QString, QStandardItem *> groups;
    QHash<QString, Session> records;
    QHash<QString, QSet<QString>> backendRecords;
    // Actual visible working directories, ordered for nearest-path insertion.
    QHash<QString, QMap<QString, bool>> directoryPaths;
    QStandardItem *ensureDirectory(const QString &backend, const QString &path, qint64 recency);
    QStandardItem *createDirectory(const QString &backend, const QString &path, qint64 recency = 0);
    void moveItem(QStandardItem *item, QStandardItem *parent);
    void updateFolder(QStandardItem *item);
    void addAggregates(QStandardItem *parent, const QList<const Session *> &added);
    bool visible(const Session &s) const;
    void rebuild(const QString &backend, const QSet<QString> *changed = nullptr);
    QStandardItem *sessionParent(const Session &session) const;
    void updateSession(QStandardItem *item, const Session &s);
    void aggregate(QStandardItem *parent);
    void publishAggregate(QStandardItem *parent, QMap<int, QVariant> values);
    void aggregateAncestors(QStandardItem *item);
    void placeRoot(const QString &backend);
    void pruneGroups();
    void updateItem(QStandardItem *item, QMap<int, QVariant> values);
};
class SessionFilter : public QSortFilterProxyModel {
  public:
    using View = SessionView;
    explicit SessionFilter(QObject *parent = nullptr);
    void setView(View view, const SessionQuery &query = {}, bool flat = false);

  protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;
};
} // namespace Archcodex
