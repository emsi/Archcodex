// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "sessionmodel.h"
#include "userprojects.h"

namespace Archcodex {
class ProjectsModel : public QStandardItemModel {
    Q_OBJECT
  public:
    explicit ProjectsModel(SessionModel *catalog, QObject *parent = nullptr);
    void load(const UserProjects &projects);
    const UserProjects &snapshot() const {
        return organization;
    }
    void setWritable(bool enabled) {
        writable = enabled;
    }
    bool isWritable() const {
        return writable;
    }
    void setActive(bool active);
    void setQuery(const QString &query);
    void setProfile(const BackendProfile &profile);
    void removeProfile(const QString &backend);
    QString createProject(const QString &name, const QList<ProjectMember> &members = {});
    void renameProject(const QString &id, const QString &name);
    void removeProject(const QString &id);
    ProjectMember reference(NodeKind kind, const QString &backend, const QString &path,
                            const QString &thread, const QString &title = {}) const;
    QString addMember(const QString &project, ProjectMember member);
    void removeMember(const QString &member);
    void replaceMember(const QString &id, ProjectMember replacement);
    ProjectMember member(const QString &id) const;
    bool sourceMatches(const QString &member) const;
    QModelIndex nodeIndex(const QString &key) const;
    QModelIndex sessionIndex(const QString &key, const QString &preferred = {}) const;
    int visibleSessionCount() const;
    bool canMove(const QString &key, int direction) const;
    bool move(const QString &key, int direction);
    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                         const QModelIndex &parent) const override;
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                      const QModelIndex &parent) override;
    Qt::DropActions supportedDropActions() const override {
        return Qt::MoveAction;
    }
    Qt::DropActions supportedDragActions() const override {
        return Qt::MoveAction;
    }
    Qt::ItemFlags flags(const QModelIndex &index) const override;
  signals:
    void organizationChanged(const Archcodex::UserProjects &projects);
    void topologyAboutToChange();
    void topologyChanged();

  private:
    struct Node {
        QString key;
        QMap<int, QVariant> values;
        QList<Node> children;
    };
    SessionModel *catalog;
    UserProjects organization;
    QHash<QString, BackendProfile> profiles;
    QHash<QString, QStandardItem *> nodes;
    QHash<QString, QSet<QString>> occurrences, nodeSessions;
    QSet<QString> dirtyBackends, dirtyRecords;
    bool allDirty = true, scheduled = false, active = false, writable = false, changed = false;
    QString query, dragIdentity;
    void schedule();
    void flush();
    void rebuild();
    Node buildMember(ProjectMember &member, const QString &project, bool projectMatches);
    void reconcile(QStandardItem *parent, const QList<Node> &desired);
    void forget(QStandardItem *item);
    void update(QStandardItem *item, QMap<int, QVariant> values);
    void aggregate(QStandardItem *item);
    void fastUpdates(const QSet<QString> &keys);
    QList<Node> ordered(const QString &parent, QList<Node> children);
    void notify();
    void commit(UserProjects next);
    bool reorder(const QString &key, const QString &before);
    bool matches(const QString &text) const;
    bool eligible(const ProjectMember &member, const Session &session) const;
    QString dragKey(const QMimeData *data) const;
};
} // namespace Archcodex
