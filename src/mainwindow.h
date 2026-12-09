#pragma once

#include "vault.h"
#include "entrygroups.h"
#include <QMainWindow>

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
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
    enum class Section { Home, Favorites, Groups };
    void navigate(Section section);
    void setSection(Section section);
    void setBulkSelection(bool enabled);
    void removeSelected();
    QWidget *buildLogin(QToolButton *loginHelp);
    QWidget *buildBrowser(QToolButton *vaultHelp);
    QWidget *buildSettingsPage(QWidget *browser);
    QWidget *buildHelpPage(QToolButton *loginHelp, QToolButton *vaultHelp);
    QWidget *buildListPage();
    QWidget *buildGroupsPage();
    void showGroups(QUuid preferred = {});
    void showCollection(const QUuid &group = {}, bool favorites = false);
    void nameGroup(const QUuid &id);
    void deleteGroup(const QUuid &id);
    void chooseMembers();
    void closeMemberPicker();
    QWidget *buildEntryPage();
    void setMode(bool create);
    void browse();
    void unlock();
    void closeVault();
    void reloadList(const QUuid &preferred = {});
    void filterList();
    void toggleFavorite(QListWidgetItem *item);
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
    Section section_ = Section::Home;
    QToolButton *homeButton_;
    QToolButton *favoritesButton_;
    QToolButton *groupsButton_;
    QWidget *groupsPage_;
    QListWidget *groupList_;
    QLabel *emptyGroups_;
    QLabel *collectionHeading_;
    QPushButton *addEntry_;
    QWidget *homeActions_;
    bool bulkSelecting_ = false;
    QPushButton *selectEntries_;
    QPushButton *deleteSelected_;
    QListWidget *bulkList_;
    QWidget *groupActions_;
    QWidget *memberPicker_ = nullptr;
    QMap<QUuid, EntryGroup> groups_;
    QUuid activeGroup_;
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

