#pragma once

#include "vault.h"
#include <QDialog>

class QLabel;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;

namespace pv {
class FieldRow;

class EntryDialog final : public QDialog {
public:
    EntryDialog(Vault &vault, const QUuid &id, QWidget *parent);
    QUuid savedId() const { return id_; }
private:
    FieldRow *addField(const Field *field);
    FieldRow *fieldAt(int index) const;
    void moveField(FieldRow *row, int step);
    void updateFieldControls();
    void scrollToField(FieldRow *row);
    void save();

    Vault &vault_;
    QUuid id_;
    QLineEdit *title_;
    QLabel *error_;
    QScrollArea *fieldScroll_;
    QVBoxLayout *fieldLayout_;
    int nextPresetIndex_ = 0;
};
}

