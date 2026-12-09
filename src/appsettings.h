#pragma once

#include <QSettings>

namespace pv::settings {

inline const QString confirmBeforeRevealKey = QStringLiteral("preferences/confirmBeforeReveal");

inline bool confirmBeforeReveal() {
    return QSettings().value(confirmBeforeRevealKey, true).toBool();
}

inline bool saveConfirmBeforeReveal(bool enabled) {
    QSettings preferences;
    preferences.setValue(confirmBeforeRevealKey, enabled);
    preferences.sync();
    return preferences.status() == QSettings::NoError;
}

} // namespace pv::settings
