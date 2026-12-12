// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.h"
#include "window.h"
#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTabBar>
#include <QTreeView>
#include <QVBoxLayout>

namespace Archcodex {
bool Window::projectTargetAvailable(const QString &key, const QString &backend,
                                    const QString &thread, const QString &path) const {
    if (key.isEmpty())
        return true;
    const auto index = userProjects->nodeIndex(key);
    const auto member = userProjects->member(index.data(MemberRole).toString());
    return index.isValid() && index.data(SourceValidRole).toBool() && profiles.contains(backend) &&
           member.source == sessionSourceIdentity(profiles[backend]) &&
           index.data(BackendRole).toString() == backend &&
           index.data(ThreadRole).toString() == thread && index.data(PathRole).toString() == path;
}
void Window::editUserProject(const QString &id) {
    if (!userProjects->isWritable())
        return;
    QString current;
    for (const auto &p : userProjects->snapshot().projects)
        if (p.id == id)
            current = p.name;
    if (!id.isEmpty() && current.isEmpty())
        return;
    bool ok = false;
    const auto name = QInputDialog::getText(this, id.isEmpty() ? "New project" : "Rename project",
                                            "Project name:", QLineEdit::Normal, current, &ok);
    if (!ok)
        return;
    try {
        if (id.isEmpty())
            userProjects->createProject(name);
        else
            userProjects->renameProject(id, name);
    } catch (const std::exception &e) {
        error(QString::fromUtf8(e.what()));
    }
}
void Window::addProjectReference(const QString &project, const ProjectMember &reference) {
    try {
        QString name;
        if (project.isEmpty()) {
            bool ok = false;
            name = QInputDialog::getText(this, "New project", "Project name:", QLineEdit::Normal,
                                         {}, &ok);
            if (!ok)
                return;
        }
        // A selected full-text result can be outside the ordinary history page.
        // Keep that one record in the canonical cache so clearing search does not
        // discard its title/status. The collection still stores only a reference.
        const auto key = sessionKey(reference.backend, reference.thread);
        if (reference.kind == MemberKind::Session && !sessions.contains(key) &&
            searchSessions.contains(key) && profiles.contains(reference.backend) &&
            reference.source == sessionSourceIdentity(profiles[reference.backend]))
            applySessions({searchSessions[key]});
        if (project.isEmpty()) {
            userProjects->createProject(name, {reference});
        } else
            userProjects->addMember(project, reference);
        statusBar()->showMessage("Added to project.", 4000);
    } catch (const std::exception &e) {
        error(QString::fromUtf8(e.what()));
    }
}
void Window::addToProjectMenu(QMenu *menu, const QModelIndex &index) {
    const auto kind = NodeKind(index.data(KindRole).toInt());
    const auto backend = index.data(BackendRole).toString();
    const auto thread = index.data(ThreadRole).toString();
    if ((kind != NodeKind::Session && kind != NodeKind::Folder && kind != NodeKind::Server) ||
        !profiles.contains(backend))
        return;
    const auto key = sessionKey(backend, thread);
    const auto sample = sessions.value(key, searchSessions.value(key));
    const auto reference = userProjects->reference(kind, backend, index.data(PathRole).toString(),
                                                   thread, sample.title);
    menu->addSeparator();
    auto *add = menu->addMenu("Add to project");
    add->setObjectName("addToProjectMenu");
    add->setEnabled(
        userProjects->isWritable() &&
        (kind != NodeKind::Session || (!thread.isEmpty() && !thread.startsWith("new-"))));
    for (const auto &project : userProjects->snapshot().projects) {
        auto *action = add->addAction(project.name, this, [this, id = project.id, reference] {
            addProjectReference(id, reference);
        });
        action->setData(project.id);
    }
    if (!userProjects->snapshot().projects.isEmpty())
        add->addSeparator();
    add->addAction("New project…", this, [this, reference] { addProjectReference({}, reference); });
}
void Window::projectActions(QMenu *menu, const QModelIndex &index) {
    menu->addSeparator();
    const auto project = index.data(UserProjectRole).toString();
    const auto member = index.data(MemberRole).toString();
    const auto key = index.data(KeyRole).toString();
    if (NodeKind(index.data(KindRole).toInt()) == NodeKind::UserProject) {
        menu->addAction("Rename project…", this, [this, project] { editUserProject(project); })
            ->setEnabled(userProjects->isWritable());
        menu->addAction("Delete project…", this,
                        [this, project] {
                            QString name;
                            for (const auto &p : userProjects->snapshot().projects)
                                if (p.id == project)
                                    name = p.name;
                            if (name.isEmpty() || !userProjects->isWritable())
                                return;
                            if (QMessageBox::question(this, "Delete project",
                                                      "Delete “" + name +
                                                          "”? This removes its organization only; "
                                                          "sessions and terminals are kept.") !=
                                QMessageBox::Yes)
                                return;
                            try {
                                userProjects->removeProject(project);
                            } catch (const std::exception &e) {
                                error(QString::fromUtf8(e.what()));
                            }
                        })
            ->setEnabled(userProjects->isWritable());
    } else if (key == "member:" + member) {
        menu->addAction("Remove from project", this,
                        [this, member] {
                            try {
                                userProjects->removeMember(member);
                            } catch (const std::exception &e) {
                                error(QString::fromUtf8(e.what()));
                            }
                        })
            ->setEnabled(userProjects->isWritable());
        menu->addAction("Repair reference…", this, [this, member] { repairProjectMember(member); })
            ->setEnabled(userProjects->isWritable());
    }
    for (const int direction : {-1, 1})
        menu->addAction(direction < 0 ? "Move up" : "Move down", this,
                        [this, key, direction] {
                            try {
                                userProjects->move(key, direction);
                            } catch (const std::exception &e) {
                                error(QString::fromUtf8(e.what()));
                            }
                        })
            ->setEnabled(userProjects->canMove(key, direction));
}
void Window::repairProjectMember(const QString &id) {
    const auto original = userProjects->member(id);
    if (original.id.isEmpty() || !userProjects->isWritable())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle("Repair project reference");
    auto *layout = new QVBoxLayout(&dialog);
    auto *help = new QLabel("Choose the exact source for this reference. This changes only the "
                            "project link; it does not move or start a conversation.");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto *form = new QFormLayout;
    auto *source = new QComboBox;
    source->setObjectName("projectReferenceSource");
    auto ids = profiles.keys();
    ids.sort();
    // Capture full source identities. A source changing while this dialog is open
    // must not silently retarget the accepted link.
    QHash<QString, ProjectMember> choices;
    for (const auto &backend : ids) {
        const auto kind = original.kind == MemberKind::Session     ? NodeKind::Session
                          : original.kind == MemberKind::Directory ? NodeKind::Folder
                                                                   : NodeKind::Server;
        choices[backend] =
            userProjects->reference(kind, backend, original.path, original.thread, original.title);
        source->addItem(choices[backend].label.caption(model->showsBackendType()), backend);
        source->setItemData(source->count() - 1, choices[backend].details + "\nSource: " + backend,
                            Qt::ToolTipRole);
    }
    source->setCurrentIndex(source->findData(original.backend));
    form->addRow("Source:", source);
    auto *target = new QLineEdit(
        original.kind == MemberKind::Session ? original.thread : original.path, &dialog);
    target->setObjectName("projectReferenceTarget");
    if (original.kind != MemberKind::Configuration)
        form->addRow(original.kind == MemberKind::Session ? "Session ID:" : "Absolute directory:",
                     target);
    else
        target->hide();
    layout->addLayout(form);
    auto *feedback = new QLabel;
    feedback->setWordWrap(true);
    layout->addWidget(feedback);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto backend = source->currentData().toString();
        if (!choices.contains(backend) || !profiles.contains(backend) ||
            choices[backend].source != sessionSourceIdentity(profiles[backend])) {
            feedback->setText("The selected source changed or is unavailable. Reopen this dialog.");
            return;
        }
        auto replacement = choices[backend];
        if (original.kind == MemberKind::Session)
            replacement.thread = target->text().trimmed();
        if (original.kind == MemberKind::Directory)
            replacement.path = QDir::cleanPath(target->text().trimmed());
        try {
            userProjects->replaceMember(id, replacement);
            dialog.accept();
        } catch (const std::exception &e) {
            feedback->setText(QString::fromUtf8(e.what()));
        }
    });
    dialog.resize(640, 240);
    dialog.exec();
}
} // namespace Archcodex
