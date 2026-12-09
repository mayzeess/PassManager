#include "mainwindow.h"
#include "appearance.h"
#include "appsettings.h"
#include "clipboard.h"
#include "entrydialog.h"
#include "fieldreveal.h"
#include <QApplication>
#include <QBrush>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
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
#include <QStyleOptionButton>
#include <QStyledItemDelegate>
#include <QTextBrowser>
#include <QTextDocument>
#include <QToolButton>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <functional>
#include <utility>

namespace pv {
namespace {

constexpr int favoriteRole = Qt::UserRole + 1;
constexpr int starHitWidth = 36;

QString favoriteAction(bool marked) {
    return marked ? QStringLiteral("Убрать из избранного") : QStringLiteral("Добавить в избранное");
}

QString favoriteKey(const QUuid &id) {
    return QStringLiteral("favorites/") + id.toString(QUuid::WithoutBraces);
}

QRect starRect(const QRect &row) {
    return QRect(row.right() - starHitWidth - 3, row.top(), starHitWidth, row.height());
}

const QPolygonF &starShape() {
    static const QPolygonF shape{QVector<QPointF>{
        {0, -8}, {2.4, -2.6}, {8.2, -2.3}, {3.7, 1.6}, {5, 7.4},
        {0, 4.4}, {-5, 7.4}, {-3.7, 1.6}, {-8.2, -2.3}, {-2.4, -2.6}}};
    return shape;
}

class CollectionButton final : public QToolButton {
public:
    enum Symbol { House, Star, Lines };
    explicit CollectionButton(Symbol symbol) : symbol_(symbol) {
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setFixedSize(40, 40);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        QToolButton::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(QRectF(rect()).center());
        const QColor ink = palette().color(QPalette::Link);
        painter.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (symbol_ == Star) {
            painter.scale(1.17, 1.17);
            painter.translate(-starShape().boundingRect().center());
            painter.setBrush(isChecked() ? QBrush(ink) : QBrush(Qt::NoBrush));
            painter.drawPolygon(starShape());
        } else if (symbol_ == House) {
            painter.drawPolyline(QPolygonF(QVector<QPointF>{{-10, -1}, {0, -9}, {10, -1}}));
            painter.drawPolyline(QPolygonF(QVector<QPointF>{{-7, -3}, {-7, 8}, {-2, 8}, {-2, 2},
                                                            {2, 2}, {2, 8}, {7, 8}, {7, -3}}));
        } else {
            for (int y : {-6, 0, 6}) painter.drawLine(QPointF(-9, y), QPointF(9, y));
        }
    }

private:
    Symbol symbol_;
};

class FavoriteDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override {
        QStyledItemDelegate::paint(painter, option, index);
        const bool marked = index.data(favoriteRole).toBool();
        const QColor color = option.palette.color(marked ? QPalette::Link : QPalette::PlaceholderText);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(starRect(option.rect).center());
        painter->setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(marked ? QBrush(color) : QBrush(Qt::NoBrush));
        painter->drawPolygon(starShape());
        painter->restore();
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option, const QModelIndex &index) override {
        if (event->type() == QEvent::ToolTip && starRect(option.rect).contains(event->pos())) {
            QToolTip::showText(event->globalPos(), favoriteAction(index.data(favoriteRole).toBool()), view->viewport());
            return true;
        }
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        if (option->rect.width() > 0)
            option->text = option->fontMetrics.elidedText(option->text, Qt::ElideRight,
                                    qMax(1, option->rect.width() - 2 * (starHitWidth + 8)));
    }
};

class FavoriteList final : public QListWidget {
public:
    explicit FavoriteList(std::function<void(QListWidgetItem *)> toggle) : toggle_(std::move(toggle)) {
        setItemDelegate(new FavoriteDelegate(this));
    }

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            pressedStar_ = starAt(event->pos());
            if (pressedStar_.isValid()) { event->accept(); return; }
        }
        QListWidget::mousePressEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && starAt(event->pos()).isValid()) {
            mousePressEvent(event);
            return;
        }
        QListWidget::mouseDoubleClickEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && pressedStar_.isValid()) {
            const QModelIndex pressed = pressedStar_;
            pressedStar_ = QModelIndex();
            if (pressed == starAt(event->pos())) toggle_(item(pressed.row()));
            event->accept();
            return;
        }
        QListWidget::mouseReleaseEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier && currentItem()) {
            if (!event->isAutoRepeat()) toggle_(currentItem());
            event->accept();
            return;
        }
        QListWidget::keyPressEvent(event);
    }

private:
    QModelIndex starAt(const QPoint &point) const {
        const auto index = indexAt(point);
        return index.isValid() && starRect(visualRect(index)).contains(point) ? index : QModelIndex();
    }

    std::function<void(QListWidgetItem *)> toggle_;
    QPersistentModelIndex pressedStar_;
};

class RevealSwitch final : public QCheckBox {
public:
    using QCheckBox::QCheckBox;

protected:
    void paintEvent(QPaintEvent *event) override {
        QCheckBox::paintEvent(event);
        QStyleOptionButton option;
        initStyleOption(&option);
        const QRectF track = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &option, this).adjusted(1, 1, -1, -1);
        const qreal radius = track.height() / 2;
        const bool knobOnRight = isChecked() != (layoutDirection() == Qt::RightToLeft);
        const QPointF knob(knobOnRight ? track.right() - radius : track.left() + radius, track.center().y());
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(isChecked() ? QPalette::Highlight : QPalette::PlaceholderText));
        painter.drawRoundedRect(track, radius, radius);
        painter.setBrush(isChecked() ? palette().color(QPalette::HighlightedText) : QColor(Qt::white));
        painter.drawEllipse(knob, radius - 3, radius - 3);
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
    auto *title = label(QStringLiteral("pass manager"));
    title->setObjectName("loginTitle");
    title->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    brandLayout->addWidget(title, 0, Qt::AlignCenter);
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
    showCollection();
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
    search_->addAction(themedIcon(QStringLiteral(":/theme/search.png")), QLineEdit::LeadingPosition);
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
    homeButton_ = new CollectionButton(CollectionButton::House);
    homeButton_->setObjectName("openHome");
    homeButton_->setAccessibleName(QStringLiteral("Главная"));
    homeButton_->setToolTip(QStringLiteral("Все записи"));
    favoritesButton_ = new CollectionButton(CollectionButton::Star);
    favoritesButton_->setObjectName("openFavorites");
    favoritesButton_->setAccessibleName(QStringLiteral("Избранное"));
    favoritesButton_->setToolTip(QStringLiteral("Показать избранное"));
    groupsButton_ = new CollectionButton(CollectionButton::Lines);
    groupsButton_->setObjectName("openGroups");
    groupsButton_->setAccessibleName(QStringLiteral("Группы"));
    groupsButton_->setToolTip(QStringLiteral("Показать группы"));
    auto *navigation = new QButtonGroup(page);
    for (auto *control : {homeButton_, favoritesButton_, groupsButton_}) navigation->addButton(control);
    setSection(Section::Home);
    listPage_ = buildListPage();
    entryPage_ = buildEntryPage();
    groupsPage_ = buildGroupsPage();
    browserPages_->addWidget(listPage_);
    browserPages_->addWidget(entryPage_);
    browserPages_->addWidget(groupsPage_);
    settingsButton_ = new QToolButton;
    settingsButton_->setObjectName("openSettings");
    settingsButton_->setText(QStringLiteral("Настройки"));
    settingsButton_->setAccessibleName(settingsButton_->text());
    settingsButton_->setToolTip(settingsButton_->text());
    settingsButton_->setFocusPolicy(Qt::StrongFocus);
    settingsButton_->setIcon(themedIcon(QStringLiteral(":/theme/settings.png")));
    settingsButton_->setIconSize(QSize(24, 24));
    settingsButton_->setFixedSize(40, 40);
    auto *corner = new QVBoxLayout;
    corner->setContentsMargins(0, 0, 0, 8);
    corner->setSpacing(8);
    corner->addWidget(homeButton_, 0, Qt::AlignHCenter);
    corner->addWidget(favoritesButton_, 0, Qt::AlignHCenter);
    corner->addWidget(groupsButton_, 0, Qt::AlignHCenter);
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
    connect(homeButton_, &QToolButton::clicked, this, [this] { navigate(Section::Home); });
    connect(favoritesButton_, &QToolButton::clicked, this, [this] { navigate(Section::Favorites); });
    connect(groupsButton_, &QToolButton::clicked, this, [this] { navigate(Section::Groups); });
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
    auto *confirm = new RevealSwitch(QStringLiteral("Запрашивать подтверждение перед показом поля"));
    confirm->setObjectName("confirmBeforeReveal");
    options->addWidget(confirm);
    auto *hint = label(QStringLiteral("Действует при просмотре и редактировании записей."), "muted");
    hint->setWordWrap(true);
    confirm->ensurePolished();
    const auto *style = confirm->style();
    hint->setIndent(style->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, confirm)
                    + style->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, nullptr, confirm));
    options->addWidget(hint);
    options->addSpacing(10);
    auto *themeRow = new QHBoxLayout;
    themeRow->setSpacing(8);
    auto *themeLabel = label(QStringLiteral("Тема"), "settingTitle");
    auto *mode = new QComboBox;
    mode->setObjectName("themeMode");
    mode->setAccessibleName(QStringLiteral("Тема"));
    themeLabel->setBuddy(mode);
    auto *accent = new QComboBox;
    accent->setObjectName("themeAccent");
    accent->setAccessibleName(QStringLiteral("Акцентный цвет"));
    accent->setToolTip(accent->accessibleName());
    themeRow->addWidget(themeLabel);
    themeRow->addStretch();
    themeRow->addWidget(mode);
    themeRow->addWidget(accent);
    options->addLayout(themeRow);
    auto *error = label(QStringLiteral("Не удалось сохранить настройку для следующего запуска."));
    error->setObjectName("settingsError");
    error->setWordWrap(true);
    error->hide();
    options->addWidget(error);
    configureThemeSelectors(mode, accent, error);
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
    addEntry_ = button(QStringLiteral("+ Добавить запись"), "addEntry", true);
    selectEntries_ = button(QStringLiteral("Выбрать"), "selectEntries");
    homeActions_ = new QWidget;
    auto *header = new QGridLayout(homeActions_);
    header->setContentsMargins(0, 0, 0, 0);
    header->setColumnStretch(0, 1);
    header->setColumnStretch(2, 1);
    header->addWidget(addEntry_, 0, 1, Qt::AlignCenter);
    header->addWidget(selectEntries_, 0, 2, Qt::AlignRight);
    layout->addWidget(homeActions_);
    collectionHeading_ = label({}, "subheading");
    collectionHeading_->setAlignment(Qt::AlignCenter);
    collectionHeading_->setTextInteractionFlags(Qt::NoTextInteraction);
    collectionHeading_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    collectionHeading_->hide();
    layout->addWidget(collectionHeading_);
    groupActions_ = new QWidget;
    auto *actions = new QHBoxLayout(groupActions_);
    actions->setContentsMargins(0, 0, 0, 0);
    auto *back = button(QStringLiteral("← К группам"), "backToGroups");
    auto *members = button(QStringLiteral("Выбрать записи"), "chooseGroupMembers", true);
    actions->addWidget(back);
    actions->addStretch();
    actions->addWidget(members);
    groupActions_->setFocusProxy(members);
    groupActions_->hide();
    layout->addWidget(groupActions_);
    connect(back, &QPushButton::clicked, this, [this] { showGroups(activeGroup_); });
    connect(members, &QPushButton::clicked, this, &MainWindow::chooseMembers);
    page->setFocusProxy(addEntry_);
    list_ = new FavoriteList([this](QListWidgetItem *item) { toggleFavorite(item); });
    list_->setObjectName("entryList");
    list_->setAccessibleName(QStringLiteral("Список записей"));
    list_->setAccessibleDescription(QStringLiteral("Пробел добавляет выделенную запись в избранное или убирает её."));
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    list_->setTextElideMode(Qt::ElideRight);
    layout->addWidget(list_, 1);
    bulkList_ = new QListWidget;
    bulkList_->setObjectName("bulkEntryList");
    bulkList_->setAccessibleName(QStringLiteral("Выбор записей для удаления"));
    bulkList_->setSelectionMode(QAbstractItemView::MultiSelection);
    bulkList_->setDragEnabled(false);
    bulkList_->hide();
    layout->addWidget(bulkList_, 1);
    emptyList_ = label({}, "subheading");
    emptyList_->setObjectName("emptyEntryList");
    emptyList_->setAlignment(Qt::AlignCenter);
    layout->addWidget(emptyList_, 1);
    quickCopy_ = new QToolButton;
    quickCopy_->setObjectName("quickCopy");
    quickCopy_->setText(QStringLiteral("Скопировать поле"));
    quickCopy_->setIcon(themedIcon(QStringLiteral(":/theme/copy.png")));
    quickCopy_->setIconSize(QSize(16, 16));
    quickCopy_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    quickCopy_->setPopupMode(QToolButton::InstantPopup);
    quickCopy_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *menu = new FieldCopyMenu(quickCopy_);
    quickCopy_->setMenu(menu);
    layout->addWidget(quickCopy_);
    deleteSelected_ = button({}, "deleteSelected");
    deleteSelected_->hide();
    layout->addWidget(deleteSelected_);
    connect(selectEntries_, &QPushButton::clicked, this, [this] { setBulkSelection(!bulkSelecting_); });
    connect(bulkList_, &QListWidget::itemSelectionChanged, this, [this] {
        const int count = bulkList_->selectionModel()->selectedRows().size();
        deleteSelected_->setText(QStringLiteral("Удалить выбранные (%1)").arg(count));
        deleteSelected_->setEnabled(count > 0);
    });
    connect(deleteSelected_, &QPushButton::clicked, this, &MainWindow::removeSelected);
    auto *cancelSelection = new QShortcut(QKeySequence(Qt::Key_Escape), page);
    cancelSelection->setContext(Qt::WidgetWithChildrenShortcut);
    connect(cancelSelection, &QShortcut::activated, this, [this] {
        if (bulkSelecting_) setBulkSelection(false);
    });
    connect(addEntry_, &QPushButton::clicked, this, [this] { edit({}); });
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

QWidget *MainWindow::buildGroupsPage() {
    auto *page = new QFrame;
    page->setObjectName("groupsCard");
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    auto *header = new QHBoxLayout;
    header->addWidget(label(QStringLiteral("Группы"), "subheading"));
    header->addStretch();
    auto *create = button(QStringLiteral("+ Создать группу"), "createGroup", true);
    header->addWidget(create);
    layout->addLayout(header);
    groupList_ = new QListWidget;
    groupList_->setObjectName("groupList");
    groupList_->setAccessibleName(QStringLiteral("Группы записей"));
    groupList_->setTextElideMode(Qt::ElideRight);
    layout->addWidget(groupList_, 1);
    emptyGroups_ = label(QStringLiteral("У вас пока нет групп"), "muted");
    emptyGroups_->setAlignment(Qt::AlignCenter);
    layout->addWidget(emptyGroups_, 1);
    auto *actions = new QHBoxLayout;
    auto *open = button(QStringLiteral("Открыть"), "openGroup");
    auto *rename = button(QStringLiteral("Переименовать"), "renameGroup");
    auto *remove = button(QStringLiteral("Удалить группу"), "deleteGroup");
    for (auto *action : {open, rename, remove}) {
        actions->addWidget(action);
        action->setEnabled(false);
        connect(groupList_, &QListWidget::currentRowChanged, action, [action](int row) { action->setEnabled(row >= 0); });
    }
    actions->addStretch();
    layout->addLayout(actions);
    const auto selected = [this] { return groupList_->currentItem()->data(Qt::UserRole).toUuid(); };
    connect(create, &QPushButton::clicked, this, [this] { nameGroup({}); });
    connect(rename, &QPushButton::clicked, this, [this, selected] { nameGroup(selected()); });
    connect(remove, &QPushButton::clicked, this, [this, selected] { deleteGroup(selected()); });
    connect(open, &QPushButton::clicked, this, [this, selected] { showCollection(selected()); });
    connect(groupList_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        showCollection(item->data(Qt::UserRole).toUuid());
    });
    page->setFocusProxy(create);
    return page;
}

void MainWindow::setSection(Section section) {
    section_ = section;
    switch (section) {
    case Section::Home: homeButton_->setChecked(true); break;
    case Section::Favorites: favoritesButton_->setChecked(true); break;
    case Section::Groups: groupsButton_->setChecked(true); break;
    }
}

void MainWindow::navigate(Section target) {
    if (editor_ || memberPicker_) {
        setSection(section_);
        QMessageBox confirm(QMessageBox::Question, QStringLiteral("Выйти без сохранения?"),
                            QStringLiteral("Закрыть текущую форму без сохранения изменений?"),
                            QMessageBox::Discard | QMessageBox::Cancel, this);
        confirm.button(QMessageBox::Discard)->setText(QStringLiteral("Выйти без сохранения"));
        confirm.button(QMessageBox::Cancel)->setText(QStringLiteral("Остаться"));
        confirm.setDefaultButton(QMessageBox::Cancel);
        if (confirm.exec() != QMessageBox::Discard) return;
        if (editor_) editor_->reject();
        else closeMemberPicker();
    }
    if (target == Section::Groups) showGroups(activeGroup_);
    else showCollection({}, target == Section::Favorites);
}

void MainWindow::showGroups(QUuid preferred) {
    try { groups_ = GroupSettings(*vault_).load(); }
    catch (const Error &e) {
        setSection(section_);
        reportError(e);
        return;
    }
    setBulkSelection(false);
    clearEntry();
    activeGroup_ = QUuid();
    groupList_->clear();
    QListWidgetItem *selected = nullptr;
    for (const auto &group : groups_) {
        auto *item = new QListWidgetItem(group.name, groupList_);
        item->setData(Qt::UserRole, group.id);
        if (preferred == group.id) selected = item;
    }
    groupList_->sortItems();
    groupList_->setCurrentItem(selected ? selected : groupList_->item(0));
    groupList_->setVisible(!groups_.isEmpty());
    emptyGroups_->setVisible(groups_.isEmpty());
    setSection(Section::Groups);
    browserPages_->setCurrentWidget(groupsPage_);
    if (groups_.isEmpty()) groupsPage_->setFocus(); else groupList_->setFocus();
}

void MainWindow::showCollection(const QUuid &id, bool favorites) {
    setBulkSelection(false);
    const bool inGroup = !id.isNull();
    activeGroup_ = id;
    setSection(inGroup ? Section::Groups : (favorites ? Section::Favorites : Section::Home));
    collectionHeading_->setText(inGroup ? groups_.value(id).name : QStringLiteral("Избранное"));
    collectionHeading_->setVisible(inGroup || favorites);
    homeActions_->setVisible(section_ == Section::Home);
    groupActions_->setVisible(inGroup);
    search_->setText({});
    filterList();
    showList();
}

void MainWindow::nameGroup(const QUuid &id) {
    const bool creating = id.isNull();
    const EntryGroup previous = groups_.value(id);
    QInputDialog dialog(this);
    dialog.setObjectName("groupNameDialog");
    dialog.setWindowTitle(creating ? QStringLiteral("Создать группу") : QStringLiteral("Переименовать группу"));
    dialog.setLabelText(QStringLiteral("Название группы"));
    dialog.setTextValue(previous.name);
    dialog.setOkButtonText(creating ? QStringLiteral("Создать") : QStringLiteral("Сохранить"));
    dialog.setCancelButtonText(QStringLiteral("Отмена"));
    if (dialog.exec() != QDialog::Accepted) return;
    const QString name = dialog.textValue().trimmed();
    if (name.isEmpty()) { reportError(Error(QStringLiteral("Введите название группы."))); return; }
    EntryGroup updated = previous;
    if (creating) updated.id = QUuid::createUuid();
    updated.name = name;
    try { GroupSettings(*vault_).save(creating ? nullptr : &previous, &updated); }
    catch (const Error &e) { reportError(e); return; }
    if (creating) {
        groups_.insert(updated.id, updated);
        showCollection(updated.id);
    } else showGroups(id);
}

void MainWindow::deleteGroup(const QUuid &id) {
    const auto group = groups_.value(id);
    QMessageBox confirm(QMessageBox::Question, QStringLiteral("Удалить группу"),
                        QStringLiteral("Удалить группу «%1»? Все её записи останутся в хранилище.").arg(group.name),
                        QMessageBox::Yes | QMessageBox::Cancel, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.button(QMessageBox::Yes)->setText(QStringLiteral("Удалить группу"));
    confirm.button(QMessageBox::Cancel)->setText(QStringLiteral("Отмена"));
    confirm.setDefaultButton(QMessageBox::Cancel);
    if (confirm.exec() != QMessageBox::Yes) return;
    try { GroupSettings(*vault_).save(&group, nullptr); }
    catch (const Error &e) { reportError(e); return; }
    showGroups();
}

void MainWindow::chooseMembers() {
    const auto group = groups_.value(activeGroup_);
    auto *page = new QFrame;
    memberPicker_ = page;
    page->setObjectName("groupMembersCard");
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    layout->addWidget(label(QStringLiteral("Выбрать записи"), "subheading"));
    auto *groupName = label(group.name, "muted");
    groupName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(groupName);
    auto *search = new QLineEdit;
    search->setObjectName("groupMemberSearch");
    search->setPlaceholderText(QStringLiteral("Поиск по названию записи"));
    search->setAccessibleName(search->placeholderText());
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    auto *list = new QListWidget;
    list->setObjectName("groupMemberList");
    list->setAccessibleName(QStringLiteral("Записи для добавления в группу"));
    list->setSelectionMode(QAbstractItemView::MultiSelection);
    list->setDragEnabled(false);
    for (const auto &entry : vault_->entries()) {
        auto *item = new QListWidgetItem(entry.title, list);
        item->setData(Qt::UserRole, entry.id);
        item->setSelected(group.members.contains(entry.id));
    }
    layout->addWidget(list, 1);
    auto *empty = label({}, "muted");
    empty->setAlignment(Qt::AlignCenter);
    layout->addWidget(empty, 1);
    const auto filter = [list, empty](const QString &query) {
        bool matches = false;
        for (int i = 0; i < list->count(); ++i) {
            auto *item = list->item(i);
            const bool match = item->text().contains(query, Qt::CaseInsensitive);
            item->setHidden(!match);
            matches |= match;
        }
        empty->setText(list->count() ? QStringLiteral("Ничего не найдено") : QStringLiteral("В хранилище пока нет записей"));
        list->setVisible(matches);
        empty->setVisible(!matches);
    };
    connect(search, &QLineEdit::textChanged, page, filter);
    filter({});
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *cancel = button(QStringLiteral("Отмена"), "cancelGroupMembers");
    auto *save = button(QStringLiteral("Сохранить"), "saveGroupMembers", true);
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    layout->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, this, &MainWindow::closeMemberPicker);
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), page);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, cancel, &QPushButton::click);
    connect(save, &QPushButton::clicked, page, [this, group, list] {
        auto updated = group;
        for (int i = 0; i < list->count(); ++i) {
            const auto *item = list->item(i);
            const auto id = item->data(Qt::UserRole).toUuid();
            if (item->isSelected()) updated.members.insert(id);
            else updated.members.remove(id);
        }
        try { GroupSettings(*vault_).save(&group, &updated); }
        catch (const Error &e) { reportError(e); return; }
        groups_.insert(updated.id, updated);
        closeMemberPicker();
    });
    browserPages_->addWidget(page);
    browserPages_->setCurrentWidget(page);
    search->setFocus();
}

void MainWindow::closeMemberPicker() {
    filterList();
    showList();
    browserPages_->removeWidget(memberPicker_);
    memberPicker_->deleteLater();
    memberPicker_ = nullptr;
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
    const QSettings preferences;
    for (const auto &entry : vault_->entries()) {
        auto *item = new QListWidgetItem(entry.title, list_);
        item->setTextAlignment(Qt::AlignCenter);
        item->setData(Qt::UserRole, entry.id);
        const bool marked = preferences.value(favoriteKey(entry.id), false).toBool();
        item->setData(favoriteRole, marked);
        item->setData(Qt::AccessibleDescriptionRole, favoriteAction(marked));
        if (entry.id == preferred) selected = list_->row(item);
    }
    if (list_->count()) list_->setCurrentRow(selected);
    filterList();
}

void MainWindow::toggleFavorite(QListWidgetItem *item) {
    const bool marked = !item->data(favoriteRole).toBool();
    const QString key = favoriteKey(item->data(Qt::UserRole).toUuid());
    QSettings preferences;
    if (marked) preferences.setValue(key, true);
    else preferences.remove(key);
    preferences.sync();
    if (preferences.status() != QSettings::NoError) {
        reportError(Error(QStringLiteral("Не удалось сохранить отметку в настройках пользователя.")));
        return;
    }
    item->setData(favoriteRole, marked);
    item->setData(Qt::AccessibleDescriptionRole, favoriteAction(marked));
    if (favoritesButton_->isChecked()) filterList();
}

void MainWindow::filterList() {
    const QString query = search_->text();
    if (bulkSelecting_) {
        bool matches = false;
        for (int i = 0; i < bulkList_->count(); ++i) {
            auto *item = bulkList_->item(i);
            const bool match = item->text().contains(query, Qt::CaseInsensitive);
            item->setHidden(!match);
            matches |= match;
        }
        bulkList_->setVisible(matches);
        emptyList_->setText(QStringLiteral("Ничего не найдено"));
        emptyList_->setVisible(!matches);
        return;
    }
    const bool favorites = section_ == Section::Favorites;
    const auto group = groups_.constFind(activeGroup_);
    bool hasEntries = false;
    QListWidgetItem *firstMatch = nullptr;
    for (int i = 0; i < list_->count(); ++i) {
        auto *item = list_->item(i);
        const bool inView = (!favorites || item->data(favoriteRole).toBool()) &&
                (activeGroup_.isNull() || (group != groups_.cend() && group->members.contains(item->data(Qt::UserRole).toUuid())));
        hasEntries |= inView;
        const bool hidden = !inView || !item->text().contains(query, Qt::CaseInsensitive);
        if (item->isHidden() != hidden) item->setHidden(hidden);
        if (!hidden && !firstMatch) firstMatch = item;
    }

    if (!list_->currentItem() || list_->currentItem()->isHidden())
        list_->setCurrentItem(firstMatch);
    const bool hasMatches = firstMatch != nullptr;
    if (!hasMatches) {
        if (hasEntries) emptyList_->setText(QStringLiteral("Ничего не найдено"));
        else if (!activeGroup_.isNull()) emptyList_->setText(QStringLiteral("В группе пока нет записей"));
        else if (favorites) emptyList_->setText(QStringLiteral("В избранном пока пусто.\nНажмите звёздочку рядом с нужной записью."));
        else emptyList_->setText(QStringLiteral("Добавьте первую запись"));
    }
    list_->setVisible(hasMatches);
    emptyList_->setVisible(!hasMatches);
    quickCopy_->setEnabled(hasMatches);
    selectEntries_->setEnabled(list_->count() > 0);
}

void MainWindow::setBulkSelection(bool enabled) {
    if (bulkSelecting_ == enabled) return;
    bulkSelecting_ = enabled;
    addEntry_->setVisible(!enabled);
    quickCopy_->setVisible(!enabled);
    deleteSelected_->setVisible(enabled);
    selectEntries_->setText(enabled ? QStringLiteral("Отмена") : QStringLiteral("Выбрать"));
    if (enabled) {
        list_->hide();
        for (const auto &entry : vault_->entries()) {
            auto *item = new QListWidgetItem(entry.title, bulkList_);
            item->setTextAlignment(Qt::AlignCenter);
            item->setData(Qt::UserRole, entry.id);
        }
        deleteSelected_->setEnabled(false);
        deleteSelected_->setText(QStringLiteral("Удалить выбранные (0)"));
    } else {
        bulkList_->clear();
        bulkList_->hide();
    }
    filterList();
    if (enabled && bulkList_->isVisible()) bulkList_->setFocus();
    else selectEntries_->setFocus();
}

void MainWindow::removeSelected() {
    if (!bulkSelecting_ || !vault_) return;
    QSet<QUuid> ids;
    QStringList titles;
    // Read the same selection that is painted, including rows hidden by search.
    // Keep this snapshot fixed from the confirmation through the commit.
    for (int row = 0; row < bulkList_->count(); ++row) {
        const auto *item = bulkList_->item(row);
        if (!item->isSelected()) continue;
        ids.insert(item->data(Qt::UserRole).toUuid());
        titles.append(item->text());
    }
    if (ids.isEmpty()) return;
    QDialog confirm(this);
    confirm.setObjectName("confirmBulkDelete");
    confirm.setWindowTitle(QStringLiteral("Удаление записей"));
    auto *layout = new QVBoxLayout(&confirm);
    layout->addWidget(label(QStringLiteral("Удалить из хранилища выбранные записи (%1)?").arg(ids.size())));
    auto *preview = new QListWidget;
    preview->setObjectName("deletePreview");
    preview->setAccessibleName(QStringLiteral("Записи для удаления"));
    preview->setSelectionMode(QAbstractItemView::NoSelection);
    preview->addItems(titles);
    layout->addWidget(preview);
    auto *actions = new QHBoxLayout;
    actions->addStretch();
    auto *cancel = button(QStringLiteral("Отмена"), "cancelDeletion");
    auto *remove = button(QStringLiteral("Удалить"), "confirmDeletion");
    actions->addWidget(cancel);
    actions->addWidget(remove);
    layout->addLayout(actions);
    connect(cancel, &QPushButton::clicked, &confirm, &QDialog::reject);
    connect(remove, &QPushButton::clicked, &confirm, &QDialog::accept);
    remove->setAutoDefault(false);
    cancel->setDefault(true);
    cancel->setFocus();
    if (confirm.exec() != QDialog::Accepted) return;
    try {
        vault_->removeEntries(ids);
        setBulkSelection(false);
        reloadList();
        showList();
        statusBar()->showMessage(QStringLiteral("Удалено записей: %1").arg(ids.size()), 2500);
    } catch (const Error &e) { reportError(e); }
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
    else if (!activeGroup_.isNull()) groupActions_->setFocus();
    else if (favoritesButton_->isChecked()) favoritesButton_->setFocus();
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
    setBulkSelection(false);
    delete memberPicker_;
    memberPicker_ = nullptr;
    activeGroup_ = QUuid();
    groups_.clear();
    groupList_->clear();
    collectionHeading_->clear();
    delete editor_;
    editor_ = nullptr;
    quickCopy_->menu()->clear();
    list_->clear();
    search_->setText({});
    delete detail_->takeWidget();
    fileLabel_->clear();
    vault_.reset();
    setSection(Section::Home);
    statusBar()->clearMessage();
    statusBar()->hide();
    setMode(false);
}

void MainWindow::reportError(const Error &e) {
    QMessageBox::warning(this, QStringLiteral("pass manager"), e.message);
}

} // namespace pv

