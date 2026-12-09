#include "mainwindow.h"

#include <QApplication>
#include <QColor>
#include <QFile>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>

#ifdef Q_OS_WIN
#include <QPlatformSurfaceEvent>
#include <QWindow>
#include <qt_windows.h>
#endif

namespace pv {
namespace {

#ifdef Q_OS_WIN
// Qt 5 paints the client area. Windows paints the caption of each native window.
class DarkTitleBars final : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override {
        if (event->type() != QEvent::PlatformSurface)
            return false;

        auto *window = qobject_cast<QWindow *>(object);
        const auto *surface = static_cast<QPlatformSurfaceEvent *>(event);
        if (!window || surface->surfaceEventType() != QPlatformSurfaceEvent::SurfaceCreated
            || (window->type() != Qt::Window && window->type() != Qt::Dialog))
            return false;

        using SetWindowAttribute = HRESULT (WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
        static const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static const auto setAttribute = dwm
            ? reinterpret_cast<SetWindowAttribute>(GetProcAddress(dwm, "DwmSetWindowAttribute"))
            : nullptr;
        if (setAttribute) {
            constexpr DWORD immersiveDarkMode = 20;
            const BOOL enabled = TRUE;
            setAttribute(reinterpret_cast<HWND>(window->winId()), immersiveDarkMode, &enabled, sizeof(enabled));
        }
        return false;
    }
};
#endif

QPalette darkPalette() {
    QPalette p;
    p.setColor(QPalette::Window,          QColor("#08080a"));
    p.setColor(QPalette::WindowText,      QColor("#e9e5ed"));
    p.setColor(QPalette::Base,            QColor("#0c0c0f"));
    p.setColor(QPalette::AlternateBase,   QColor("#17171b"));
    p.setColor(QPalette::Text,            QColor("#f2eef4"));
    p.setColor(QPalette::Button,          QColor("#211e24"));
    p.setColor(QPalette::ButtonText,      QColor("#ebe6ef"));
    p.setColor(QPalette::BrightText,      QColor("#ffffff"));
    p.setColor(QPalette::Light,           QColor("#504954"));
    p.setColor(QPalette::Midlight,        QColor("#39353e"));
    p.setColor(QPalette::Mid,             QColor("#322e36"));
    p.setColor(QPalette::Dark,            QColor("#1b191e"));
    p.setColor(QPalette::Shadow,          QColor("#050506"));
    p.setColor(QPalette::Highlight,       QColor("#65406d"));
    p.setColor(QPalette::HighlightedText, QColor("#fff6fc"));
    p.setColor(QPalette::PlaceholderText, QColor("#a198a8"));
    p.setColor(QPalette::Link,            QColor("#cfa9fa"));
    p.setColor(QPalette::LinkVisited,     QColor("#efa4d2"));
    p.setColor(QPalette::ToolTipBase,     QColor("#241f28"));
    p.setColor(QPalette::ToolTipText,     QColor("#f6edf6"));

    const QColor disabledText("#8d8593");
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Button, QColor("#19171c"));
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor("#3b303e"));
    return p;
}

} // namespace

void applyAppearance() {
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QFont font;
    font.setFamilies({QStringLiteral("Inter"), QStringLiteral("Segoe UI"), QStringLiteral("Arial")});
    font.setPointSize(10);
    QApplication::setFont(font);
    QApplication::setPalette(darkPalette());

    QString style = QString::fromLatin1(R"QSS(
        QMainWindow, QDialog { background: palette(window); }

        QFrame#loginCard {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
                stop:0 #211a25, stop:0.38 #141317, stop:1 #101013);
            border: 1px solid #413646;
            border-top-color: #67506d;
            border-radius: 14px;
        }
        QFrame#listCard, QFrame#settingsCard, QTextBrowser#helpText, QScrollArea#details, QDialog#entryDialog {
            background: #111114;
            border: 1px solid #302c33;
            border-radius: 11px;
        }
        QWidget#detailBody, QDialog#entryDialog QScrollArea,
        QDialog#entryDialog QScrollArea > QWidget#qt_scrollarea_viewport,
        QDialog#entryDialog QScrollArea > QWidget#qt_scrollarea_viewport > QWidget {
            background: #111114;
            border: none;
        }
        QScrollArea#details { padding: 2px; }
        QScrollArea#details > QWidget#qt_scrollarea_viewport { background: transparent; }
        QWidget#detailBody { border-radius: 8px; }
        QFrame#fieldCard, QFrame#editorField {
            background: #19181c;
            border: 1px solid #363138;
            border-radius: 8px;
        }
        QLabel { background: transparent; }
        QLabel[role="heading"] { color: #faf6fa; font-size: 19pt; font-weight: bold; }
        QLabel#catLogo { image: url(:/vault.png); image-position: center; }
        QLabel#loginTitle { font-size: 22pt; font-weight: bold; }
        QLabel[role="subheading"] { color: #f5eff7; font-size: 15pt; font-weight: bold; }
        QLabel#emptyEntryList { color: #aca3b1; font-size: 12pt; font-weight: normal; }
        QLabel[role="muted"] { color: #bcb3c2; }
        QLabel#vaultFileName {
            color: #c9b9d1;
            background: #1a171d;
            border: 1px solid #38303e;
            border-radius: 6px;
            padding: 3px 7px;
        }
        QLabel[role="field"] { color: #d3b3e4; font-weight: bold; }
        QLabel#fieldValue {
            color: #f3eef4;
            font-family: Consolas, "DejaVu Sans Mono", monospace;
            font-size: 11pt;
            padding: 2px 0;
        }
        QLabel#authError, QLabel#formError, QLabel#settingsError {
            color: #ffb6ca;
            background: #291a21;
            border-left: 3px solid #e593ad;
            border-radius: 3px;
            padding: 5px 8px;
        }

        QPushButton, QToolButton {
            color: palette(button-text);
            background: #201e23;
            border: 1px solid #403a44;
            border-radius: 7px;
            padding: 6px 11px;
        }
        QPushButton:hover, QToolButton:hover { background: #2b2630; border-color: #726477; }
        QPushButton:pressed, QToolButton:pressed { background: #312736; }
        QPushButton:checked { background: #302336; color: #efd4fa; border-color: #805d8b; }
        QPushButton:focus, QToolButton:focus { border-color: #e2b4fb; }
        QPushButton[role="fieldMove"] { padding: 0; font-size: 13pt; font-weight: bold; }
        QPushButton[role="fieldMove"]:enabled { color: #dec2eb; }
        QPushButton[role="fieldMove"]:disabled { color: #746b79; }
        QToolButton#openSettings, QToolButton#loginHelp, QToolButton#vaultHelp { padding: 0; border-radius: 10px; }
        QToolButton#openSettings:hover, QToolButton#loginHelp:hover, QToolButton#vaultHelp:hover {
            background: #2b2230; border-color: #a983bc;
        }
        QToolButton#loginHelp, QToolButton#vaultHelp { color: #dbc0eb; font-size: 15pt; font-weight: bold; }
        QCheckBox#confirmBeforeReveal { spacing: 10px; color: #f3eef4; font-weight: bold; }
        QPushButton:disabled, QToolButton:disabled {
            background: #18171b; border-color: #302c32; color: #918996;
        }
        QPushButton#modeOpen, QPushButton#modeCreate {
            background: #17151a; color: #bcb3c0;
            border: 1px solid #353038;
            border-radius: 6px;
        }
        QPushButton#modeOpen:hover, QPushButton#modeCreate:hover { background: #26202a; }
        QPushButton#modeOpen:checked, QPushButton#modeCreate:checked {
            background: #32253a; border-color: #8c6b98; color: #f0d7fa;
        }
        QPushButton#modeOpen:focus, QPushButton#modeCreate:focus { border-color: #e2b4fb; }

        QPushButton[primary="true"] {
            color: #1a1020;
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                stop:0 #be9cf4, stop:1 #e8a3cd);
            border: 1px solid #d5a5df;
            font-weight: bold;
        }
        QPushButton[primary="true"]:hover {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                stop:0 #d0afff, stop:1 #f5b5da);
        }
        QPushButton[primary="true"]:pressed { background: #bb8fcb; }
        QPushButton[primary="true"]:focus { border: 2px solid #fff3ff; padding: 5px 10px; }
        QPushButton[primary="true"]:disabled { background: #312a35; color: #aa9daf; border-color: #504455; }

        QPushButton#deleteEntry { color: #f6a8c0; background: #241a20; border-color: #5b3946; }
        QPushButton#deleteEntry:hover { background: #37212c; border-color: #976279; }
        QPushButton#deleteEntry:pressed { background: #452634; }
        QPushButton#deleteEntry:focus { border-color: #ffc2d7; }
        QPushButton#backupVault, QPushButton#closeVault { padding: 6px 9px; }

        QLineEdit, QPlainTextEdit, QComboBox {
            background: palette(base); color: palette(text);
            border: 1px solid #49414c;
            border-radius: 6px;
            padding: 6px 9px;
            selection-background-color: #65406d;
            selection-color: #fff6fc;
        }
        QLineEdit:hover, QPlainTextEdit:hover, QComboBox:hover { border-color: #6d6074; }
        QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus, QComboBox:on {
            border-color: #ce9df2;
            background-color: #121015;
        }
        QLineEdit:disabled, QPlainTextEdit:disabled, QComboBox:disabled { color: #918996; border-color: #332e36; }
        QComboBox { padding-right: 28px; }
        QComboBox QLineEdit#fieldName { background: transparent; border: 0; padding: 0; }
        QComboBox QAbstractItemView {
            background: #1a181d; color: #eee8f1;
            border: 1px solid #625268; border-radius: 5px; padding: 3px;
            outline: 0; selection-background-color: #4a3254; selection-color: #fff5ff;
        }
        QComboBox QAbstractItemView::item { min-height: 1.4em; padding: 2px 6px; }

        QListWidget#entryList {
            activate-on-singleclick: 0;
            background: #111114;
            border: 1px solid transparent;
            border-radius: 7px;
            outline: 0;
        }
        QListWidget#entryList::item {
            color: #e3dfe7; background: #19181c;
            border: 1px solid #302d34;
            border-left: 3px solid #38343c;
            border-radius: 6px;
            margin: 2px 1px; padding: 9px 10px;
        }
        QListWidget#entryList::item:hover { background: #211e25; border-color: #56475e; }
        QListWidget#entryList::item:selected {
            color: #fcf0ff;
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                stop:0 #33253d, stop:1 #241e29);
            border-color: #684e70; border-left-color: #d7a1f2;
        }
        QListWidget#entryList::item:selected:focus { border-color: #a884af; border-left-color: #edb6e0; }

        QToolButton#quickCopy {
            background: #26202b; color: #efd3f3; border-color: #65506d;
            padding: 8px 26px; font-weight: bold;
        }
        QToolButton#quickCopy:hover, QToolButton#quickCopy:open {
            background: #352a3c; border-color: #9474a1;
        }
        QToolButton#quickCopy:focus { border-color: #e2b4fb; }
        QToolButton#quickCopy:disabled { background: #19171c; color: #918996; border-color: #332f37; }
        QMenu {
            background: #18161b; color: #ece6ef;
            border: 1px solid #64546b; border-radius: 7px; padding: 4px;
        }
        QToolButton#quickCopy QMenu, QListWidget#entryList QMenu { menu-scrollable: 1; }
        QMenu::item { padding: 7px 12px; border-radius: 4px; }
        QMenu::item:selected { background: #433047; color: #fff3ff; }
        QMenu::item:disabled { color: #938b99; }
        QMenu::separator { height: 1px; background: #3b333e; margin: 3px 6px; }
        QLabel[role="copyTitle"], QLabel[role="copyTitle"]:disabled {
            background: #251e29; color: #dcbae9; font-weight: bold;
            border-bottom: 1px solid #49384e; border-radius: 4px;
            padding: 7px 12px; margin-bottom: 3px;
        }
        QToolTip { color: #f6edf6; background: #241f28; border: 1px solid #65566b; padding: 4px 7px; }
        QAbstractScrollArea::corner { background: #131215; }
        QStatusBar { background: palette(window); color: #d0bbd8; }
        QStatusBar::item { border: none; }
    )QSS");

    if (QFile::exists(QStringLiteral(":/theme/mark.png"))) {
        style += QString::fromLatin1(R"QSS(
            QCheckBox#confirmBeforeReveal::indicator { width: 34px; height: 20px; }
            QCheckBox#confirmBeforeReveal::indicator:unchecked { image: url(:/theme/switch-off.png); }
            QCheckBox#confirmBeforeReveal::indicator:checked { image: url(:/theme/switch-on.png); }
            QLineEdit#entrySearch {
                background-image: url(:/theme/search.png);
                background-repeat: no-repeat; background-position: left center;
                padding-left: 32px;
            }
            QComboBox::drop-down {
                subcontrol-origin: border; subcontrol-position: center right;
                width: 26px; border: none;
            }
            QComboBox::down-arrow { image: url(:/theme/chevron.png); width: 12px; height: 12px; }
            QToolButton#quickCopy {
                qproperty-toolButtonStyle: ToolButtonTextBesideIcon;
                qproperty-icon: url(:/theme/copy.png); qproperty-iconSize: 16px 16px;
            }
            QToolButton#quickCopy::menu-indicator {
                image: url(:/theme/chevron.png);
                subcontrol-origin: border; subcontrol-position: center right;
                right: 12px; width: 12px; height: 12px;
            }
        )QSS");
    }
    qApp->setStyleSheet(style);

#ifdef Q_OS_WIN
    qApp->installEventFilter(new DarkTitleBars(qApp));
#endif
}

} // namespace pv
