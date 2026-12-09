#pragma once

#include <QIcon>

class QComboBox;
class QLabel;

namespace pv {

QIcon themedIcon(const QString &resource);
void configureThemeSelectors(QComboBox *mode, QComboBox *accent, QLabel *saveError);

} // namespace pv
