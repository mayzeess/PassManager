#pragma once

#include "vault.h"
#include <QMainWindow>

class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QToolButton;

namespace pv {

class EntryDialog;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget *parent = nullptr);

private:
    QWidget *buildLogin(QToolButton *loginHelp);
    QWidget *buildBrowser(QToolButton *vaultHelp);
    QWidget *buildSettingsPage(QWidget *browser);
    QWidget *buildHelpPage(QToolButton *loginHelp, QToolButton *vaultHelp);
    QWidget *buildListPage();
    QWidget *buildEntryPage();
    void setMode(bool create);
    void browse();
    void unlock();
    void closeVault();
    void reloadList(const QUuid &preferred = {});
    void filterList();
    QUuid selectedId() const;
    void showList();
    void openEntry(const QUuid &id);
    void clearEntry();
    void edit(const QUuid &id);
    void removeEntry(const QUuid &id);
    void populateCopyMenu(QMenu *menu, const QUuid &id);
    void copy(const QUuid &entryId, const QUuid &fieldId);
    void backup();
    void reportError(const Error &error);

    std::unique_ptr<Vault> vault_;
    QStackedWidget *pages_;
    QString lastPath_;
    bool creating_ = false;
    QPushButton *openMode_;
    QPushButton *createMode_;
    QLineEdit *pathEdit_;
    QLineEdit *password_;
    QLabel *confirmLabel_;
    QLineEdit *confirmation_;
    QPushButton *submit_;
    QLabel *authError_;
    QToolButton *settingsButton_;
    QStackedWidget *browserPages_;
    QWidget *listPage_;
    QWidget *entryPage_;
    EntryDialog *editor_ = nullptr;
    QLineEdit *search_;
    QLabel *emptyList_;
    QListWidget *list_;
    QToolButton *quickCopy_;
    QScrollArea *detail_;
    QLabel *fileLabel_;
};

void applyAppearance();
}

