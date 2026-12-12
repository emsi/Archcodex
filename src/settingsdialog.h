// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QDialog>

class QCheckBox;
class QLineEdit;
class QLabel;
class KActionCollection;
namespace Archcodex {
class Commands;
class SettingsDialog : public QDialog {
    Q_OBJECT
  public:
    SettingsDialog(bool hideUnsaved, bool showAllMyCodexSessions,
                   const QString &localExecutable = {}, QWidget *parent = nullptr,
                   Commands *commands = nullptr, bool restoreOpened = true,
                   bool notificationsEnabled = true, bool checkUpdatesOnStartup = true,
                   bool showBackendType = false);
  signals:
    void settingsApplied(bool hideUnsaved, bool showAllMyCodexSessions,
                         const QString &localExecutable, bool restoreOpened,
                         bool notificationsEnabled, bool checkUpdatesOnStartup,
                         bool showBackendType);

  private:
    QCheckBox *hideUnsaved, *showAllMyCodexSessions, *restoreOpened, *notificationsEnabled;
    QCheckBox *checkUpdatesOnStartup;
    QCheckBox *showBackendType;
    QLineEdit *localCodex;
    QLabel *validation;
    Commands *commands;
    KActionCollection *shortcutDraft = nullptr;
    bool apply();
};
} // namespace Archcodex
