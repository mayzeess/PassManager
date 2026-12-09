#include "mainwindow.h"
#include "appsettings.h"
#include "clipboard.h"
#include "entrydialog.h"
#include "fieldreveal.h"
#include <QApplication>
#include <QBrush>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QShowEvent>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTextBrowser>
#include <QTextDocument>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>

namespace pv {
namespace {

class LoginTitle final : public QLabel {
public:
    LoginTitle() : QLabel(QStringLiteral("pass manager")) {
        setObjectName("loginTitle");
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QLabel::resizeEvent(event);
        QLinearGradient gradient(0, 0, width(), 0);
        gradient.setColorAt(0, QColor("#fd549d"));
        gradient.setColorAt(0.5, QColor("#9c52b8"));
        gradient.setColorAt(1, QColor("#25a2c5"));
        auto colors = palette();
        colors.setBrush(QPalette::WindowText, QBrush(gradient));
        setPalette(colors);
    }
};

class VaultHeader final : public QWidget {
public:
    VaultHeader(QHBoxLayout *identity, QHBoxLayout *actions)
        : row_(new QBoxLayout(QBoxLayout::LeftToRight, this)) {
        row_->setContentsMargins(0, 0, 0, 0);
        row_->setSpacing(10);
        row_->addLayout(identity, 1);
        row_->addLayout(actions);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }

protected:
    bool event(QEvent *event) override {
        if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest) {
            const int oneRowWidth = row_->itemAt(0)->sizeHint().width() + row_->spacing()
                                  + row_->itemAt(1)->sizeHint().width();
            const auto direction = width() < oneRowWidth ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
            if (row_->direction() != direction)
                row_->setDirection(direction);
        }
        return QWidget::event(event);
    }

private:
    QBoxLayout *row_;
};

class FieldCopyMenu final : public QMenu {
public:
    explicit FieldCopyMenu(QToolButton *button) : QMenu(button), button_(button) {}

protected:
    void showEvent(QShowEvent *event) override {
        QMenu::showEvent(event);
        const int above = button_->mapToGlobal(QPoint()).y() - height() - 4;
        if (above >= button_->screen()->availableGeometry().top())
            move(x(), above);
    }

private:
    QToolButton *button_;
};

QLabel *label(const QString &text, const char *role = nullptr) {
    auto *widget = new QLabel(text);
    widget->setTextFormat(Qt::PlainText);
    if (role) widget->setProperty("role", QString::fromLatin1(role));
    return widget;
}

QLabel *catLogo(int size, const QString &description) {
    auto *logo = new QLabel;
    logo->setObjectName("catLogo");
    logo->setAccessibleName(description);
    logo->setFixedSize(size, size);
    return logo;
}

QPushButton *button(const QString &text, const char *id, bool primary = false) {
    auto *widget = new QPushButton(text);
    widget->setObjectName(QString::fromLatin1(id));
    if (primary) widget->setProperty("primary", true);
    return widget;
}

QToolButton *helpButton(const char *id) {
    auto *help = new QToolButton;
    help->setObjectName(QString::fromLatin1(id));
    help->setText(QStringLiteral("?"));
    help->setToolButtonStyle(Qt::ToolButtonTextOnly);
    help->setAccessibleName(QStringLiteral("Инструкция"));
    help->setToolTip(help->accessibleName());
    help->setFocusPolicy(Qt::StrongFocus);
    help->setFixedSize(40, 40);
    return help;
}

QVBoxLayout *centeredPageLayout(QWidget *page) {
    auto *outer = new QHBoxLayout(page);
    outer->setContentsMargins(18, 14, 18, 18);
    outer->setSpacing(0);
    auto *body = new QWidget;
    body->setMaximumWidth(740);
    outer->addStretch();
    outer->addWidget(body, 1);
    outer->addStretch();
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);
    return layout;
}

QLineEdit *passwordInput(const char *id) {
    auto *edit = new QLineEdit;
    edit->setObjectName(QString::fromLatin1(id));
    edit->setEchoMode(QLineEdit::Password);
    edit->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
    return edit;
}

void addLabeled(QVBoxLayout *layout, const QString &name, QWidget *input) {
    auto *description = label(name);
    description->setBuddy(input);
    layout->addWidget(description);
    layout->addWidget(input);
}

bool confirmVaultCreation(QWidget *parent) {
    QMessageBox prompt(QMessageBox::Warning, QStringLiteral("Создание хранилища"),
                       QStringLiteral("Сохраните мастер-пароль в надёжном месте.\n\n"
                                      "Он понадобится, чтобы открыть хранилище. Если вы забудете пароль, "
                                      "восстановить доступ к записям не получится."),
                       QMessageBox::Yes | QMessageBox::Cancel, parent);
    prompt.button(QMessageBox::Yes)->setText(QStringLiteral("Создать хранилище"));
    prompt.button(QMessageBox::Cancel)->setText(QStringLiteral("Отмена"));
    prompt.setDefaultButton(QMessageBox::Cancel);
    prompt.setEscapeButton(QMessageBox::Cancel);
    return prompt.exec() == QMessageBox::Yes;
}

} // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("pass manager"));
    resize(940, 620);
    setMinimumSize(640, 450);
    lastPath_ = QSettings().value(QStringLiteral("vault/lastPath")).toString();
    pages_ = new QStackedWidget;
    auto *loginHelp = helpButton("loginHelp");
    auto *vaultHelp = helpButton("vaultHelp");
    pages_->addWidget(buildLogin(loginHelp));
    auto *browser = buildBrowser(vaultHelp);
    pages_->addWidget(browser);
    pages_->addWidget(buildSettingsPage(browser));
    pages_->addWidget(buildHelpPage(loginHelp, vaultHelp));
    setCentralWidget(pages_);
    statusBar()->setSizeGripEnabled(false);
    statusBar()->hide();
    setMode(lastPath_.isEmpty());
}

QWidget *MainWindow::buildLogin(QToolButton *loginHelp) {
    auto *page = new QWidget;
    auto *outer = new QHBoxLayout(page);
    outer->setContentsMargins(18, 16, 18, 16);
    outer->setSpacing(0);
    outer->addWidget(loginHelp, 0, Qt::AlignBottom);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    outer->addWidget(scroll, 1);
    outer->addSpacing(loginHelp->width());
    auto *content = new QWidget;
    auto *center = new QGridLayout(content);
    center->setContentsMargins(0, 0, 0, 0);
    center->setSpacing(0);
    center->setColumnStretch(0, 1);
    center->setColumnStretch(2, 1);
    center->setRowStretch(0, 1);
    center->setRowStretch(2, 1);
    auto *brandLayout = new QVBoxLayout;
    brandLayout->setContentsMargins(0, 0, 0, 12);
    brandLayout->setSpacing(3);
    brandLayout->addStretch();
    auto *logo = catLogo(108, QStringLiteral("Котик с замком"));
    logo->setMinimumHeight(32);
    brandLayout->addWidget(logo, 1, Qt::AlignHCenter);
    brandLayout->addWidget(new LoginTitle, 0, Qt::AlignCenter);
    brandLayout->addStretch();
    center->addLayout(brandLayout, 0, 1);
    auto *card = new QFrame;
    card->setObjectName("loginCard");
    card->setMaximumWidth(490);
    card->setMinimumWidth(420);
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(26, 22, 26, 24);
    layout->setSpacing(8);
    auto *modeRow = new QHBoxLayout;
    openMode_ = button(QStringLiteral("Открыть"), "modeOpen");
    createMode_ = button(QStringLiteral("Создать"), "modeCreate");
    auto *group = new QButtonGroup(card);
    for (auto *b : {openMode_, createMode_}) {
        b->setCheckable(true);
        group->addButton(b);
        modeRow->addWidget(b);
    }
    layout->addLayout(modeRow);
    layout->addSpacing(5);
    auto *fileRow = new QHBoxLayout;
    pathEdit_ = new QLineEdit;
    pathEdit_->setObjectName("vaultPath");
    pathEdit_->setAccessibleName(QStringLiteral("Файл хранилища"));
    pathEdit_->setPlaceholderText(QStringLiteral("Выберите файл .vault"));
    auto *fileLabel = label(QStringLiteral("Файл хранилища"));
    fileLabel->setBuddy(pathEdit_);
    layout->addWidget(fileLabel);
    fileRow->addWidget(pathEdit_, 1);
    auto *choose = button(QStringLiteral("Обзор…"), "browseFile");
    fileRow->addWidget(choose);
    layout->addLayout(fileRow);
    password_ = passwordInput("masterPassword");
    addLabeled(layout, QStringLiteral("Мастер-пароль"), password_);
    confirmLabel_ = label(QStringLiteral("Повторите мастер-пароль"));
    confirmation_ = passwordInput("confirmPassword");
    confirmLabel_->setBuddy(confirmation_);
    layout->addWidget(confirmLabel_);
    layout->addWidget(confirmation_);
    authError_ = label({});
    authError_->setObjectName("authError");
    authError_->setWordWrap(true);
    authError_->hide();
    layout->addWidget(authError_);
    submit_ = button({}, "submitAuth", true);
    layout->addSpacing(4);
    layout->addWidget(submit_);
    // The center column measures wrapped errors at the actual width of the card.
    center->addWidget(card, 1, 1);
    scroll->setWidget(content);
    scroll->viewport()->setAutoFillBackground(false);
    content->setAutoFillBackground(false);
    connect(openMode_, &QPushButton::clicked, this, [this] { setMode(false); });
    connect(createMode_, &QPushButton::clicked, this, [this] { setMode(true); });
    connect(choose, &QPushButton::clicked, this, &MainWindow::browse);
    connect(submit_, &QPushButton::clicked, this, &MainWindow::unlock);
    connect(password_, &QLineEdit::returnPressed, this, [this] {
        if (creating_) confirmation_->setFocus(); else unlock();
    });
    connect(confirmation_, &QLineEdit::returnPressed, this, &MainWindow::unlock);
    return page;
}

void MainWindow::setMode(bool create) {
    creating_ = create;
    openMode_->setChecked(!create);
    createMode_->setChecked(create);
    confirmLabel_->setVisible(create);
    confirmation_->setVisible(create);
    password_->setText({});
    confirmation_->setText({});
    authError_->hide();
    submit_->setText(create ? QStringLiteral("Создать хранилище") : QStringLiteral("Открыть хранилище"));
    password_->setPlaceholderText(create ? QStringLiteral("Главный мастер-пароль") : QString());
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const auto folder = QDir(documents).exists() ? QDir(documents) : QDir::home();
    pathEdit_->setText(QDir::toNativeSeparators(create ? folder.filePath(QStringLiteral("pass.vault")) : lastPath_));
    pathEdit_->setCursorPosition(0);
    password_->setFocus();
}

void MainWindow::browse() {
    const auto filter = QStringLiteral("Хранилище (*.vault);;Все файлы (*)");
    QString path;
    if (creating_) {
        QFileDialog dialog(this, QStringLiteral("Новый файл хранилища"), pathEdit_->text(), filter);
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(QStringLiteral("vault"));
        dialog.setOption(QFileDialog::DontConfirmOverwrite);
        if (dialog.exec() == QDialog::Accepted) path = dialog.selectedFiles().value(0);
    } else {
        path = QFileDialog::getOpenFileName(this, QStringLiteral("Открыть хранилище"), pathEdit_->text(), filter);
    }
    if (!path.isEmpty()) {
        pathEdit_->setText(QDir::toNativeSeparators(path));
        password_->setFocus();
    }
}

void MainWindow::unlock() {
    authError_->hide();
    if (creating_ && password_->text() != confirmation_->text()) {
        authError_->setText(QStringLiteral("Введённые мастер-пароли различаются."));
        authError_->show();
        confirmation_->selectAll();
        confirmation_->setFocus();
        return;
    }
    try {
        const Secret password(password_->text().toUtf8());
        const auto file = QDir::fromNativeSeparators(pathEdit_->text());
        if (creating_) {
            Vault::validateCreation(file, password);
            if (!confirmVaultCreation(this)) return;
        }
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const auto restoreCursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
        vault_ = creating_ ? Vault::create(file, password) : Vault::open(file, password);
    } catch (const Error &e) {
        authError_->setText(e.message);
        authError_->show();
        password_->selectAll();
        password_->setFocus();
        return;
    }
    password_->setText({});
    confirmation_->setText({});
    lastPath_ = vault_->path();
    QSettings().setValue(QStringLiteral("vault/lastPath"), lastPath_);
    fileLabel_->setText(QFileInfo(lastPath_).fileName());
    fileLabel_->setAccessibleDescription(QDir::toNativeSeparators(lastPath_));
    pages_->setCurrentIndex(1);
    statusBar()->show();
    reloadList();
    showList();
}

QWidget *MainWindow::buildBrowser(QToolButton *vaultHelp) {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 14, 18, 0);
    layout->setSpacing(12);
    auto *identity = new QHBoxLayout;
    identity->setSpacing(8);
    identity->addWidget(catLogo(40, QStringLiteral("Пароли")), 0, Qt::AlignVCenter);
    fileLabel_ = label({}, "muted");
    fileLabel_->setObjectName("vaultFileName");
    fileLabel_->setMinimumWidth(1);
    identity->addWidget(fileLabel_, 0, Qt::AlignVCenter);
    search_ = new QLineEdit;
    search_->setObjectName("entrySearch");
    search_->setPlaceholderText(QStringLiteral("Поиск по названию записи"));
    search_->setAccessibleName(search_->placeholderText());
    search_->setClearButtonEnabled(true);
    search_->setMinimumWidth(100);
    auto searchSize = search_->sizePolicy();
    searchSize.setRetainSizeWhenHidden(true);
    search_->setSizePolicy(searchSize);
    identity->addWidget(search_, 1);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch();
    auto *backupButton = button(QStringLiteral("Сохранить резервную копию"), "backupVault");
    auto *close = button(QStringLiteral("Закрыть хранилище"), "closeVault");
    actions->addWidget(backupButton);
    actions->addWidget(close);
    layout->addWidget(new VaultHeader(identity, actions));
    browserPages_ = new QStackedWidget;
    browserPages_->setMaximumWidth(740);
    listPage_ = buildListPage();
    entryPage_ = buildEntryPage();
    browserPages_->addWidget(listPage_);
    browserPages_->addWidget(entryPage_);
    settingsButton_ = new QToolButton;
    settingsButton_->setObjectName("openSettings");
    settingsButton_->setText(QStringLiteral("Настройки"));
    settingsButton_->setAccessibleName(settingsButton_->text());
    settingsButton_->setToolTip(settingsButton_->text());
    settingsButton_->setFocusPolicy(Qt::StrongFocus);
    settingsButton_->setIcon(QIcon(QStringLiteral(":/theme/settings.png")));
    settingsButton_->setIconSize(QSize(24, 24));
    settingsButton_->setFixedSize(40, 40);
    auto *corner = new QVBoxLayout;
    corner->setContentsMargins(0, 0, 0, 8);
    corner->setSpacing(8);
    corner->addStretch();
    corner->addWidget(vaultHelp);
    corner->addWidget(settingsButton_);
    auto *center = new QHBoxLayout;
    center->setSpacing(0);
    const int gutterGap = 10;
    center->addLayout(corner);
    center->addSpacing(gutterGap);
    center->addStretch();
    center->addWidget(browserPages_, 1);
    center->addStretch();
    // Match the left gutter so the records stay centered at every window width.
    center->addSpacing(settingsButton_->width() + gutterGap);
    layout->addLayout(center, 1);
    connect(search_, &QLineEdit::textChanged, this, &MainWindow::filterList);
    connect(browserPages_, &QStackedWidget::currentChanged, this, [this] {
        search_->setVisible(browserPages_->currentWidget() == listPage_);
    });
    connect(close, &QPushButton::clicked, this, &MainWindow::closeVault);
    connect(backupButton, &QPushButton::clicked, this, &MainWindow::backup);
    return page;
}

QWidget *MainWindow::buildSettingsPage(QWidget *browser) {
    auto *page = new QWidget;
    page->setObjectName("settingsPage");
    auto *layout = centeredPageLayout(page);
    auto *back = button(QStringLiteral("← Назад"), "backFromSettings");
    layout->addWidget(back, 0, Qt::AlignLeft);
    layout->addWidget(label(QStringLiteral("Настройки"), "heading"));
    auto *card = new QFrame;
    card->setObjectName("settingsCard");
    auto *options = new QVBoxLayout(card);
    options->setContentsMargins(18, 16, 18, 16);
    options->setSpacing(6);
    auto *confirm = new QCheckBox(QStringLiteral("Запрашивать подтверждение перед показом поля"));
    confirm->setObjectName("confirmBeforeReveal");
    options->addWidget(confirm);
    auto *hint = label(QStringLiteral("Действует при просмотре и редактировании записей."), "muted");
    hint->setWordWrap(true);
    confirm->ensurePolished();
    const auto *style = confirm->style();
    hint->setIndent(style->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, confirm)
                    + style->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, nullptr, confirm));
    options->addWidget(hint);
    auto *error = label(QStringLiteral("Не удалось сохранить настройку для следующего запуска."));
    error->setObjectName("settingsError");
    error->setWordWrap(true);
    error->hide();
    options->addWidget(error);
    layout->addWidget(card);
    layout->addStretch();
    page->setFocusProxy(back);

    connect(settingsButton_, &QToolButton::clicked, page, [this, page, confirm, error] {
        confirm->setChecked(settings::confirmBeforeReveal());
        error->hide();
        pages_->setCurrentWidget(page);
        statusBar()->hide();
        page->setFocus();
    });
    connect(confirm, &QCheckBox::clicked, page, [error](bool checked) {
        error->setVisible(!settings::saveConfirmBeforeReveal(checked));
    });
    connect(back, &QPushButton::clicked, page, [this, browser] {
        pages_->setCurrentWidget(browser);
        statusBar()->show();
        settingsButton_->setFocus();
    });
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), page);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, back, &QPushButton::click);
    return page;
}

QWidget *MainWindow::buildHelpPage(QToolButton *loginHelp, QToolButton *vaultHelp) {
    auto *page = new QWidget;
    page->setObjectName("helpPage");
    auto *layout = centeredPageLayout(page);
    auto *back = button(QStringLiteral("← Назад"), "backFromHelp");
    layout->addWidget(back, 0, Qt::AlignLeft);
    layout->addWidget(label(QStringLiteral("Инструкция"), "heading"));
    auto *guide = new QTextBrowser;
    guide->setObjectName("helpText");
    guide->setAccessibleName(QStringLiteral("Как пользоваться pass manager"));
    guide->setOpenLinks(false);
    guide->setSource(QUrl(QStringLiteral("qrc:/help_ru.md")), QTextDocument::MarkdownResource);
    guide->document()->setDocumentMargin(16);
    layout->addWidget(guide, 1);

    const auto openHelp = [this, page, guide] {
        pages_->setCurrentWidget(page);
        statusBar()->hide();
        guide->verticalScrollBar()->setValue(0);
        guide->setFocus();
    };
    connect(loginHelp, &QToolButton::clicked, page, openHelp);
    connect(vaultHelp, &QToolButton::clicked, page, openHelp);
    connect(back, &QPushButton::clicked, page, [this, loginHelp, vaultHelp] {
        const bool unlocked = vault_ != nullptr;
        pages_->setCurrentIndex(unlocked ? 1 : 0);
        statusBar()->setVisible(unlocked);
        (unlocked ? vaultHelp : loginHelp)->setFocus();
    });
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), page);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, back, &QPushButton::click);
    return page;
}

QWidget *MainWindow::buildListPage() {
    auto *page = new QFrame;
    page->setObjectName("listCard");
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    auto *add = button(QStringLiteral("+ Добавить запись"), "addEntry", true);
    layout->addWidget(add, 0, Qt::AlignHCenter);
    page->setFocusProxy(add);
    list_ = new QListWidget;
    list_->setObjectName("entryList");
    list_->setAccessibleName(QStringLiteral("Список записей"));
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    list_->setTextElideMode(Qt::ElideRight);
    layout->addWidget(list_, 1);
    emptyList_ = label({}, "subheading");
    emptyList_->setObjectName("emptyEntryList");
    emptyList_->setAlignment(Qt::AlignCenter);
    layout->addWidget(emptyList_, 1);
    quickCopy_ = new QToolButton;
    quickCopy_->setObjectName("quickCopy");
    quickCopy_->setText(QStringLiteral("Скопировать поле"));
    quickCopy_->setPopupMode(QToolButton::InstantPopup);
    quickCopy_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *menu = new FieldCopyMenu(quickCopy_);
    quickCopy_->setMenu(menu);
    layout->addWidget(quickCopy_);
    connect(add, &QPushButton::clicked, this, [this] { edit({}); });
    connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        if (browserPages_->currentWidget() == listPage_)
            openEntry(item->data(Qt::UserRole).toUuid());
    });
    connect(menu, &QMenu::aboutToShow, this, [this, menu] { populateCopyMenu(menu, selectedId()); });
    connect(list_, &QWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        const auto *item = list_->itemAt(point);
        if (!item) return;
        QMenu context(list_);
        populateCopyMenu(&context, item->data(Qt::UserRole).toUuid());
        context.exec(list_->viewport()->mapToGlobal(point));
    });
    return page;
}

QWidget *MainWindow::buildEntryPage() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *back = button(QStringLiteral("← К записям"), "backToList");
    layout->addWidget(back, 0, Qt::AlignLeft);
    page->setFocusProxy(back);
    detail_ = new QScrollArea;
    detail_->setObjectName("details");
    detail_->setWidgetResizable(true);
    layout->addWidget(detail_, 1);
    connect(back, &QPushButton::clicked, this, &MainWindow::showList);
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), page);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, &MainWindow::showList);
    return page;
}

QUuid MainWindow::selectedId() const {
    return list_->currentItem() ? list_->currentItem()->data(Qt::UserRole).toUuid() : QUuid();
}

void MainWindow::reloadList(const QUuid &preferred) {
    list_->clear();
    int selected = 0;
    for (const auto &entry : vault_->entries()) {
        auto *item = new QListWidgetItem(entry.title, list_);
        item->setTextAlignment(Qt::AlignCenter);
        item->setData(Qt::UserRole, entry.id);
        if (entry.id == preferred) selected = list_->row(item);
    }
    if (list_->count()) list_->setCurrentRow(selected);
    filterList();
}

void MainWindow::filterList() {
    const QString query = search_->text();
    QListWidgetItem *firstMatch = nullptr;
    for (int i = 0; i < list_->count(); ++i) {
        auto *item = list_->item(i);
        const bool hidden = !item->text().contains(query, Qt::CaseInsensitive);
        if (item->isHidden() != hidden) item->setHidden(hidden);
        if (!hidden && !firstMatch) firstMatch = item;
    }

    if (!list_->currentItem() || list_->currentItem()->isHidden())
        list_->setCurrentItem(firstMatch);
    const bool hasMatches = firstMatch != nullptr;
    if (!hasMatches) {
        emptyList_->setText(list_->count() ? QStringLiteral("Ничего не найдено")
                                           : QStringLiteral("Добавьте первую запись"));
    }
    list_->setVisible(hasMatches);
    emptyList_->setVisible(!hasMatches);
    quickCopy_->setEnabled(hasMatches);
}

void MainWindow::clearEntry() {
    if (auto *previous = detail_->takeWidget()) {
        previous->hide();
        previous->deleteLater();
    }
}

void MainWindow::showList() {
    clearEntry();
    browserPages_->setCurrentWidget(listPage_);
    if (list_->currentItem()) list_->setFocus();
    else if (!search_->text().isEmpty()) search_->setFocus();
    else listPage_->setFocus();
}

void MainWindow::openEntry(const QUuid &id) {
    const auto &entry = vault_->entry(id);
    auto *content = new QWidget;
    content->setObjectName("detailBody");
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(12);
    auto *heading = label(entry.title, "subheading");
    heading->setWordWrap(true);
    layout->addWidget(heading);
    auto *commands = new QHBoxLayout;
    auto *editButton = button(QStringLiteral("Изменить"), "editEntry");
    auto *deleteButton = button(QStringLiteral("Удалить"), "deleteEntry");
    commands->addWidget(editButton);
    commands->addWidget(deleteButton);
    commands->addStretch();
    layout->addLayout(commands);
    connect(editButton, &QPushButton::clicked, this, [this, id] { edit(id); });
    connect(deleteButton, &QPushButton::clicked, this, [this, id] { removeEntry(id); });
    for (const auto &field : entry.fields) {
        auto *frame = new QFrame;
        frame->setObjectName("fieldCard");
        auto *box = new QVBoxLayout(frame);
        box->setContentsMargins(12, 9, 12, 11);
        auto *name = label(field.name, "field");
        name->setWordWrap(true);
        box->addWidget(name);
        auto *value = label(QStringLiteral("••••••••"));
        value->setObjectName("fieldValue");
        value->setWordWrap(true);
        value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        box->addWidget(value);
        auto *actions = new QHBoxLayout;
        auto *show = button(QStringLiteral("Показать"), "toggleField");
        show->setCheckable(true);
        auto *copyButton = button(QStringLiteral("Скопировать"), "copyField");
        actions->addWidget(show);
        actions->addWidget(copyButton);
        actions->addStretch();
        box->addLayout(actions);
        const auto fieldId = field.id;
        connect(copyButton, &QPushButton::clicked, this, [this, id, fieldId] { copy(id, fieldId); });
        connect(show, &QPushButton::toggled, this, [this, id, fieldId, value, show](bool visible) {
            if (visible) {
                if (!confirmFieldReveal(this)) {
                    show->setChecked(false);
                    return;
                }
                try {
                    const auto secret = vault_->readField(id, fieldId);
                    value->setText(secret.toText());
                    show->setText(QStringLiteral("Скрыть"));
                } catch (const Error &e) {
                    show->setChecked(false);
                    reportError(e);
                }
            } else {
                value->setText(QStringLiteral("••••••••"));
                show->setText(QStringLiteral("Показать"));
            }
        });
        layout->addWidget(frame);
    }
    layout->addStretch();
    detail_->setWidget(content);
    browserPages_->setCurrentWidget(entryPage_);
    entryPage_->setFocus();
}

void MainWindow::populateCopyMenu(QMenu *menu, const QUuid &id) {
    menu->clear();
    if (!vault_ || id.isNull()) return;
    menu->setToolTipsVisible(true);
    const int available = quickCopy_->screen()->availableGeometry().width() - 4;
    int menuWidth = qMin(360, available);
    if (menu == quickCopy_->menu()) {
        menuWidth = qMin(quickCopy_->width(), available);
        menu->setFixedWidth(menuWidth);
    }
    const int textWidth = qMax(1, menuWidth - 48);
    const auto &entry = vault_->entry(id);
    auto *heading = new QWidgetAction(menu);
    auto *caption = label({}, "copyTitle");
    heading->setDefaultWidget(caption);
    heading->setEnabled(false);
    menu->addAction(heading);
    caption->ensurePolished();
    caption->setAccessibleName(entry.title);
    caption->setText(caption->fontMetrics().elidedText(entry.title, Qt::ElideMiddle, textWidth));
    for (const auto &field : entry.fields) {
        QString name = menu->fontMetrics().elidedText(field.name, Qt::ElideRight, textWidth);
        const bool shortened = name != field.name;
        name.replace('&', QStringLiteral("&&"));
        auto *action = menu->addAction(name);
        if (shortened) action->setToolTip(QStringLiteral("<qt>%1</qt>").arg(field.name.toHtmlEscaped()));
        connect(action, &QAction::triggered, this, [this, id, fieldId = field.id] { copy(id, fieldId); });
    }
}

void MainWindow::copy(const QUuid &id, const QUuid &fieldId) {
    try {
        copySecret(vault_->readField(id, fieldId), this);
        statusBar()->showMessage(QStringLiteral("Значение скопировано"), 2500);
    } catch (const Error &e) { reportError(e); }
}

void MainWindow::edit(const QUuid &id) {
    clearEntry();
    auto *form = new EntryDialog(*vault_, id, browserPages_);
    editor_ = form;
    browserPages_->addWidget(form);
    browserPages_->setCurrentWidget(form);
    form->setFocus();
    connect(form, &QDialog::finished, this, [this, form, id](int result) {
        if (result == QDialog::Accepted) {
            reloadList(form->savedId());
            statusBar()->showMessage(QStringLiteral("Запись сохранена"), 2500);
        }
        if (id.isNull()) showList();
        else openEntry(id);
        browserPages_->removeWidget(form);
        form->deleteLater();
        editor_ = nullptr;
    });
}

void MainWindow::removeEntry(const QUuid &id) {
    QMessageBox confirm(QMessageBox::Question, QStringLiteral("Удалить запись"),
                        QStringLiteral("Удалить запись «%1» из рабочего файла?").arg(vault_->entry(id).title),
                        QMessageBox::Yes | QMessageBox::Cancel, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setDefaultButton(QMessageBox::Cancel);
    if (confirm.exec() != QMessageBox::Yes) return;
    try {
        vault_->removeEntry(id);
        reloadList();
        showList();
        statusBar()->showMessage(QStringLiteral("Запись удалена"), 2500);
    } catch (const Error &e) { reportError(e); }
}

void MainWindow::backup() {
    const QFileInfo source(vault_->path());
    const auto suggested = source.dir().filePath(source.completeBaseName() + QStringLiteral("-копия.vault"));
    QFileDialog dialog(this, QStringLiteral("Сохранить резервную копию"), suggested, QStringLiteral("Хранилище (*.vault)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("vault"));
    dialog.setOption(QFileDialog::DontConfirmOverwrite);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto target = dialog.selectedFiles().value(0);
    const bool exists = QFileInfo::exists(target);
    if (exists && QMessageBox::question(this, QStringLiteral("Обновить копию"),
            QStringLiteral("Заменить выбранный файл текущей сохранённой копией?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    try {
        vault_->backup(target, exists);
        statusBar()->showMessage(QStringLiteral("Резервная копия сохранена"), 4000);
    } catch (const Error &e) { reportError(e); }
}

void MainWindow::closeVault() {
    pages_->setCurrentIndex(0);
    delete editor_;
    editor_ = nullptr;
    quickCopy_->menu()->clear();
    list_->clear();
    search_->setText({});
    delete detail_->takeWidget();
    fileLabel_->clear();
    vault_.reset();
    statusBar()->clearMessage();
    statusBar()->hide();
    setMode(false);
}

void MainWindow::reportError(const Error &e) {
    QMessageBox::warning(this, QStringLiteral("pass manager"), e.message);
}

} // namespace pv

