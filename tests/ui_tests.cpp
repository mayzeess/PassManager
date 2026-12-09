#include "mainwindow.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QWidgetAction>
#include <functional>
#include <iostream>

namespace {
void require(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }

template<class T> T *widget(QWidget *parent, const char *name) {
    auto *w = parent->findChild<T *>(QString::fromLatin1(name));
    require(w != nullptr, name);
    return w;
}

void modal(QPushButton *trigger, const std::function<void(QDialog *)> &interaction) {
    std::exception_ptr failure;
    bool seen = false;
    QTimer::singleShot(0, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        try {
            require(dialog != nullptr, "missing modal dialog");
            seen = true;
            interaction(dialog);
        } catch (...) {
            failure = std::current_exception();
            if (dialog) dialog->reject();
        }
    });
    trigger->click();
    if (failure) std::rethrow_exception(failure);
    require(seen, "modal action did not run");
}

void answerReveal(QPushButton *trigger, QMessageBox::StandardButton answer) {
    modal(trigger, [answer](QDialog *dialog) {
        auto *box = qobject_cast<QMessageBox *>(dialog);
        require(box && box->button(QMessageBox::Cancel) && box->button(QMessageBox::Yes), "field reveal confirmation");
        require(box->defaultButton() == box->button(QMessageBox::Cancel), "cancel is the default");
        box->button(answer)->click();
    });
}

QWidget *openEditor(pv::MainWindow &win, const char *action) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto *trigger = widget<QPushButton>(&win, action);
    require(trigger->isVisible(), "editor action is on the current page");
    // Close an accidental modal so a navigation regression fails without blocking the test.
    QTimer guard;
    guard.setSingleShot(true);
    QObject::connect(&guard, &QTimer::timeout, &win, [] {
        if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) modal->reject();
    });
    guard.start(0);
    trigger->click();
    auto *form = widget<QWidget>(&win, "entryDialog");
    require(form->isVisible() && form->window() == &win && !QApplication::activeModalWidget(), "inline editor");
    return form;
}

void mouseClick(QWidget *target, const QPoint &point, Qt::MouseButton button = Qt::LeftButton,
                QEvent::Type pressType = QEvent::MouseButtonPress) {
    const QPoint global = target->mapToGlobal(point);
    QMouseEvent press(pressType, point, global, button, button, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, point, global, button, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(target, &press);
    QApplication::sendEvent(target, &release);
}

void clickRow(QListWidget *list, int row, Qt::MouseButton button = Qt::LeftButton) {
    QApplication::processEvents();
    require(list->isVisible() && list->item(row) && !list->item(row)->isHidden(), "click on visible entry");
    mouseClick(list->viewport(), list->visualItemRect(list->item(row)).center(), button);
}

void doubleClickRow(QListWidget *list, int row) {
    clickRow(list, row);
    require(list->isVisible() && list->currentRow() == row, "first click only selects the entry");
    mouseClick(list->viewport(), list->visualItemRect(list->item(row)).center(), Qt::LeftButton, QEvent::MouseButtonDblClick);
}

void pressKey(QWidget *target, Qt::Key key) {
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    QApplication::sendEvent(target, &press);
    QApplication::sendEvent(target, &release);
}

void visitHelp(pv::MainWindow &win, QToolButton *trigger, bool useEscape) {
    require(trigger->isVisible() && trigger->text() == QStringLiteral("?"), "help launcher on the current screen");
    trigger->click();
    auto *page = widget<QWidget>(&win, "helpPage");
    auto *guide = widget<QTextBrowser>(page, "helpText");
    require(page->isVisible() && page->window() == &win && !QApplication::activeModalWidget(),
            "help opens in the main window");
    require(guide->isReadOnly() && guide->source() == QUrl(QStringLiteral("qrc:/help_ru.md"))
            && !guide->toPlainText().trimmed().isEmpty(), "packaged guide is displayed as read-only text");
    auto *bar = guide->verticalScrollBar();
    require(bar->value() == 0, "guide opens at the top");
    bar->setValue(bar->maximum());
    if (useEscape) {
        win.activateWindow();
        QApplication::processEvents();
        guide->setFocus();
        pressKey(guide, Qt::Key_Escape);
    } else {
        widget<QPushButton>(page, "backFromHelp")->click();
    }
    require(!page->isVisible() && trigger->isVisible(), "help returns to its originating screen");
}

void clickWithoutPrompt(QPushButton *trigger) {
    bool prompted = false;
    QTimer guard;
    guard.setSingleShot(true);
    QObject::connect(&guard, &QTimer::timeout, &guard, [&] {
        if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            prompted = true;
            dialog->reject();
        }
    });
    guard.start(0);
    trigger->click();
    require(!prompted, "unexpected confirmation dialog");
}

void checkRevealSettings(pv::MainWindow &win, const QString &path, const QString &sample) {
    auto fileBytes = [&] {
        QFile file(path);
        require(file.open(QIODevice::ReadOnly), "read test vault");
        return file.readAll();
    };
    const auto originalBytes = fileBytes();
    auto *gear = widget<QToolButton>(&win, "openSettings");
    auto *help = widget<QToolButton>(&win, "vaultHelp");
    auto *card = widget<QWidget>(&win, "listCard");
    auto *page = widget<QWidget>(&win, "settingsPage");
    auto *confirm = widget<QCheckBox>(page, "confirmBeforeReveal");
    auto *back = widget<QPushButton>(page, "backFromSettings");
    const QSize originalSize = win.size();
    for (const QSize &size : {win.minimumSize(), QSize(900, 600), QSize(1400, 850)}) {
        win.resize(size);
        QApplication::processEvents();
        const QRect gearRect(gear->mapTo(&win, QPoint()), gear->size());
        const QRect helpRect(help->mapTo(&win, QPoint()), help->size());
        const QRect cardRect(card->mapTo(&win, QPoint()), card->size());
        require(win.rect().contains(helpRect) && helpRect.x() == gearRect.x()
                && helpRect.bottom() < gearRect.top(), "help stays above settings");
        require(win.rect().contains(gearRect) && gearRect.right() < cardRect.left()
                && cardRect.bottom() - gearRect.bottom() == 8, "gear stays beside the bottom left of the card");
        require(qAbs(cardRect.center().x() - win.rect().center().x()) <= 2, "list remains centered");
    }
    win.resize(originalSize);
    QApplication::processEvents();
    auto *list = widget<QListWidget>(&win, "entryList");
    const int selected = list->currentRow();
    gear->click();
    require(page->isVisible() && page->window() == &win && !QApplication::activeModalWidget()
            && confirm->isChecked(), "inline settings default to confirmation");
    confirm->click();
    QSettings persisted(QSettings().fileName(), QSettings::IniFormat);
    require(!persisted.value(QStringLiteral("preferences/confirmBeforeReveal"), true).toBool(), "disabled preference saved");
    back->click();
    require(list->isVisible() && list->currentRow() == selected, "return to the selected record");

    doubleClickRow(list, 0);
    auto *show = win.findChildren<QPushButton *>("toggleField").at(1);
    clickWithoutPrompt(show);
    require(win.findChildren<QLabel *>("fieldValue").at(1)->text() == sample, "details honor disabled confirmation");
    show->click();
    auto *form = openEditor(win, "editEntry");
    auto *title = widget<QLineEdit>(form, "entryTitle");
    title->setText(QStringLiteral("Черновик"));
    visitHelp(win, help, true);
    require(form->isVisible() && title->text() == QStringLiteral("Черновик"), "help preserves the editor draft");
    clickWithoutPrompt(form->findChildren<QPushButton *>("toggleEditValue").at(1));
    require(form->findChildren<QPlainTextEdit *>("visibleValue").at(1)->toPlainText() == sample,
            "editor honors disabled confirmation");
    gear->click();
    require(!confirm->isChecked(), "settings reopen with the saved choice");
    confirm->click();
    pressKey(back, Qt::Key_Escape);
    require(form->isVisible() && title->text() == QStringLiteral("Черновик"), "return to the same draft");
    widget<QPushButton>(form, "cancelEntry")->click();
    widget<QPushButton>(&win, "backToList")->click();
    require(fileBytes() == originalBytes, "preferences leave vault bytes intact");
}

QList<QAction *> fieldActions(QMenu *menu) {
    auto actions = menu->actions();
    require(!actions.isEmpty() && qobject_cast<QWidgetAction *>(actions.first())
            && !actions.first()->isEnabled(), "copy menu starts with a non-interactive entry title");
    actions.removeFirst();
    return actions;
}

void withCopyMenu(QToolButton *button, const std::function<void(QMenu *)> &interaction) {
    auto *menu = button->menu();
    std::exception_ptr failure;
    bool seen = false;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, menu, [&] {
        try {
            require(menu->isVisible() && menu->width() == button->width(), "open menu matches the button width");
            seen = true;
            interaction(menu);
        } catch (...) { failure = std::current_exception(); }
        menu->close();
    });
    timer.start(0);
    button->showMenu();
    if (failure) std::rethrow_exception(failure);
    require(seen, "quick-copy menu opened");
}

void checkFieldNamePresets(QWidget *form) {
    const QStringList expected{
        QStringLiteral("Пароль"), QStringLiteral("Логин"), QStringLiteral("Имя"),
        QStringLiteral("Почта"), QStringLiteral("Секретное слово"), QStringLiteral("Код восстановления")
    };
    auto *add = widget<QPushButton>(form, "addField");
    auto *viewport = form->findChild<QScrollArea *>()->viewport();
    for (int i = 0; i < expected.size() + 2; ++i) {
        if (i > 0) add->click();
        QApplication::processEvents();
        const auto pickers = form->findChildren<QComboBox *>("fieldNamePicker");
        require(pickers.size() == i + 1, "one picker per field");
        auto *picker = pickers.last();
        require(viewport->rect().contains(picker->mapTo(viewport, picker->rect().center())), "new field is in view");
        require(picker->isEditable() && picker->currentText() == expected.value(i), "default name in order");
        require(form->findChildren<QLineEdit *>("maskedValue").at(i)->text().isEmpty(), "new value is empty");
        require(picker->count() == expected.size(), "all six choices available");
        for (int j = 0; j < expected.size(); ++j)
            require(picker->itemText(j) == expected.at(j), "choice labels and order");
        if (i == 0) picker->setEditText(QStringLiteral("PIN"));
    }

    auto *last = form->findChildren<QComboBox *>("fieldNamePicker").last();
    last->showPopup();
    pressKey(last->view(), Qt::Key_End);
    pressKey(last->view(), Qt::Key_Return);
    require(last->currentText() == expected.last(), "choose a preset on an initially unnamed field");
    last->lineEdit()->clear();
    last->lineEdit()->insert(QStringLiteral("Код"));
    widget<QLineEdit>(form, "entryTitle")->setFocus();
    require(last->currentText() == QStringLiteral("Код") && last->count() == expected.size(),
            "custom prefix stays exactly as typed");
    require(widget<QComboBox>(form, "fieldNamePicker")->currentText() == QStringLiteral("PIN"),
            "adding more fields preserves an earlier custom name");
}

void checkFieldOrder(pv::MainWindow &win, const QString &path, const QString &master) {
    auto *form = openEditor(win, "addEntry");
    const QString title = QStringLiteral("Порядок полей");
    widget<QLineEdit>(form, "entryTitle")->setText(title);
    auto *cards = form->findChild<QScrollArea *>()->widget()->layout();
    auto *password = cards->itemAt(0)->widget();
    require(!widget<QPushButton>(password, "moveFieldUp")->isEnabled()
            && !widget<QPushButton>(password, "moveFieldDown")->isEnabled(), "single field cannot move");
    widget<QLineEdit>(password, "maskedValue")->setText(QStringLiteral("test-password"));
    auto *add = widget<QPushButton>(form, "addField");
    add->click();
    auto *login = cards->itemAt(1)->widget();
    const QString sample = QStringLiteral("  тест\nlogin  ");
    answerReveal(widget<QPushButton>(login, "toggleEditValue"), QMessageBox::Yes);
    auto *visible = widget<QPlainTextEdit>(login, "visibleValue");
    visible->setPlainText(sample);
    add->click();
    auto *extra = cards->itemAt(2)->widget();
    widget<QPushButton>(extra, "moveFieldUp")->click();
    require(cards->itemAt(1)->widget() == extra && cards->itemAt(2)->widget() == login, "move adjacent rows");
    widget<QPushButton>(extra, "removeField")->click();
    require(!widget<QPushButton>(login, "moveFieldDown")->isEnabled(), "removal updates the last arrow");
    widget<QPushButton>(login, "moveFieldUp")->click();
    require(cards->itemAt(0)->widget() == login && cards->itemAt(1)->widget() == password
            && !widget<QPushButton>(login, "moveFieldUp")->isEnabled()
            && !widget<QPushButton>(password, "moveFieldDown")->isEnabled(), "field order and boundary arrows");
    require(visible->isVisible() && visible->toPlainText() == sample
            && widget<QLineEdit>(password, "maskedValue")->isVisible(), "drafts retain their text and visibility");
    widget<QPushButton>(form, "saveEntry")->click();

    auto *list = widget<QListWidget>(&win, "entryList");
    require(list->currentItem() && list->currentItem()->text() == title, "new ordered entry saved");
    const auto id = list->currentItem()->data(Qt::UserRole).toUuid();
    const auto savedFields = [&] { return pv::Vault::open(path, pv::Secret(master.toUtf8()))->entry(id).fields; };
    const auto created = savedFields();
    require(created.size() == 2 && created[0].name == QStringLiteral("Логин")
            && created[1].name == QStringLiteral("Пароль"), "creation persists visual order");
    auto *copy = widget<QToolButton>(&win, "quickCopy");
    QMetaObject::invokeMethod(copy->menu(), "aboutToShow", Qt::DirectConnection);
    const auto actions = fieldActions(copy->menu());
    require(actions.size() == 2 && actions.first()->text() == created[0].name, "quick-copy order");
    actions.first()->trigger();
    require(QApplication::clipboard()->text() == sample, "copied value follows the field");

    doubleClickRow(list, list->currentRow());
    form = openEditor(win, "editEntry");
    widget<QPushButton>(form, "moveFieldDown")->click();
    widget<QPushButton>(form, "cancelEntry")->click();
    form = openEditor(win, "editEntry");
    cards = form->findChild<QScrollArea *>()->widget()->layout();
    auto *first = cards->itemAt(0)->widget();
    require(widget<QComboBox>(first, "fieldNamePicker")->currentText() == created[0].name,
            "cancel discards the edited order");
    widget<QPushButton>(first, "moveFieldDown")->click();
    widget<QPushButton>(form, "saveEntry")->click();
    const auto edited = savedFields();
    require(edited.size() == 2 && edited[0].id == created[1].id && edited[1].id == created[0].id
            && edited[0].sealedValue == created[1].sealedValue && edited[1].sealedValue == created[0].sealedValue,
            "editing persists the new order with existing field IDs and encrypted values");
    const auto copyButtons = win.findChildren<QPushButton *>("copyField");
    require(copyButtons.size() == 2, "edited detail shows two fields");
    copyButtons.last()->click();
    require(QApplication::clipboard()->text() == sample, "detail reflects saved edit order");
}

QStringList visibleTitles(const QListWidget *list) {
    QStringList titles;
    for (int i = 0; i < list->count(); ++i) {
        const auto *item = list->item(i);
        if (!item->isHidden()) titles.append(item->text());
    }
    return titles;
}

void checkEntrySearch(pv::MainWindow &win, const QString &master) {
    auto *search = widget<QLineEdit>(&win, "entrySearch");
    auto *list = widget<QListWidget>(&win, "entryList");
    auto *empty = widget<QLabel>(&win, "emptyEntryList");
    auto *copy = widget<QToolButton>(&win, "quickCopy");
    auto *filename = widget<QLabel>(&win, "vaultFileName");
    auto *backup = widget<QPushButton>(&win, "backupVault");
    require(search->isVisible() && filename->geometry().right() < search->x()
            && search->geometry().right() < backup->x(), "search between filename and backup");

    const auto addEntry = [&](const QString &title, const QString &value) {
        auto *form = openEditor(win, "addEntry");
        require(!search->isVisible(), "search is outside the editor");
        widget<QLineEdit>(form, "entryTitle")->setText(title);
        widget<QLineEdit>(form, "maskedValue")->setText(value);
        widget<QPushButton>(form, "saveEntry")->click();
    };
    const QString work = QStringLiteral("Рабочая ПОЧТА [2]");
    const QString spare = QStringLiteral("Почтовый ящик 2");
    const QString value = QStringLiteral("ЗначениеДляПроверки");
    QStringList all = visibleTitles(list);
    addEntry(work, value);
    search->setText(QStringLiteral("оЧ"));
    require(visibleTitles(list) == QStringList{work}, "case-insensitive substring in the middle");
    addEntry(spare, QStringLiteral("Другой ящик"));
    all << work << spare;
    require(visibleTitles(list) == QStringList{work, spare}, "new matching entry joins active results");

    win.activateWindow();
    QApplication::processEvents();
    search->setFocus(Qt::MouseFocusReason);
    search->insert(QStringLiteral("т"));
    search->insert(QStringLiteral("А"));
    require(visibleTitles(list) == QStringList{work} && list->currentItem() && list->currentItem()->text() == work
            && search->hasFocus(), "typing narrows results immediately and keeps typing focus");
    pressKey(search, Qt::Key_Backspace);
    require(visibleTitles(list) == QStringList{work, spare}, "backspace widens the results");
    search->setText(QStringLiteral("[2]"));
    require(visibleTitles(list) == QStringList{work}, "punctuation is literal");
    QMetaObject::invokeMethod(copy->menu(), "aboutToShow", Qt::DirectConnection);
    const auto matches = fieldActions(copy->menu());
    require(copy->isEnabled() && matches.size() == 1, "matching entry exposes its copy action");
    matches.first()->trigger();
    require(QApplication::clipboard()->text() == value, "quick copy uses the matching entry");
    doubleClickRow(list, list->currentRow());
    require(!search->isVisible() && widget<QPushButton>(&win, "editEntry")->isVisible(), "open a search result");
    widget<QPushButton>(&win, "backToList")->click();
    require(search->isVisible() && search->text() == QStringLiteral("[2]")
            && visibleTitles(list) == QStringList{work}, "back restores the filtered list");

    doubleClickRow(list, list->currentRow());
    auto *form = openEditor(win, "editEntry");
    const QString renamed = QStringLiteral("Рабочая почта [3]");
    widget<QLineEdit>(form, "entryTitle")->setText(renamed);
    widget<QPushButton>(form, "saveEntry")->click();
    widget<QPushButton>(&win, "backToList")->click();
    require(search->text() == QStringLiteral("[2]") && empty->isVisible(), "rename updates active results");
    all[all.indexOf(work)] = renamed;

    for (const auto &query : {value, QStringLiteral("Пароль"), QStringLiteral("Пчта")}) {
        search->setText(query);
        require(visibleTitles(list).isEmpty() && empty->isVisible() && empty->text() == QStringLiteral("Ничего не найдено")
                && !list->currentItem() && !copy->isEnabled(), "only consecutive characters in titles match");
    }
    search->clear();
    require(visibleTitles(list) == all && !empty->isVisible() && copy->isEnabled(), "clearing restores all entries in order");
    search->insert(QStringLiteral("ЯЩИК"));
    widget<QPushButton>(&win, "closeVault")->click();
    search->undo();
    require(search->text().isEmpty() && !search->isVisible(), "lock clears the search and its undo history");
    widget<QLineEdit>(&win, "masterPassword")->setText(master);
    widget<QPushButton>(&win, "submitAuth")->click();
    require(search->isVisible() && visibleTitles(list) == all, "reopen starts with the whole list");
}

void run(pv::MainWindow &win, const QTemporaryDir &tmp) {
    const auto path = tmp.filePath(QStringLiteral("тест.vault"));
    const auto backup = tmp.filePath(QStringLiteral("копия.vault"));
    const auto master = QStringLiteral("Тестовая мастер-фраза 🔐");
    const auto sample = QStringLiteral("  слово!%\nключ № 2  ");
    const auto mask = QStringLiteral("••••••••");
    auto *list = widget<QListWidget>(&win, "entryList");
    auto *submit = widget<QPushButton>(&win, "submitAuth");
    auto *pass = widget<QLineEdit>(&win, "masterPassword");
    auto *file = widget<QLineEdit>(&win, "vaultPath");
    auto *repeat = widget<QLineEdit>(&win, "confirmPassword");
    widget<QPushButton>(&win, "modeCreate")->click();
    file->setText(path);
    clickWithoutPrompt(submit);
    require(widget<QLabel>(&win, "authError")->isVisible() && !QFileInfo::exists(path), "empty master password");
    pass->setText(master);
    clickWithoutPrompt(submit);
    require(widget<QLabel>(&win, "authError")->isVisible() && !QFileInfo::exists(path), "passwords differ");
    repeat->setText(master);
    file->clear();
    clickWithoutPrompt(submit);
    require(widget<QLabel>(&win, "authError")->isVisible() && !QFileInfo::exists(path), "missing creation path");
    file->setText(path);
    auto *loginHelp = widget<QToolButton>(&win, "loginHelp");
    visitHelp(win, loginHelp, false);
    require(file->text() == path && pass->text() == master && widget<QLineEdit>(&win, "confirmPassword")->isVisible()
            && !widget<QToolButton>(&win, "openSettings")->isVisible(), "help preserves create mode before unlock");
    const auto creationPrompt = [&](QDialog *dialog) {
        auto *box = qobject_cast<QMessageBox *>(dialog);
        require(box && box->icon() == QMessageBox::Warning && box->button(QMessageBox::Yes)
                && box->button(QMessageBox::Cancel), "vault creation warning");
        require(box->defaultButton() == box->button(QMessageBox::Cancel)
                && box->escapeButton() == box->button(QMessageBox::Cancel), "safe creation default");
        require(!box->text().isEmpty() && !box->text().contains(master), "warning keeps the password hidden");
        require(!QFileInfo::exists(path), "no vault before confirmation");
        return box;
    };
    modal(submit, [&](QDialog *dialog) { pressKey(creationPrompt(dialog), Qt::Key_Escape); });
    require(!QFileInfo::exists(path) && file->text() == path && pass->text() == master
            && repeat->isVisible() && repeat->text() == master && !list->isVisible(), "cancel preserves the form");
    modal(submit, [&](QDialog *dialog) { creationPrompt(dialog)->button(QMessageBox::Yes)->click(); });
    require(QFileInfo::exists(path) && widget<QPushButton>(&win, "addEntry")->isVisible()
            && list->count() == 0, "confirmation creates and opens the vault");
    auto *form = openEditor(win, "addEntry");
    checkFieldNamePresets(form);
    widget<QLineEdit>(form, "entryTitle")->setText(QStringLiteral("Черновик"));
    widget<QPushButton>(form, "cancelEntry")->click();
    require(list->count() == 0, "cancel did not add an entry");

    form = openEditor(win, "addEntry");
    require(widget<QLineEdit>(form, "entryTitle")->text().isEmpty(), "new form cleared the cancelled draft");
    widget<QPushButton>(form, "saveEntry")->click();
    require(form->isVisible() && widget<QLabel>(form, "formError")->isVisible(), "validation keeps the form open");
    widget<QLineEdit>(form, "entryTitle")->setText(QStringLiteral("Второй Steam"));
    widget<QLineEdit>(form, "maskedValue")->setText(QStringLiteral("test-password-only"));
    widget<QPushButton>(form, "addField")->click();
    const auto names = form->findChildren<QLineEdit *>("fieldName");
    require(names.size() == 2 && names[0]->text() == QStringLiteral("Пароль")
            && names[1]->text() == QStringLiteral("Логин"), "each new entry restarts the preset sequence");
    names[1]->setText(QStringLiteral("Ключ восстановления"));
    auto *editToggle = form->findChildren<QPushButton *>("toggleEditValue").at(1);
    auto *maskedEdit = form->findChildren<QLineEdit *>("maskedValue").at(1);
    auto *visibleEdit = form->findChildren<QPlainTextEdit *>("visibleValue").at(1);
    const auto draft = QStringLiteral("Черновик значения");
    maskedEdit->setText(draft);
    answerReveal(editToggle, QMessageBox::Cancel);
    require(maskedEdit->isVisible() && maskedEdit->text() == draft && visibleEdit->toPlainText().isEmpty(),
            "cancel preserves the masked draft");
    answerReveal(editToggle, QMessageBox::Yes);
    require(visibleEdit->isVisible() && visibleEdit->toPlainText() == draft, "confirm reveals the draft");
    visibleEdit->setPlainText(sample);
    widget<QPushButton>(form, "saveEntry")->click();
    QApplication::processEvents();
    require(list->isVisible() && list->count() == 1, "saved entry returns to the list");
    require(qAbs(list->mapTo(&win, list->rect().center()).x() - win.rect().center().x()) <= 2
            && list->width() > win.width() / 2, "entry list spans the center of the window");
    checkRevealSettings(win, path, sample);
    require(win.findChildren<QLabel *>("fieldValue").isEmpty(), "list does not render fields");
    auto *menu = widget<QToolButton>(&win, "quickCopy")->menu();
    QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection);
    const auto fields = fieldActions(menu);
    require(fields.size() == 2, "quick-copy field list");
    fields.at(1)->trigger();
    require(QApplication::clipboard()->text() == sample, "copied value with spaces and newline");
    require(list->isVisible(), "quick copy keeps the list open");
    doubleClickRow(list, 0);
    auto values = win.findChildren<QLabel *>("fieldValue");
    require(!list->isVisible() && values.size() == 2 && values[1]->isVisible()
            && values[1]->text() == mask, "double click opens the masked entry");
    auto *toggle = win.findChildren<QPushButton *>("toggleField").at(1);
    modal(toggle, [&](QDialog *dialog) {
        require(values[0]->text() == mask && values[1]->text() == mask, "values stay masked during confirmation");
        pressKey(dialog, Qt::Key_Return);
    });
    require(!toggle->isChecked() && toggle->text() == QStringLiteral("Показать") && values[1]->text() == mask,
            "Enter cancels without revealing the field");
    answerReveal(toggle, QMessageBox::Yes);
    require(values[0]->text() == mask && values[1]->text() == sample, "only selected field revealed");
    toggle->click();
    require(values[1]->text() == mask, "hide value");
    answerReveal(toggle, QMessageBox::Yes);
    widget<QPushButton>(&win, "backToList")->click();
    require(list->isVisible() && win.findChildren<QLabel *>("fieldValue").isEmpty(), "back clears revealed fields");
    pressKey(list, Qt::Key_Return);
    require(!list->isVisible() && win.findChildren<QLabel *>("fieldValue").at(1)->text() == mask, "Enter reopens masked fields");

    modal(widget<QPushButton>(&win, "backupVault"), [&](QDialog *dialog) {
        auto *picker = qobject_cast<QFileDialog *>(dialog);
        require(picker != nullptr, "backup chooser");
        picker->setDirectory(tmp.path());
        picker->selectFile(backup);
        QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
    });
    require(QFileInfo::exists(backup), "backup from UI");
    form = openEditor(win, "editEntry");
    auto *savedToggle = form->findChildren<QPushButton *>("toggleEditValue").at(1);
    auto *savedValue = form->findChildren<QPlainTextEdit *>("visibleValue").at(1);
    modal(savedToggle, [](QDialog *dialog) { pressKey(dialog, Qt::Key_Escape); });
    require(!savedValue->isVisible() && savedValue->toPlainText().isEmpty(), "Escape keeps a saved field hidden");
    answerReveal(savedToggle, QMessageBox::Yes);
    require(savedValue->isVisible() && savedValue->toPlainText() == sample, "confirm reveals the saved field");
    savedToggle->click();
    require(!savedValue->isVisible() && savedValue->toPlainText().isEmpty(), "hide clears the visible editor");
    const auto savedNames = form->findChildren<QComboBox *>("fieldNamePicker");
    require(savedNames.size() == 2 && savedNames[1]->currentText() == QStringLiteral("Ключ восстановления"),
            "editing preserves a saved custom name");
    widget<QPushButton>(form, "addField")->click();
    require(form->findChildren<QComboBox *>("fieldNamePicker").last()->currentText() == QStringLiteral("Имя"),
            "next preset follows the existing fields");
    widget<QLineEdit>(form, "entryTitle")->setText(QStringLiteral("Отменённое изменение"));
    pressKey(widget<QLineEdit>(form, "entryTitle"), Qt::Key_Escape);
    require(!list->isVisible() && widget<QPushButton>(&win, "editEntry")->isVisible(), "cancel edit returns to entry");
    form = openEditor(win, "editEntry");
    require(widget<QLineEdit>(form, "entryTitle")->text() == QStringLiteral("Второй Steam"), "cancel preserves saved title");
    auto *firstName = widget<QComboBox>(form, "fieldNamePicker");
    firstName->setCurrentIndex(firstName->findText(QStringLiteral("Почта")));
    widget<QLineEdit>(form, "entryTitle")->setText(QStringLiteral("Новое название"));
    pressKey(widget<QLineEdit>(form, "entryTitle"), Qt::Key_Return);
    require(list->currentItem()->text() == QStringLiteral("Новое название") && !list->isVisible(), "saved edit returns to entry");
    widget<QPushButton>(&win, "closeVault")->click();
    require(pass->isVisible() && pass->text().isEmpty(), "lock clears the master input");
    pass->undo();
    require(pass->text().isEmpty(), "master password restored from undo history");
    pass->setText(QStringLiteral("wrong"));
    const auto attemptedFile = file->text();
    clickWithoutPrompt(submit);
    auto *error = widget<QLabel>(&win, "authError");
    require(error->isVisible() && !list->isVisible(), "wrong password through UI");
    const auto originalSize = win.size();
    for (const QSize &size : {win.minimumSize(), QSize(940, 620), QSize(1400, 850)}) {
        win.resize(size);
        QApplication::processEvents();
        const QRect available = error->contentsRect();
        const auto text = error->fontMetrics().boundingRect(0, 0, available.width(), QWIDGETSIZE_MAX,
                                                             Qt::TextWordWrap | Qt::AlignLeft, error->text());
        require(available.height() >= text.height(), "all lines of the password error fit");
    }
    win.resize(originalSize);
    visitHelp(win, loginHelp, true);
    require(error->isVisible() && file->text() == attemptedFile && !list->isVisible(),
            "help returns to the failed login without unlocking");

    file->setText(backup);
    pass->setText(master);
    clickWithoutPrompt(submit);
    require(list->count() == 1 && list->currentItem()->text() == QStringLiteral("Второй Steam"), "backup is independently openable");
    doubleClickRow(list, 0);
    modal(widget<QPushButton>(&win, "deleteEntry"), [](QDialog *dialog) {
        auto *box = qobject_cast<QMessageBox *>(dialog);
        require(box != nullptr, "delete confirmation");
        box->button(QMessageBox::Yes)->click();
    });
    require(list->count() == 0 && widget<QPushButton>(&win, "addEntry")->isVisible(), "delete returns to empty list");
    widget<QPushButton>(&win, "closeVault")->click();
    file->setText(path);
    pass->setText(master);
    submit->click();
    QMetaObject::invokeMethod(menu, "aboutToShow", Qt::DirectConnection);
    const auto reopened = fieldActions(menu);
    require(reopened.size() == 2 && reopened.at(0)->text() == QStringLiteral("Почта")
            && reopened.at(1)->text() == QStringLiteral("Ключ восстановления"),
            "chosen and custom field names survive reopening");
    doubleClickRow(list, 0);
    answerReveal(win.findChildren<QPushButton *>("toggleField").at(1), QMessageBox::Yes);
    require(win.findChildren<QLabel *>("fieldValue").at(1)->text() == sample, "original field preserved after editing and reopening");

    widget<QPushButton>(&win, "backToList")->click();
    form = openEditor(win, "addEntry");
    widget<QLineEdit>(form, "entryTitle")->setText(QStringLiteral("Новое название"));
    widget<QLineEdit>(form, "maskedValue")->setText(QStringLiteral("Другое значение"));
    widget<QPushButton>(form, "saveEntry")->click();
    require(list->count() == 2, "duplicate titles retained");
    clickRow(list, 0, Qt::RightButton);
    require(list->isVisible(), "right click leaves the list available for the copy menu");
    auto *quickCopy = widget<QToolButton>(&win, "quickCopy");
    for (int row = 0; row < 2; ++row) {
        clickRow(list, row);
        require(list->isVisible() && list->currentRow() == row, "one click switches the quick-copy target");
        withCopyMenu(quickCopy, [&](QMenu *popup) {
            const auto choices = fieldActions(popup);
            require(!choices.isEmpty(), "selected entry has a copy action");
            auto *heading = qobject_cast<QWidgetAction *>(popup->actions().first());
            require(heading->defaultWidget()->accessibleName() == list->currentItem()->text(), "selected entry in header");
            const QString expected = row == 0 ? QStringLiteral("Почта") : QStringLiteral("Пароль");
            require(choices.first()->text() == expected, "fields belong to the selected duplicate title");
            mouseClick(popup, popup->actionGeometry(choices.first()).center());
        });
        const QString expected = row == 0 ? QStringLiteral("test-password-only") : QStringLiteral("Другое значение");
        require(list->isVisible() && QApplication::clipboard()->text() == expected, "copy from either duplicate without opening");
    }
    doubleClickRow(list, 1);
    widget<QPushButton>(&win, "copyField")->click();
    require(QApplication::clipboard()->text() == QStringLiteral("Другое значение"), "duplicate title opens the selected entry");

    form = openEditor(win, "editEntry");
    widget<QLineEdit>(form, "entryTitle")->setText(QStringLiteral("Черновик перед закрытием"));
    widget<QPushButton>(&win, "closeVault")->click();
    require(pass->isVisible() && !win.findChild<QWidget *>("entryDialog"), "lock discards the active editor");
    pass->setText(master);
    submit->click();
    require(list->isVisible() && list->count() == 2 && list->item(1)->text() == QStringLiteral("Новое название"),
            "reopening starts on the list without saving the draft");
    checkEntrySearch(win, master);
    checkFieldOrder(win, path, master);
    QApplication::clipboard()->clear();
}
}

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 1;
    QCoreApplication::setOrganizationName("LocalVaultTests");
    QCoreApplication::setApplicationName("InterfaceCheck");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
    pv::applyAppearance();
    pv::MainWindow win;
    win.show();
    QApplication::processEvents();
    try {
        run(win, tmp);
        std::cout << "PASS vault interface\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}

