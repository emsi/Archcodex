// SPDX-License-Identifier: GPL-3.0-or-later
#include "projectsmodel.h"
#include "workspace.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMimeData>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace Archcodex {
namespace {
QString newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}
QString memberKey(const QString &id) {
    return "member:" + id;
}
QString projectKey(const QString &id) {
    return "project:" + id;
}
bool within(const QString &path, const QString &root) {
    return path == root || path.startsWith(root == "/" ? "/" : root + '/');
}
const QString mimeType = "application/x-archcodex-project-order";
} // namespace
ProjectsModel::ProjectsModel(SessionModel *source, QObject *parent)
    : QStandardItemModel(parent), catalog(source), dragIdentity(newId()) {
    setHorizontalHeaderLabels({"Projects"});
    connect(catalog, &SessionModel::catalogChanged, this, [this](const QSet<QString> &backends) {
        if (backends.isEmpty())
            allDirty = true;
        dirtyBackends.unite(backends);
        schedule();
    });
    connect(catalog, &SessionModel::recordsChanged, this, [this](const QSet<QString> &keys) {
        dirtyRecords.unite(keys);
        schedule();
    });
}
void ProjectsModel::load(const UserProjects &value) {
    const auto error = value.validate();
    if (!error.isEmpty())
        throw std::runtime_error(error.toStdString());
    organization = value;
    writable = true;
    allDirty = true;
    schedule();
}
void ProjectsModel::setActive(bool enabled) {
    active = enabled;
    if (active)
        flush();
}
void ProjectsModel::setQuery(const QString &value) {
    if (query == value.trimmed())
        return;
    query = value.trimmed();
    allDirty = true;
    if (active)
        flush();
}
void ProjectsModel::setProfile(const BackendProfile &p) {
    if (profiles.contains(p.id) && profiles[p.id].json() == p.json())
        return;
    profiles[p.id] = p;
    dirtyBackends.insert(p.id);
    schedule();
}
void ProjectsModel::removeProfile(const QString &backend) {
    profiles.remove(backend);
    dirtyBackends.insert(backend);
    schedule();
}
void ProjectsModel::schedule() {
    if (!active || scheduled)
        return;
    scheduled = true;
    QTimer::singleShot(0, this, [this] {
        scheduled = false;
        if (active)
            flush();
    });
}
void ProjectsModel::notify() {
    if (!changed || !writable)
        return;
    changed = false;
    ++organization.revision;
    emit organizationChanged(organization);
}
void ProjectsModel::commit(UserProjects next) {
    if (!writable)
        throw std::runtime_error("Projects storage is unavailable for editing.");
    const auto error = next.validate();
    if (!error.isEmpty())
        throw std::runtime_error(error.toStdString());
    organization = std::move(next);
    changed = true;
    allDirty = true;
    if (active)
        flush();
    notify();
}
QString ProjectsModel::createProject(const QString &name, const QList<ProjectMember> &members) {
    auto next = organization;
    const auto id = newId();
    next.projects << UserProject{id, name.trimmed(), members};
    commit(std::move(next));
    return id;
}
void ProjectsModel::renameProject(const QString &id, const QString &name) {
    auto next = organization;
    for (auto &p : next.projects)
        if (p.id == id) {
            p.name = name.trimmed();
            commit(next);
            return;
        }
}
void ProjectsModel::removeProject(const QString &id) {
    auto next = organization;
    QSet<QString> removed;
    for (const auto &p : next.projects)
        if (p.id == id)
            for (const auto &m : p.members)
                removed.insert(m.id);
    next.projects.removeIf([&](const auto &p) { return p.id == id; });
    for (auto it = next.childOrders.begin(); it != next.childOrders.end();)
        if (removed.contains(it.key().section(':', 1, 1)))
            it = next.childOrders.erase(it);
        else
            ++it;
    commit(std::move(next));
}
ProjectMember ProjectsModel::reference(NodeKind kind, const QString &backend, const QString &path,
                                       const QString &thread, const QString &title) const {
    if (!profiles.contains(backend))
        throw std::runtime_error("The selected source is unavailable.");
    ProjectMember out;
    out.id = newId();
    out.backend = backend;
    out.source = sessionSourceIdentity(profiles[backend]);
    out.kind = kind == NodeKind::Session  ? MemberKind::Session
               : kind == NodeKind::Folder ? MemberKind::Directory
                                          : MemberKind::Configuration;
    out.path = QDir::isAbsolutePath(path) ? QDir::cleanPath(path) : path;
    out.thread = thread;
    out.title = title;
    out.label = catalog->sourceLabel(backend);
    out.details = catalog->sourceDetails(backend);
    return out;
}
QString ProjectsModel::addMember(const QString &project, ProjectMember member) {
    auto next = organization;
    for (auto &p : next.projects)
        if (p.id == project) {
            for (const auto &m : p.members)
                if (m.sameTarget(member))
                    return m.id;
            // A captured menu reference can be reused for several projects.
            member.id = newId();
            p.members << member;
            commit(std::move(next));
            return member.id;
        }
    throw std::runtime_error("The destination project no longer exists.");
}
void ProjectsModel::removeMember(const QString &id) {
    auto next = organization;
    for (auto &p : next.projects)
        p.members.removeIf([&](const auto &m) { return m.id == id; });
    for (auto it = next.childOrders.begin(); it != next.childOrders.end();)
        if (it.key() == memberKey(id) || it.key().startsWith(memberKey(id) + ':'))
            it = next.childOrders.erase(it);
        else
            ++it;
    commit(std::move(next));
}
void ProjectsModel::replaceMember(const QString &id, ProjectMember replacement) {
    auto next = organization;
    for (auto &p : next.projects)
        for (auto &m : p.members)
            if (m.id == id) {
                replacement.id = id;
                m = replacement;
                commit(std::move(next));
                return;
            }
}
ProjectMember ProjectsModel::member(const QString &id) const {
    for (const auto &p : organization.projects)
        for (const auto &m : p.members)
            if (m.id == id)
                return m;
    return {};
}
bool ProjectsModel::sourceMatches(const QString &id) const {
    const auto m = member(id);
    return !m.id.isEmpty() && profiles.contains(m.backend) &&
           sessionSourceIdentity(profiles[m.backend]) == m.source;
}
bool ProjectsModel::matches(const QString &text) const {
    return query.isEmpty() || text.contains(query, Qt::CaseInsensitive);
}
bool ProjectsModel::eligible(const ProjectMember &m, const Session &s) const {
    return s.backendId == m.backend && (m.kind != MemberKind::Session || m.thread == s.id) &&
           (m.kind != MemberKind::Directory || within(QDir::cleanPath(s.cwd), m.path)) &&
           catalog->passesVisibilitySettings(s);
}
QList<ProjectsModel::Node> ProjectsModel::ordered(const QString &parent, QList<Node> children) {
    auto &order = organization.childOrders[parent];
    QSet<QString> known(order.begin(), order.end());
    std::sort(children.begin(), children.end(),
              [](const auto &a, const auto &b) { return a.key < b.key; });
    for (const auto &child : children)
        if (!known.contains(child.key)) {
            order << child.key;
            changed = true;
        }
    QHash<QString, int> rank;
    for (int i = 0; i < order.size(); ++i)
        rank[order[i]] = i;
    std::sort(children.begin(), children.end(),
              [&](const auto &a, const auto &b) { return rank[a.key] < rank[b.key]; });
    return children;
}
ProjectsModel::Node ProjectsModel::buildMember(ProjectMember &m, const QString &project,
                                               bool projectMatches) {
    const bool valid = sourceMatches(m.id);
    if (valid) {
        const auto label = catalog->sourceLabel(m.backend);
        const auto details = catalog->sourceDetails(m.backend);
        if (m.label != label || m.details != details) {
            m.label = label;
            m.details = details;
            changed = true;
        }
    }
    const auto prefix = m.label.caption(catalog->showsBackendType());
    const auto kind = m.kind == MemberKind::Session     ? NodeKind::Session
                      : m.kind == MemberKind::Directory ? NodeKind::Folder
                                                        : NodeKind::Server;
    const auto base = memberKey(m.id);
    auto values = [&](NodeKind type, const QString &path, const QString &title) {
        return QMap<int, QVariant>{
            {Qt::DisplayRole, title},
            {BaseTitleRole, title},
            {KindRole, int(type)},
            {UserProjectRole, project},
            {MemberRole, m.id},
            {BackendRole, m.backend},
            {BackendsRole, QStringList{m.backend}},
            {PathRole, path},
            {SourceValidRole, valid},
            {Qt::ToolTipRole, m.label.identity + "\n" + m.details + "\n" + path},
            {Qt::AccessibleTextRole, title}};
    };
    auto sessionNode = [&](const Session &s, bool qualified) {
        Node n;
        n.key = qualified ? base : base + ":session:" + s.id;
        const auto title = qualified ? prefix + " — " + s.title : s.title;
        n.values = catalog->sessionRoles(s, title, true);
        n.values[BaseTitleRole] = title;
        n.values[MemberRole] = m.id;
        n.values[UserProjectRole] = project;
        n.values[SourceValidRole] = valid;
        return n;
    };
    if (m.kind == MemberKind::Session && valid &&
        catalog->sessionRecords().contains(sessionKey(m.backend, m.thread))) {
        const auto &s = catalog->sessionRecords()[sessionKey(m.backend, m.thread)];
        if (m.title != s.title || m.path != s.cwd) {
            m.title = s.title;
            m.path = s.cwd;
            changed = true;
        }
        if (!eligible(m, s) || !(projectMatches || matches(prefix) || matches(s.title) ||
                                 matches(s.cwd) || matches(s.id)))
            return {};
        return sessionNode(s, true);
    }
    auto caption = prefix;
    if (m.kind != MemberKind::Configuration)
        caption += " — " + (m.kind == MemberKind::Directory
                                ? (m.path == "/" ? m.path : QFileInfo(m.path).fileName())
                            : m.title.isEmpty() ? m.thread
                                                : m.title);
    Node root{base, values(kind, m.path, caption), {}};
    if (!valid || m.kind == MemberKind::Session) {
        const auto reason =
            !valid ? (profiles.contains(m.backend) ? "Source changed — repair reference"
                                                   : "Source unavailable")
                   : "Session unavailable";
        root.values[Qt::DisplayRole] = caption + " · " + reason;
        root.values[BaseTitleRole] = root.values[Qt::DisplayRole];
        root.values[Qt::ToolTipRole] =
            root.values[Qt::ToolTipRole].toString() + "\n" + reason + "\n" + m.thread;
        root.values[SourceValidRole] = false;
        root.values[AttentionRole] = 0;
        root.values[NeedsAttentionCountRole] = 0;
        root.values[CountRole] = 0;
        if (m.kind == MemberKind::Session) {
            root.values[ThreadRole] = m.thread;
            root.values[SessionKeyRole] = sessionKey(m.backend, m.thread);
        }
        return projectMatches || matches(caption) || matches(m.path) || matches(m.thread) ? root
                                                                                          : Node{};
    }
    // Build the selected scope from canonical records, not the current activity tab.
    // Compress empty single-child directories; occurrence keys remain absolute paths.
    QMap<QString, QList<Session>> directories;
    for (const auto &key : catalog->sessionKeys(m.backend)) {
        const auto &s = catalog->sessionRecords()[key];
        if (eligible(m, s))
            directories[QDir::isAbsolutePath(s.cwd) ? QDir::cleanPath(s.cwd) : QString("/")] << s;
    }
    const auto anchor = m.kind == MemberKind::Directory ? m.path : QString("/");
    QMap<QString, QSet<QString>> children;
    for (const auto &cwd : directories.keys()) {
        if (cwd.isEmpty())
            continue;
        auto current = cwd;
        while (current != anchor && within(current, anchor)) {
            const auto parent = QFileInfo(current).path();
            children[parent].insert(current);
            if (parent == current)
                break;
            current = parent;
        }
    }
    const bool all = projectMatches || matches(caption) || matches(m.path);
    std::function<QList<Node>(const QString &, const QString &, bool)> branch;
    branch = [&](const QString &path, const QString &parentKey, bool parentMatches) {
        QList<Node> out;
        for (const auto &s : directories.value(path)) {
            auto n = sessionNode(s, false);
            n.values[Qt::UserRole] =
                parentMatches || matches(s.title) || matches(s.cwd) || matches(s.id);
            out << n;
        }
        auto paths = children.value(path).values();
        paths.sort();
        for (auto child : paths) {
            while (directories.value(child).isEmpty() && children.value(child).size() == 1)
                child = *children[child].begin();
            auto name = QDir(path).relativeFilePath(child);
            if (m.kind == MemberKind::Configuration && path == "/")
                name = QFileInfo(child).fileName();
            const auto key = base + ":dir:" + child;
            const bool match = parentMatches || matches(child);
            auto nested = branch(child, key, match);
            Node n{key, values(NodeKind::Folder, child, name), std::move(nested)};
            n.values[Qt::UserRole] = match;
            out << n;
        }
        // Remember all eligible siblings before applying the transient text filter.
        return ordered(parentKey, std::move(out));
    };
    root.children = branch(anchor, base, all);
    std::function<void(QList<Node> &)> filter = [&](QList<Node> &nodes) {
        for (auto &n : nodes)
            filter(n.children);
        nodes.removeIf([&](const Node &n) {
            return !query.isEmpty() && !n.values.value(Qt::UserRole).toBool() &&
                   n.children.isEmpty();
        });
    };
    filter(root.children);
    return all || !root.children.isEmpty() ? root : Node{};
}
void ProjectsModel::update(QStandardItem *item, QMap<int, QVariant> values) {
    if (values.value(KindRole).toInt() == int(NodeKind::Session) &&
        (item->data(AttentionRole) != values.value(AttentionRole) ||
         item->data(NeedsAttentionCountRole) != values.value(NeedsAttentionCountRole)))
        values[Qt::DecorationRole] = SessionModel::statusIcon(
            values.value(AttentionRole).toInt(), values.value(NeedsAttentionCountRole).toInt() > 0);
    for (auto it = values.begin(); it != values.end();)
        if (item->data(it.key()) == it.value())
            it = values.erase(it);
        else
            ++it;
    if (item->model())
        setItemData(item->index(), values);
    else
        for (auto it = values.begin(); it != values.end(); ++it)
            item->setData(it.value(), it.key());
}
void ProjectsModel::forget(QStandardItem *item) {
    for (int i = 0; i < item->rowCount(); ++i)
        forget(item->child(i));
    const auto key = item->data(KeyRole).toString();
    const auto session = item->data(SessionKeyRole).toString();
    occurrences[session].remove(key);
    if (occurrences[session].isEmpty())
        occurrences.remove(session);
    nodeSessions.remove(key);
    nodes.remove(key);
}
void ProjectsModel::reconcile(QStandardItem *parent, const QList<Node> &desired) {
    QSet<QString> keep;
    for (const auto &n : desired)
        keep.insert(n.key);
    for (int i = parent->rowCount() - 1; i >= 0; --i)
        if (!keep.contains(parent->child(i)->data(KeyRole).toString())) {
            forget(parent->child(i));
            parent->removeRow(i);
        }
    QHash<QString, int> titles;
    for (const auto &n : desired)
        ++titles[n.values.value(Qt::DisplayRole).toString()];
    for (int i = 0; i < desired.size(); ++i) {
        const auto &n = desired[i];
        auto *item = nodes.value(n.key);
        if (!item) {
            item = new QStandardItem;
            item->setEditable(false);
            nodes[n.key] = item;
            parent->insertRow(i, item);
        } else if (item->row() != i ||
                   (item->parent() ? item->parent() : invisibleRootItem()) != parent) {
            auto *oldParent = item->parent() ? item->parent() : invisibleRootItem();
            parent->insertRow(i, oldParent->takeRow(item->row()));
        }
        auto values = n.values;
        values[KeyRole] = n.key;
        const auto title = values.value(Qt::DisplayRole).toString();
        values[DisambiguationRole] = QString();
        if (titles[title] > 1) {
            auto extra = values.value(PathRole).toString();
            const auto thread = values.value(ThreadRole).toString();
            if (!thread.isEmpty())
                extra += " [" + thread + "]";
            if (extra.isEmpty())
                extra = values.value(BackendRole).toString();
            values[DisambiguationRole] = " · " + extra;
            values[Qt::DisplayRole] = title + " · " + extra;
        }
        values[Qt::AccessibleTextRole] = values.value(Qt::DisplayRole).toString() + "\n" +
                                         values.value(Qt::ToolTipRole).toString();
        values[Qt::AccessibleDescriptionRole] = values.value(Qt::ToolTipRole);
        const auto oldSession = item->data(SessionKeyRole).toString();
        const auto session = values.value(SessionKeyRole).toString();
        if (oldSession != session)
            occurrences[oldSession].remove(n.key);
        if (!session.isEmpty())
            occurrences[session].insert(n.key);
        const auto oldValues = itemData(item->index());
        for (auto it = oldValues.begin(); it != oldValues.end(); ++it)
            if (!values.contains(it.key()) && it.key() != Qt::DecorationRole)
                values[it.key()] = {};
        update(item, values);
        reconcile(item, n.children);
        QSet<QString> keys;
        if (values.value(KindRole).toInt() == int(NodeKind::Session) &&
            values.value(SourceValidRole).toBool())
            keys.insert(session);
        for (int j = 0; j < item->rowCount(); ++j)
            keys.unite(nodeSessions.value(item->child(j)->data(KeyRole).toString()));
        nodeSessions[n.key] = keys;
        if (values.value(KindRole).toInt() != int(NodeKind::Session))
            aggregate(item);
    }
}
void ProjectsModel::aggregate(QStandardItem *item) {
    int active = 0, running = 0, waiting = 0, unread = 0, attention = 0, needs = 0;
    QSet<QString> backends;
    const auto keys = nodeSessions.value(item->data(KeyRole).toString());
    for (const auto &key : keys) {
        const auto &s = catalog->sessionRecords()[key];
        backends.insert(s.backendId);
        active += s.isActive();
        running += s.isRunning();
        waiting += s.isWaiting();
        unread += s.unread;
        needs += s.needsAttention();
        attention = combinedSessionAttention(attention, s.attention());
    }
    auto label = item->data(BaseTitleRole).toString();
    if (needs)
        label += QString(" (%1)").arg(needs);
    QMap<int, QVariant> values{{Qt::DisplayRole, label},         {CountRole, keys.size()},
                               {ActiveCountRole, active},        {RunningCountRole, running},
                               {WaitingCountRole, waiting},      {UnreadCountRole, unread},
                               {NeedsAttentionCountRole, needs}, {AttentionRole, attention}};
    if (item->data(KindRole).toInt() == int(NodeKind::UserProject))
        values[BackendsRole] = QStringList(backends.begin(), backends.end());
    if (item->data(AttentionRole) != attention ||
        item->data(NeedsAttentionCountRole).toInt() != needs)
        values[Qt::DecorationRole] = SessionModel::statusIcon(attention, needs > 0);
    update(item, values);
}
void ProjectsModel::rebuild() {
    emit topologyAboutToChange();
    QList<Node> projects;
    for (auto &p : organization.projects) {
        Node root{projectKey(p.id),
                  {{Qt::DisplayRole, p.name},
                   {BaseTitleRole, p.name},
                   {KindRole, int(NodeKind::UserProject)},
                   {UserProjectRole, p.id},
                   {Qt::ToolTipRole, "User project · " + p.name}},
                  {}};
        for (auto &m : p.members) {
            auto n = buildMember(m, p.id, matches(p.name));
            if (!n.key.isEmpty())
                root.children << n;
        }
        if (matches(p.name) || !root.children.isEmpty())
            projects << root;
    }
    reconcile(invisibleRootItem(), projects);
    allDirty = false;
    dirtyBackends.clear();
    dirtyRecords.clear();
    emit topologyChanged();
}
void ProjectsModel::fastUpdates(const QSet<QString> &keys) {
    QSet<QStandardItem *> aggregates;
    for (const auto &key : keys) {
        if (!catalog->sessionRecords().contains(key)) {
            allDirty = true;
            break;
        }
        const auto &s = catalog->sessionRecords()[key];
        for (const auto &p : organization.projects)
            for (const auto &m : p.members) {
                if (m.backend != s.backendId || !sourceMatches(m.id))
                    continue;
                if (m.kind == MemberKind::Session && m.thread != s.id)
                    continue;
                const auto occurrence = m.kind == MemberKind::Session
                                            ? memberKey(m.id)
                                            : memberKey(m.id) + ":session:" + s.id;
                const auto *item = nodes.value(occurrence);
                const bool include =
                    eligible(m, s) &&
                    (matches(p.name) || matches(m.label.caption(catalog->showsBackendType())) ||
                     matches(m.path) || matches(s.title) || matches(s.cwd) || matches(s.id));
                if (bool(item) != include || (item && (item->data(PathRole) != s.cwd ||
                                                       item->data(SessionTitleRole) != s.title))) {
                    allDirty = true;
                    return;
                }
            }
        for (const auto &occurrence : occurrences.value(key)) {
            auto *item = nodes.value(occurrence);
            if (!item || !item->data(SourceValidRole).toBool())
                continue;
            auto values = catalog->sessionRoles(s, item->data(BaseTitleRole).toString(), true);
            values.remove(KeyRole);
            values[Qt::DisplayRole] =
                values[Qt::DisplayRole].toString() + item->data(DisambiguationRole).toString();
            update(item, values);
            for (auto *parent = item->parent(); parent; parent = parent->parent())
                aggregates.insert(parent);
        }
    }
    if (!allDirty)
        for (auto *item : aggregates)
            aggregate(item);
}
void ProjectsModel::flush() {
    if (!active)
        return;
    if (!allDirty && dirtyBackends.isEmpty())
        fastUpdates(dirtyRecords);
    if (allDirty || !dirtyBackends.isEmpty())
        rebuild();
    dirtyRecords.clear();
    notify();
}
QModelIndex ProjectsModel::nodeIndex(const QString &key) const {
    const auto *item = nodes.value(key);
    return item ? item->index() : QModelIndex{};
}
QModelIndex ProjectsModel::sessionIndex(const QString &key, const QString &preferred) const {
    if (occurrences.value(key).contains(preferred) &&
        nodeIndex(preferred).data(SourceValidRole).toBool())
        return nodeIndex(preferred);
    // Select the first visible occurrence in manual order, never QHash iteration order.
    std::function<QModelIndex(QStandardItem *)> find = [&](QStandardItem *parent) -> QModelIndex {
        for (int i = 0; i < parent->rowCount(); ++i) {
            auto *item = parent->child(i);
            if (item->data(SessionKeyRole).toString() == key &&
                item->data(SourceValidRole).toBool())
                return item->index();
            const auto nested = find(item);
            if (nested.isValid())
                return nested;
        }
        return {};
    };
    return find(invisibleRootItem());
}
int ProjectsModel::visibleSessionCount() const {
    QSet<QString> keys;
    for (const auto &p : organization.projects)
        keys.unite(nodeSessions.value(projectKey(p.id)));
    return keys.size();
}
bool ProjectsModel::canMove(const QString &key, int direction) const {
    const auto *item = nodes.value(key);
    if (!writable || !item)
        return false;
    const auto *parent = item->parent() ? item->parent() : invisibleRootItem();
    return item->row() + direction >= 0 && item->row() + direction < parent->rowCount();
}
bool ProjectsModel::move(const QString &key, int direction) {
    if (!canMove(key, direction))
        return false;
    auto *item = nodes[key];
    auto *parent = item->parent() ? item->parent() : invisibleRootItem();
    const int row = item->row() + (direction > 0 ? 2 : -1);
    return reorder(key, row < parent->rowCount() ? parent->child(row)->data(KeyRole).toString()
                                                 : QString());
}
bool ProjectsModel::reorder(const QString &key, const QString &before) {
    auto *item = nodes.value(key);
    auto *target = nodes.value(before);
    if (!writable || !item ||
        (!before.isEmpty() && (!target || target->parent() != item->parent())))
        return false;
    if (key == before)
        return false;
    auto next = organization;
    if (!item->parent()) {
        const auto id = item->data(UserProjectRole).toString();
        const auto targetId = target ? target->data(UserProjectRole).toString() : QString();
        auto it = std::find_if(next.projects.begin(), next.projects.end(),
                               [&](const auto &p) { return p.id == id; });
        if (it == next.projects.end())
            return false;
        auto value = *it;
        next.projects.erase(it);
        const auto pos = std::find_if(next.projects.begin(), next.projects.end(),
                                      [&](const auto &p) { return p.id == targetId; });
        next.projects.insert(pos, value);
    } else if (item->parent()->data(KindRole).toInt() == int(NodeKind::UserProject)) {
        const auto project = item->data(UserProjectRole).toString();
        for (auto &p : next.projects)
            if (p.id == project) {
                const auto id = item->data(MemberRole).toString();
                const auto targetId = target ? target->data(MemberRole).toString() : QString();
                auto it = std::find_if(p.members.begin(), p.members.end(),
                                       [&](const auto &m) { return m.id == id; });
                if (it == p.members.end())
                    return false;
                auto value = *it;
                p.members.erase(it);
                const auto pos = std::find_if(p.members.begin(), p.members.end(),
                                              [&](const auto &m) { return m.id == targetId; });
                p.members.insert(pos, value);
            }
    } else {
        auto &order = next.childOrders[item->parent()->data(KeyRole).toString()];
        order.removeAll(key);
        const int position = before.isEmpty() ? order.size() : order.indexOf(before);
        if (position < 0)
            return false;
        order.insert(position, key);
    }
    commit(std::move(next));
    return true;
}
QStringList ProjectsModel::mimeTypes() const {
    return {mimeType};
}
QMimeData *ProjectsModel::mimeData(const QModelIndexList &indexes) const {
    auto *data = new QMimeData;
    if (indexes.size() == 1 && indexes[0].isValid())
        data->setData(mimeType,
                      QJsonDocument(QJsonObject{{"model", dragIdentity},
                                                {"key", indexes[0].data(KeyRole).toString()}})
                          .toJson(QJsonDocument::Compact));
    return data;
}
QString ProjectsModel::dragKey(const QMimeData *data) const {
    if (!data || !data->hasFormat(mimeType) || data->data(mimeType).size() > 16384)
        return {};
    const auto object = QJsonDocument::fromJson(data->data(mimeType)).object();
    return object["model"].toString() == dragIdentity ? object["key"].toString() : QString();
}
bool ProjectsModel::canDropMimeData(const QMimeData *data, Qt::DropAction action, int row,
                                    int column, const QModelIndex &parent) const {
    const auto *item = nodes.value(dragKey(data));
    return writable && action == Qt::MoveAction && column <= 0 && row >= 0 && item &&
           (item->parent() ? item->parent()->index() : QModelIndex{}) == parent &&
           row <= rowCount(parent);
}
bool ProjectsModel::dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                                 const QModelIndex &parent) {
    if (!canDropMimeData(data, action, row, column, parent))
        return false;
    return reorder(dragKey(data), row < rowCount(parent)
                                      ? index(row, 0, parent).data(KeyRole).toString()
                                      : QString());
}
Qt::ItemFlags ProjectsModel::flags(const QModelIndex &index) const {
    auto result = QStandardItemModel::flags(index);
    return writable ? result | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled
                    : result & ~(Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
}
} // namespace Archcodex
