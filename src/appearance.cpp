#include "appearance.h"
#include "mainwindow.h"

#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QFont>
#include <QIconEngine>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QSettings>
#include <QStyleFactory>

#ifdef Q_OS_WIN
#include <QPlatformSurfaceEvent>
#include <QWindow>
#include <qt_windows.h>
#endif

namespace pv {
namespace {

struct Accent {
    const char *id;
    const char *label;
    const char *onDark;
    const char *onLight;
    const char *gradientDark;
    const char *gradientLight;
};

const Accent accents[] = {
    {"purple", "Фиолетовый", "#c4a2f1", "#713ca4", "#e8a6cd", "#914d86"},
    {"yellow", "Жёлтый", "#edcc64", "#805c00", "#f4dd95", "#916c08"},
    {"turquoise", "Бирюзовый", "#68d8c8", "#006e65", "#a0eadb", "#007a70"},
    {"red", "Красный", "#f39398", "#ab3946", "#ffb3aa", "#b63e49"},
    {"blue", "Синий", "#91b8ff", "#305fa9", "#a7ceff", "#3c6fb3"},
    {"orange", "Оранжевый", "#f3aa72", "#994d15", "#ffcc99", "#a85820"}
};

struct Theme {
    bool light;
    const Accent &accent;

    bool lightYellow() const { return light && QLatin1String(accent.id) == QLatin1String("yellow"); }
};

const Accent &findAccent(const QString &id) {
    for (const auto &accent : accents)
        if (id == QLatin1String(accent.id)) return accent;
    return accents[0];
}

const QString modeKey = QStringLiteral("preferences/themeMode");
const QString accentKey = QStringLiteral("preferences/themeAccent");

Theme savedTheme() {
    const QSettings settings;
    return {settings.value(modeKey).toString() == QLatin1String("light"),
            findAccent(settings.value(accentKey).toString())};
}

QColor blend(const QColor &surface, const QColor &ink, qreal amount) {
    return QColor::fromRgbF(surface.redF() + (ink.redF() - surface.redF()) * amount,
                            surface.greenF() + (ink.greenF() - surface.greenF()) * amount,
                            surface.blueF() + (ink.blueF() - surface.blueF()) * amount);
}

QPalette makePalette(const Theme &theme) {
    const bool light = theme.light;
    const QColor window(light ? "#f3f3f6" : "#08080a");
    const QColor card(light ? "#ffffff" : "#111114");
    const QColor control(light ? "#f5f5f7" : "#211f24");
    const QColor text(light ? "#26242c" : "#eeeaf1");
    const QColor muted(light ? "#625d68" : "#b0a9b7");
    const QColor accent(light ? theme.accent.onLight : theme.accent.onDark);
    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Base, light ? QColor("#ffffff") : QColor("#0c0c0f"));
    p.setColor(QPalette::AlternateBase, light ? QColor("#f7f7f9") : QColor("#19181c"));
    p.setColor(QPalette::Button, control);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::Dark, light ? QColor("#95919b") : QColor("#1b191e"));
    p.setColor(QPalette::Mid, light ? QColor("#c9c7ce") : QColor("#403b45"));
    p.setColor(QPalette::Midlight, blend(card, text, light ? 0.45 : 0.36));
    p.setColor(QPalette::Light, blend(control, text, 0.07));
    p.setColor(QPalette::Shadow, light ? QColor("#aaa6af") : QColor("#050506"));
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, theme.lightYellow() ? QColor("#f3ce54") : accent);
    p.setColor(QPalette::HighlightedText, light && !theme.lightYellow() ? QColor("#ffffff") : QColor("#18131d"));
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Link, accent);
    p.setColor(QPalette::LinkVisited, light ? QColor(theme.accent.gradientLight) : QColor(theme.accent.gradientDark));
    p.setColor(QPalette::ToolTipBase, card);
    p.setColor(QPalette::ToolTipText, text);
    const QColor disabled(light ? "#77727e" : "#96909c");
    for (auto role : {QPalette::WindowText, QPalette::ButtonText, QPalette::Text, QPalette::Link})
        p.setColor(QPalette::Disabled, role, disabled);
    p.setColor(QPalette::Disabled, QPalette::Button, blend(window, control, 0.6));
    p.setColor(QPalette::Disabled, QPalette::Highlight, blend(card, accent, 0.24));
    return p;
}

QIcon colorSample(const Accent &accent) {
    QPixmap sample(32, 32);
    sample.setDevicePixelRatio(2);
    sample.fill(Qt::transparent);
    QPainter painter(&sample);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(blend(QColor(accent.onDark), QColor(accent.onLight), 0.30));
    painter.setPen(QPen(QColor(accent.onLight), 1));
    painter.drawEllipse(QRectF(2, 2, 12, 12));
    painter.end();
    return QIcon(sample);
}

// Use the existing artwork as an alpha mask. Obtain the color at paint time so
// icons already attached to widgets follow the current application palette.
class ThemeIcon final : public QIconEngine {
public:
    explicit ThemeIcon(const QString &resource) : image_(resource) {}
    QIconEngine *clone() const override { return new ThemeIcon(*this); }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        const qreal dpr = painter->device()->devicePixelRatioF();
        const QSize size = rect.size() * dpr;
        QPixmap pixmap = image_.pixmap(size, QIcon::Normal, state);
        if (pixmap.isNull()) return;
        const QSize fitted = pixmap.size().scaled(rect.size(), Qt::KeepAspectRatio);
        QRect target(QPoint(), fitted);
        target.moveCenter(rect.center());
        const auto group = mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active;
        QPainter tint(&pixmap);
        tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
        tint.fillRect(pixmap.rect(), QApplication::palette().color(group, QPalette::Link));
        tint.end();
        painter->save();
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawPixmap(target, pixmap);
        painter->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, result.rect(), mode, state);
        return result;
    }

private:
    QIcon image_;
};

#ifdef Q_OS_WIN
class TitleBars final : public QObject {
public:
    using QObject::QObject;

    void setDark(bool dark) {
        dark_ = dark;
        for (auto *window : QGuiApplication::topLevelWindows())
            if (window->handle()) update(window);
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override {
        if (event->type() == QEvent::PlatformSurface &&
            static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
            if (auto *window = qobject_cast<QWindow *>(object)) update(window);
        }
        return false;
    }

private:
    void update(QWindow *window) const {
        if (window->type() != Qt::Window && window->type() != Qt::Dialog) return;
        using SetWindowAttribute = HRESULT (WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
        static const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static const auto setAttribute = dwm
            ? reinterpret_cast<SetWindowAttribute>(GetProcAddress(dwm, "DwmSetWindowAttribute")) : nullptr;
        if (setAttribute) {
            constexpr DWORD immersiveDarkMode = 20;
            const BOOL enabled = dark_ ? TRUE : FALSE;
            setAttribute(reinterpret_cast<HWND>(window->winId()), immersiveDarkMode, &enabled, sizeof(enabled));
        }
    }
    bool dark_ = true;
};
#endif

QString styleSheet(const Theme &theme, const QPalette &palette) {
    QString css = QString::fromLatin1(R"QSS(
        QMainWindow, QDialog { background: palette(window); }
        QFrame#loginCard {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 @tint, stop:0.6 @card, stop:1 @card);
            border: 1px solid @rim; border-top-color: @edge; border-radius: 14px;
        }
        QFrame#listCard, QFrame#groupsCard, QFrame#groupMembersCard, QFrame#settingsCard, QTextBrowser#helpText, QScrollArea#details, QDialog#entryDialog {
            background: @card; border: 1px solid palette(mid); border-radius: 11px;
        }
        QWidget#detailBody, QDialog#entryDialog QScrollArea,
        QDialog#entryDialog QScrollArea > QWidget#qt_scrollarea_viewport,
        QDialog#entryDialog QScrollArea > QWidget#qt_scrollarea_viewport > QWidget { background: @card; border: none; }
        QScrollArea#details { padding: 2px; }
        QScrollArea#details > QWidget#qt_scrollarea_viewport { background: transparent; }
        QWidget#detailBody { border-radius: 8px; }
        QFrame#fieldCard, QFrame#editorField {
            background: palette(alternate-base); border: 1px solid palette(mid); border-radius: 8px;
        }
        QLabel { background: transparent; }
        QLabel[role="heading"] { font-size: 19pt; font-weight: bold; }
        QLabel[role="subheading"] { font-size: 15pt; font-weight: bold; }
        QLabel#catLogo { image: url(:/vault.png); image-position: center; }
        QLabel#loginTitle { color: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 @accent, stop:1 @end); font-size: 22pt; font-weight: bold; }
        QLabel#emptyEntryList { color: @muted; font-size: 12pt; font-weight: normal; }
        QLabel[role="muted"] { color: @muted; }
        QLabel#vaultFileName { color: @ink; background: @tint; border: 1px solid @rim; border-radius: 6px; padding: 3px 7px; }
        QLabel[role="field"] { color: @ink; font-weight: bold; }
        QLabel[role="settingTitle"] { font-weight: bold; }
        QLabel#fieldValue { font-family: Consolas, "DejaVu Sans Mono", monospace; font-size: 11pt; padding: 2px 0; }
        QLabel#authError, QLabel#formError, QLabel#settingsError {
            color: @danger; background: @alert; border-left: 3px solid @danger; border-radius: 3px; padding: 5px 8px;
        }
        QPushButton, QToolButton {
            color: palette(button-text); background: palette(button); border: 1px solid palette(mid);
            border-radius: 7px; padding: 6px 11px;
        }
        QPushButton:hover, QToolButton:hover { background: @tint; border-color: @edge; }
        QPushButton:pressed, QToolButton:pressed { background: @selected; }
        QPushButton:checked, QToolButton#openHome:checked, QToolButton#openFavorites:checked, QToolButton#openGroups:checked { background: @selected; color: @ink; border-color: @edge; }
        QPushButton:focus, QToolButton:focus, QToolButton#openHome:focus, QToolButton#openFavorites:focus, QToolButton#openGroups:focus { border-color: @accent; }
        QPushButton[role="fieldMove"] { padding: 0; font-size: 13pt; font-weight: bold; }
        QPushButton[role="fieldMove"]:enabled { color: @ink; }
        QToolButton#openSettings, QToolButton#openHome, QToolButton#openFavorites, QToolButton#openGroups, QToolButton#loginHelp, QToolButton#vaultHelp { padding: 0; border-radius: 10px; }
        QToolButton#loginHelp, QToolButton#vaultHelp { color: @accent; font-size: 15pt; font-weight: bold; }

        QCheckBox#confirmBeforeReveal { spacing: 10px; font-weight: bold; }
        QCheckBox#confirmBeforeReveal::indicator { width: 34px; height: 20px; border: none; background: transparent; }
        QPushButton:disabled, QToolButton:disabled { background: @inactive; border-color: palette(mid); color: @disabled; }
        QPushButton#modeOpen, QPushButton#modeCreate { border-radius: 6px; }
        QPushButton#modeOpen:checked, QPushButton#modeCreate:checked { background: @selected; border-color: @edge; color: @ink; }
        QPushButton#modeOpen:focus, QPushButton#modeCreate:focus { border-color: @accent; }
        QPushButton[primary="true"] {
            color: @onAccent; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 @fill, stop:1 @fillEnd);
            border: 1px solid @edge; font-weight: bold;
        }
        QPushButton[primary="true"]:hover { background: @fillEnd; }
        QPushButton[primary="true"]:pressed { background: @fill; }
        QPushButton[primary="true"]:focus { border: 2px solid palette(text); padding: 5px 10px; }
        QPushButton[primary="true"]:disabled { background: @inactive; color: @disabled; border-color: palette(mid); }
        QPushButton#deleteEntry, QPushButton#deleteSelected:enabled, QPushButton#confirmDeletion { color: @danger; background: @alert; border-color: @alertEdge; }
        QPushButton#deleteEntry:hover, QPushButton#deleteEntry:focus, QPushButton#deleteSelected:enabled:hover, QPushButton#deleteSelected:focus, QPushButton#confirmDeletion:hover, QPushButton#confirmDeletion:focus { border-color: @danger; }
        QPushButton#backupVault, QPushButton#closeVault { padding: 6px 9px; }
        QLineEdit, QPlainTextEdit, QComboBox {
            background: palette(base); color: palette(text); border: 1px solid palette(mid); border-radius: 6px; padding: 6px 9px;
            selection-background-color: @fill; selection-color: @onAccent;
        }
        QLineEdit:hover, QPlainTextEdit:hover, QComboBox:hover { border-color: @edge; }
        QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus, QComboBox:on { border-color: @accent; }
        QLineEdit:disabled, QPlainTextEdit:disabled, QComboBox:disabled { color: @disabled; background: @inactive; }
        QComboBox { padding-right: 24px; }
        QComboBox QLineEdit#fieldName { background: transparent; border: 0; padding: 0; }
        QComboBox QAbstractItemView {
            background: @card; color: palette(text); border: 1px solid @edge; border-radius: 5px; padding: 3px;
            outline: 0; selection-background-color: @fill; selection-color: @onAccent;
        }
        QComboBox QAbstractItemView::item { min-height: 1.4em; padding: 2px 6px; }
        QListWidget#entryList, QListWidget#groupList, QListWidget#groupMemberList, QListWidget#bulkEntryList { activate-on-singleclick: 0; background: @card; border: 1px solid transparent; border-radius: 7px; outline: 0; }
        QListWidget#entryList::item, QListWidget#groupList::item, QListWidget#groupMemberList::item, QListWidget#bulkEntryList::item {
            color: palette(text); background: palette(alternate-base); border: 1px solid palette(mid);
            border-left: 3px solid palette(mid); border-radius: 6px; margin: 2px 1px; padding: 9px 10px;
        }
        QListWidget#entryList::item:hover, QListWidget#groupList::item:hover, QListWidget#groupMemberList::item:hover, QListWidget#bulkEntryList::item:hover { background: @tint; border-color: @rim; }
        QListWidget#entryList::item:selected, QListWidget#groupList::item:selected, QListWidget#groupMemberList::item:selected, QListWidget#bulkEntryList::item:selected {
            color: @selectedInk; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 @selected, stop:1 @tint);
            border-color: @edge; border-left-color: @accent;
        }
        QListWidget#entryList::item:selected:focus, QListWidget#groupList::item:selected:focus, QListWidget#groupMemberList::item:selected:focus, QListWidget#bulkEntryList::item:selected:focus { border-color: @accent; }
        QToolButton#quickCopy { background: @tint; color: @ink; border-color: @rim; padding: 8px 26px; font-weight: bold; }
        QToolButton#quickCopy:hover, QToolButton#quickCopy:open { background: @selected; border-color: @edge; }
        QToolButton#quickCopy:focus { border-color: @accent; }
        QToolButton#quickCopy:disabled { background: @inactive; color: @disabled; border-color: palette(mid); }
        QToolButton#quickCopy::menu-indicator { subcontrol-origin: padding; subcontrol-position: center right; right: 10px; }
        QMenu { background: @card; color: palette(text); border: 1px solid @edge; border-radius: 7px; padding: 4px; }
        QToolButton#quickCopy QMenu, QListWidget#entryList QMenu { menu-scrollable: 1; }
        QMenu::item { padding: 7px 12px; border-radius: 4px; }
        QMenu::item:selected { background: @selected; color: @selectedInk; border-radius: 4px; }
        QMenu::item:disabled { color: @disabled; }
        QMenu::separator { height: 1px; background: palette(mid); margin: 3px 6px; }
        QLabel[role="copyTitle"], QLabel[role="copyTitle"]:disabled {
            background: @tint; color: @ink; font-weight: bold; border-bottom: 1px solid @rim; border-radius: 4px; padding: 7px 12px; margin-bottom: 3px;
        }
        QToolTip { color: palette(tool-tip-text); background: palette(tool-tip-base); border: 1px solid @edge; padding: 4px 7px; }
        QAbstractScrollArea::corner { background: @card; }
        QStatusBar { background: palette(window); color: @ink; }
        QStatusBar::item { border: none; }
    )QSS");
    const QColor card(theme.light ? "#ffffff" : "#111114");
    const QColor accent = palette.color(QPalette::Link);
    const QColor text = palette.color(QPalette::Text);
    const QColor danger(theme.light ? "#982f44" : "#f4a5b6");
    css.replace(QStringLiteral("@card"), card.name());
    css.replace(QStringLiteral("@accent"), accent.name());
    css.replace(QStringLiteral("@end"), palette.color(QPalette::LinkVisited).name());
    css.replace(QStringLiteral("@onAccent"), palette.color(QPalette::HighlightedText).name());
    css.replace(QStringLiteral("@fillEnd"), theme.lightYellow() ? QStringLiteral("#f8de85") : palette.color(QPalette::LinkVisited).name());
    css.replace(QStringLiteral("@fill"), palette.color(QPalette::Highlight).name());
    css.replace(QStringLiteral("@tint"), blend(card, accent, theme.light ? 0.06 : 0.10).name());
    css.replace(QStringLiteral("@selectedInk"), text.name());
    css.replace(QStringLiteral("@selected"), blend(card, accent, theme.light ? 0.15 : 0.20).name());
    css.replace(QStringLiteral("@rim"), blend(palette.color(QPalette::Mid), accent, 0.24).name());
    css.replace(QStringLiteral("@edge"), blend(palette.color(QPalette::Mid), accent, 0.66).name());
    css.replace(QStringLiteral("@ink"), blend(accent, text, 0.16).name());
    css.replace(QStringLiteral("@muted"), palette.color(QPalette::PlaceholderText).name());
    css.replace(QStringLiteral("@inactive"), palette.color(QPalette::Disabled, QPalette::Button).name());
    css.replace(QStringLiteral("@disabled"), palette.color(QPalette::Disabled, QPalette::ButtonText).name());
    css.replace(QStringLiteral("@danger"), danger.name());
    css.replace(QStringLiteral("@alertEdge"), blend(card, danger, 0.50).name());
    css.replace(QStringLiteral("@alert"), blend(card, danger, 0.09).name());
    return css;
}

void applyTheme(const Theme &theme) {
    const QPalette palette = makePalette(theme);
    QApplication::setPalette(palette);
    qApp->setStyleSheet(styleSheet(theme, palette));
#ifdef Q_OS_WIN
    static auto *titleBars = [] {
        auto *filter = new TitleBars(qApp);
        qApp->installEventFilter(filter);
        return filter;
    }();
    titleBars->setDark(!theme.light);
#endif
}

} // namespace

QIcon themedIcon(const QString &resource) {
    return QIcon(new ThemeIcon(resource));
}

void applyAppearance() {
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QFont font;
    font.setFamilies({QStringLiteral("Inter"), QStringLiteral("Segoe UI"), QStringLiteral("Arial")});
    font.setPointSize(10);
    QApplication::setFont(font);
    applyTheme(savedTheme());
}

void configureThemeSelectors(QComboBox *mode, QComboBox *accent, QLabel *saveError) {
    mode->addItem(QStringLiteral("Тёмная"), QStringLiteral("dark"));
    mode->addItem(QStringLiteral("Светлая"), QStringLiteral("light"));
    for (const auto &choice : accents)
        accent->addItem(colorSample(choice), QString::fromUtf8(choice.label), QString::fromLatin1(choice.id));
    const auto theme = savedTheme();
    mode->setCurrentIndex(theme.light ? 1 : 0);
    accent->setCurrentIndex(accent->findData(QString::fromLatin1(theme.accent.id)));

    const auto update = [mode, accent, saveError] {
        const QString modeId = mode->currentData().toString();
        const QString accentId = accent->currentData().toString();
        QSettings settings;
        settings.setValue(modeKey, modeId);
        settings.setValue(accentKey, accentId);
        settings.sync();
        applyTheme({modeId == QLatin1String("light"), findAccent(accentId)});
        saveError->setVisible(settings.status() != QSettings::NoError);
    };
    QObject::connect(mode, QOverload<int>::of(&QComboBox::currentIndexChanged), mode, update);
    QObject::connect(accent, QOverload<int>::of(&QComboBox::currentIndexChanged), accent, update);
}

} // namespace pv
