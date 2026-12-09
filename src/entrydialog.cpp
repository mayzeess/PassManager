#include "entrydialog.h"
#include "fieldreveal.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include <limits>

namespace pv {

namespace {
const QStringList fieldNamePresets{
    QStringLiteral("Пароль"),
    QStringLiteral("Логин"),
    QStringLiteral("Имя"),
    QStringLiteral("Почта"),
    QStringLiteral("Секретное слово"),
    QStringLiteral("Код восстановления")
};

QPushButton *fieldMoveButton(const char *id, const QString &arrow, const QString &description) {
    auto *button = new QPushButton(arrow);
    button->setObjectName(QString::fromLatin1(id));
    button->setProperty("role", "fieldMove");
    button->setToolTip(description);
    button->setAccessibleName(description);
    button->setFixedWidth(32);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    button->setAutoDefault(true);
    return button;
}
}

class FieldRow final : public QFrame {
public:
    FieldRow(Vault &vault, const QUuid &entryId, const Field *field, const QString &initialName, QWidget *parent)
        : QFrame(parent), vault_(vault), entryId_(entryId), fieldId_(field ? field->id : QUuid()) {
        setObjectName("editorField");
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 10, 12, 12);
        auto *header = new QHBoxLayout;
        auto *picker = new QComboBox;
        picker->setObjectName("fieldNamePicker");
        picker->setAccessibleName(QStringLiteral("Название поля"));
        picker->setEditable(true);
        picker->setInsertPolicy(QComboBox::NoInsert);
        picker->setCompleter(nullptr);
        picker->addItems(fieldNamePresets);
        name_ = picker->lineEdit();
        name_->setObjectName("fieldName");
        name_->setPlaceholderText(QStringLiteral("Название поля"));
        name_->setAccessibleName(picker->accessibleName());
        name_->setMaxLength(4096);
        picker->setCurrentIndex(picker->findText(initialName));
        if (picker->currentIndex() < 0) name_->setText(initialName);
        setFocusProxy(picker);
        setFocusPolicy(picker->focusPolicy());
        moveUp = fieldMoveButton("moveFieldUp", QStringLiteral("↑"), QStringLiteral("Переместить поле вверх"));
        moveDown = fieldMoveButton("moveFieldDown", QStringLiteral("↓"), QStringLiteral("Переместить поле вниз"));
        remove = new QPushButton(QStringLiteral("Убрать поле"));
        remove->setObjectName("removeField");
        remove->setAutoDefault(false);
        header->addWidget(picker, 1);
        header->addWidget(moveUp);
        header->addWidget(moveDown);
        header->addWidget(remove);
        layout->addLayout(header);

        auto *valueRow = new QHBoxLayout;
        valueStack_ = new QStackedWidget;
        hidden_ = new QLineEdit;
        hidden_->setObjectName("maskedValue");
        hidden_->setAccessibleName(QStringLiteral("Значение поля"));
        hidden_->setEchoMode(QLineEdit::Password);
        hidden_->setMaxLength(std::numeric_limits<int>::max());
        hidden_->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
        hidden_->setPlaceholderText(field ? QStringLiteral("••••••••") : QStringLiteral("Значение"));
        if (field) hidden_->setToolTip(QStringLiteral("Введите новое значение, чтобы заменить сохранённое."));
        visible_ = new QPlainTextEdit;
        visible_->setObjectName("visibleValue");
        visible_->setPlaceholderText(QStringLiteral("Значение, можно в несколько строк"));
        visible_->setAccessibleName(QStringLiteral("Открытое значение поля"));
        visible_->setUndoRedoEnabled(false);
        visible_->setTabChangesFocus(true);
        visible_->setInputMethodHints(Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
        valueStack_->addWidget(hidden_);
        valueStack_->addWidget(visible_);
        valueStack_->setFixedHeight(hidden_->sizeHint().height() + 2);
        show_ = new QPushButton(QStringLiteral("Показать"));
        show_->setObjectName("toggleEditValue");
        show_->setAutoDefault(false);
        valueRow->addWidget(valueStack_, 1);
        valueRow->addWidget(show_, 0, Qt::AlignTop);
        layout->addLayout(valueRow);
        connect(hidden_, &QLineEdit::textEdited, this, [this] { changed_ = true; });
        connect(visible_, &QPlainTextEdit::textChanged, this, [this] { changed_ = true; });
        connect(show_, &QPushButton::clicked, this, [this] {
            try { toggle(); }
            catch (const Error &e) {
                QMessageBox::warning(this, QStringLiteral("Не удалось открыть поле"), e.message);
            }
        });
    }

    FieldEdit draft() const {
        FieldEdit result{fieldId_, name_->text(), std::nullopt};
        if (fieldId_.isNull() || changed_) {
            const QString text = valueStack_->currentIndex() == 0 ? hidden_->text() : visible_->toPlainText();
            result.replacement.emplace(text.toUtf8());
        }
        return result;
    }

    QPushButton *moveUp;
    QPushButton *moveDown;
    QPushButton *remove;

private:
    void toggle() {
        if (valueStack_->currentIndex() == 0) {
            if (!confirmFieldReveal(this)) return;
            QString text;
            if (!fieldId_.isNull() && !changed_) {
                const auto existing = vault_.readField(entryId_, fieldId_);
                text = existing.toText();
            } else {
                text = hidden_->text();
            }
            QSignalBlocker blocker(visible_);
            visible_->setPlainText(text);
            hidden_->setText({});
            valueStack_->setCurrentIndex(1);
            valueStack_->setFixedHeight(72);
            show_->setText(QStringLiteral("Скрыть"));
        } else {
            if (fieldId_.isNull() || changed_) hidden_->setText(visible_->toPlainText());
            QSignalBlocker blocker(visible_);
            visible_->clear();
            valueStack_->setCurrentIndex(0);
            valueStack_->setFixedHeight(hidden_->sizeHint().height() + 2);
            show_->setText(QStringLiteral("Показать"));
        }
    }

    Vault &vault_;
    QUuid entryId_;
    QUuid fieldId_;
    QLineEdit *name_;
    QLineEdit *hidden_;
    QPlainTextEdit *visible_;
    QStackedWidget *valueStack_;
    QPushButton *show_;
    bool changed_ = false;
};

EntryDialog::EntryDialog(Vault &vault, const QUuid &id, QWidget *parent)
    : QDialog(parent), vault_(vault), id_(id) {
    // Keep the dialog's Save/Cancel and keyboard handling inside the main window.
    setWindowFlags(Qt::Widget);
    setObjectName("entryDialog");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(10);
    auto *heading = new QLabel(id.isNull() ? QStringLiteral("Новая запись") : QStringLiteral("Изменить запись"));
    heading->setProperty("role", QStringLiteral("subheading"));
    layout->addWidget(heading);
    auto *titleLabel = new QLabel(QStringLiteral("Название записи"));
    title_ = new QLineEdit;
    title_->setObjectName("entryTitle");
    title_->setPlaceholderText(QStringLiteral("Отображаемое название записи"));
    title_->setMaxLength(4096);
    titleLabel->setBuddy(title_);
    layout->addWidget(titleLabel);
    layout->addWidget(title_);
    fieldScroll_ = new QScrollArea;
    fieldScroll_->setFrameShape(QFrame::NoFrame);
    fieldScroll_->setWidgetResizable(true);
    auto *content = new QWidget;
    fieldLayout_ = new QVBoxLayout(content);
    fieldLayout_->setContentsMargins(0, 0, 0, 0);
    fieldLayout_->setAlignment(Qt::AlignTop);
    fieldScroll_->setWidget(content);
    layout->addWidget(fieldScroll_, 1);
    auto *add = new QPushButton(QStringLiteral("+ Добавить поле"));
    add->setObjectName("addField");
    add->setAutoDefault(false);
    layout->addWidget(add, 0, Qt::AlignLeft);
    error_ = new QLabel;
    error_->setObjectName("formError");
    error_->setWordWrap(true);
    error_->hide();
    layout->addWidget(error_);
    auto *buttons = new QDialogButtonBox;
    auto *saveButton = buttons->addButton(QStringLiteral("Сохранить"), QDialogButtonBox::AcceptRole);
    saveButton->setObjectName("saveEntry");
    saveButton->setProperty("primary", true);
    saveButton->setDefault(true);
    buttons->addButton(QStringLiteral("Отмена"), QDialogButtonBox::RejectRole)->setObjectName("cancelEntry");
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { save(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(add, &QPushButton::clicked, this, [this] {
        auto *row = addField(nullptr);
        updateFieldControls();
        row->setFocus(Qt::TabFocusReason);
        scrollToField(row);
    });
    if (id.isNull()) {
        addField(nullptr);
    } else {
        const auto &entry = vault_.entry(id);
        title_->setText(entry.title);
        for (const auto &field : entry.fields) addField(&field);
    }
    updateFieldControls();
    setFocusProxy(title_);
}

FieldRow *EntryDialog::addField(const Field *field) {
    const QString name = field ? field->name : fieldNamePresets.value(nextPresetIndex_);
    if (nextPresetIndex_ < fieldNamePresets.size()) ++nextPresetIndex_;
    auto *row = new FieldRow(vault_, id_, field, name, this);
    fieldLayout_->addWidget(row);
    connect(row->moveUp, &QPushButton::clicked, this, [this, row] { moveField(row, -1); });
    connect(row->moveDown, &QPushButton::clicked, this, [this, row] { moveField(row, 1); });
    connect(row->remove, &QPushButton::clicked, this, [this, row] {
        fieldLayout_->removeWidget(row);
        row->hide();
        row->deleteLater();
        updateFieldControls();
    });
    return row;
}

FieldRow *EntryDialog::fieldAt(int index) const {
    return static_cast<FieldRow *>(fieldLayout_->itemAt(index)->widget());
}

void EntryDialog::moveField(FieldRow *row, int step) {
    const int from = fieldLayout_->indexOf(row);
    const int to = from + step;
    if (from < 0 || to < 0 || to >= fieldLayout_->count()) return;

    auto *arrow = step < 0 ? row->moveUp : row->moveDown;
    const bool hadFocus = arrow->hasFocus();
    fieldLayout_->insertItem(to, fieldLayout_->takeAt(from));
    updateFieldControls();
    if (hadFocus && !arrow->isEnabled()) row->setFocus(Qt::OtherFocusReason);
    scrollToField(row);
}

void EntryDialog::updateFieldControls() {
    QWidget *previous = title_;
    const int count = fieldLayout_->count();
    for (int i = 0; i < count; ++i) {
        auto *row = fieldAt(i);
        row->moveUp->setEnabled(i > 0);
        row->moveDown->setEnabled(i + 1 < count);
        QWidget::setTabOrder(previous, row);
        previous = row;
    }
}

void EntryDialog::scrollToField(FieldRow *row) {
    // The scroll range and row positions update on the next layout pass.
    QTimer::singleShot(0, row, [this, row] {
        if (row->isVisible()) fieldScroll_->ensureWidgetVisible(row, 0, 8);
    });
}

void EntryDialog::save() {
    try {
        std::vector<FieldEdit> fields;
        const int count = fieldLayout_->count();
        fields.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) fields.push_back(fieldAt(i)->draft());
        id_ = vault_.saveEntry(id_, title_->text(), fields);
        accept();
    } catch (const Error &e) {
        error_->setText(e.message);
        error_->show();
    }
}

} // namespace pv

