#pragma once

#include "appsettings.h"
#include <QAbstractButton>
#include <QMessageBox>

namespace pv {

inline bool confirmFieldReveal(QWidget *parent) {
    if (!settings::confirmBeforeReveal()) return true;

    QMessageBox prompt(QMessageBox::Question, QStringLiteral("Показать поле"),
                       QStringLiteral("Показать это поле? Его значение будет видно на экране."),
                       QMessageBox::Yes | QMessageBox::Cancel, parent);
    prompt.button(QMessageBox::Yes)->setText(QStringLiteral("Показать"));
    prompt.button(QMessageBox::Cancel)->setText(QStringLiteral("Отмена"));
    prompt.setDefaultButton(QMessageBox::Cancel);
    prompt.setEscapeButton(QMessageBox::Cancel);
    return prompt.exec() == QMessageBox::Yes;
}

} // namespace pv
