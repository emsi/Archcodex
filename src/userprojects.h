// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "types.h"
#include <QHash>
#include <QMetaType>

namespace Archcodex {
enum class MemberKind { Session, Directory, Configuration };
struct ProjectMember {
    QString id, backend, source;
    MemberKind kind = MemberKind::Session;
    QString thread, path, title;
    SessionSourceLabel label;
    QString details;
    bool sameTarget(const ProjectMember &other) const;
};
struct UserProject {
    QString id, name;
    QList<ProjectMember> members;
};
// Organization belongs to the user, independently of the disposable backend cache.
// Lists hold manual order; childOrders also retains temporarily absent children.
struct UserProjects {
    qint64 revision = 0;
    QList<UserProject> projects;
    QHash<QString, QStringList> childOrders;
    QString validate() const;
    QJsonObject json() const;
    static UserProjects fromJson(const QJsonObject &object);
};
} // namespace Archcodex
Q_DECLARE_METATYPE(Archcodex::UserProjects)
