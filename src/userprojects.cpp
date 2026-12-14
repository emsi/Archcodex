// SPDX-License-Identifier: GPL-3.0-or-later
#include "userprojects.h"
#include <QDir>
#include <QRegularExpression>
#include <QSet>
#include <stdexcept>

namespace Archcodex {
bool ProjectMember::sameTarget(const ProjectMember &other) const {
    return backend == other.backend && source == other.source && kind == other.kind &&
           (kind == MemberKind::Session     ? thread == other.thread
            : kind == MemberKind::Directory ? path == other.path
                                            : true);
}
QString UserProjects::validate() const {
    if (revision < 0 || revision > 9007199254740991LL || projects.size() > 1024)
        return "Invalid project collection revision or size.";
    static const QRegularExpression idPattern("^[A-Za-z0-9_-]{1,128}$");
    QSet<QString> ids, names, memberIds;
    for (const auto &project : projects) {
        if (!idPattern.match(project.id).hasMatch() || ids.contains(project.id) ||
            project.name.trimmed().isEmpty() || !validText(project.name, 256) ||
            names.contains(project.name.toCaseFolded()))
            return "Projects need distinct identities and names.";
        ids.insert(project.id);
        names.insert(project.name.toCaseFolded());
        QList<ProjectMember> targets;
        for (const auto &m : project.members) {
            if (!idPattern.match(m.id).hasMatch() || memberIds.contains(m.id) ||
                m.backend.isEmpty() || !validText(m.backend, 512) ||
                !QRegularExpression("^[a-f0-9]{64}$").match(m.source).hasMatch() ||
                int(m.kind) < 0 || int(m.kind) > 2 || !validText(m.path) ||
                !validText(m.thread, 512) || !validText(m.title.simplified()) ||
                !validText(m.label.location) || !validText(m.label.type) ||
                !validText(m.label.configuration) || !validText(m.label.identity, 16384) ||
                m.details.size() > 32768 || !validText(m.details.simplified(), 32768))
                return "Invalid saved project member.";
            if (m.kind == MemberKind::Session &&
                (m.thread.isEmpty() || m.thread.startsWith("new-")))
                return "A session bookmark needs a confirmed conversation ID.";
            if (m.kind == MemberKind::Directory &&
                (!QDir::isAbsolutePath(m.path) || QDir::cleanPath(m.path) != m.path))
                return "A directory bookmark needs a normalized absolute path.";
            for (const auto &target : targets)
                if (m.sameTarget(target))
                    return "Duplicate member in a project.";
            targets << m;
            memberIds.insert(m.id);
        }
    }
    if (memberIds.size() > 16384)
        return "Project memberships exceed their limit.";
    qsizetype positions = 0;
    for (auto it = childOrders.begin(); it != childOrders.end(); ++it) {
        const auto parts = it.key().split(':');
        if (parts.size() < 2 || parts[0] != "member" || !memberIds.contains(parts[1]) ||
            !validText(it.key(), 8192))
            return "Invalid project ordering parent.";
        QSet<QString> seen;
        const auto prefix = "member:" + parts[1] + ':';
        for (const auto &key : it.value()) {
            if (!key.startsWith(prefix) || !validText(key, 8192) || seen.contains(key))
                return "Invalid project ordering entry.";
            seen.insert(key);
        }
        positions += it.value().size();
    }
    return positions > 250000 ? "Saved project ordering exceeds its limit." : QString();
}
QJsonObject UserProjects::json() const {
    QJsonArray rows;
    for (const auto &project : projects) {
        QJsonArray members;
        for (const auto &m : project.members)
            members << QJsonObject{{"id", m.id},
                                   {"backend", m.backend},
                                   {"source", m.source},
                                   {"kind", int(m.kind)},
                                   {"thread", m.thread},
                                   {"path", m.path},
                                   {"title", m.title},
                                   {"location", m.label.location},
                                   {"type", m.label.type},
                                   {"configuration", m.label.configuration},
                                   {"identity", m.label.identity},
                                   {"details", m.details}};
        rows << QJsonObject{{"id", project.id}, {"name", project.name}, {"members", members}};
    }
    QJsonObject orders;
    for (auto it = childOrders.begin(); it != childOrders.end(); ++it)
        orders[it.key()] = QJsonArray::fromStringList(it.value());
    return {{"schema", 1}, {"revision", revision}, {"projects", rows}, {"orders", orders}};
}
UserProjects UserProjects::fromJson(const QJsonObject &object) {
    const auto fail = [] {
        throw std::runtime_error("Cannot read the saved Projects collection.");
    };
    if (object["schema"].toInt(-1) != 1 || !object["revision"].isDouble() ||
        !object["projects"].isArray() || !object["orders"].isObject())
        fail();
    UserProjects out;
    out.revision = object["revision"].toInteger(-1);
    if (double(out.revision) != object["revision"].toDouble())
        fail();
    for (const auto &value : object["projects"].toArray()) {
        const auto p = value.toObject();
        if (!p["id"].isString() || !p["name"].isString() || !p["members"].isArray())
            fail();
        UserProject project{p["id"].toString(), p["name"].toString(), {}};
        for (const auto &entry : p["members"].toArray()) {
            const auto m = entry.toObject();
            for (const auto &field : {"id", "backend", "source", "thread", "path", "title",
                                      "location", "type", "configuration", "identity", "details"})
                if (!m[field].isString())
                    fail();
            if (!m["kind"].isDouble() || m["kind"].toDouble() != m["kind"].toInt(-1))
                fail();
            project.members << ProjectMember{m["id"].toString(),
                                             m["backend"].toString(),
                                             m["source"].toString(),
                                             MemberKind(m["kind"].toInt()),
                                             m["thread"].toString(),
                                             m["path"].toString(),
                                             m["title"].toString(),
                                             {m["location"].toString(), m["type"].toString(),
                                              m["configuration"].toString(),
                                              m["identity"].toString()},
                                             m["details"].toString()};
        }
        out.projects << project;
    }
    const auto orders = object["orders"].toObject();
    for (auto it = orders.begin(); it != orders.end(); ++it) {
        if (!it.value().isArray())
            fail();
        QStringList keys;
        for (const auto &key : it.value().toArray()) {
            if (!key.isString())
                fail();
            keys << key.toString();
        }
        out.childOrders[it.key()] = keys;
    }
    const auto error = out.validate();
    if (!error.isEmpty())
        throw std::runtime_error(error.toStdString());
    return out;
}
} // namespace Archcodex
