#include "mainwindow.h"
#include <QApplication>
#include <QIcon>
#include <QLibraryInfo>
#include <QTranslator>

int main(int argc, char **argv) {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("LocalVault"));
    app.setApplicationName(QStringLiteral("PasswordVault"));
    app.setApplicationDisplayName(QStringLiteral("pass manager"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setWindowIcon(QIcon(QStringLiteral(":/vault.png")));
    QTranslator qtRussian;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const auto translations = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#else
    const auto translations = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
#endif
    if (qtRussian.load(QStringLiteral("qtbase_ru"), translations))
        app.installTranslator(&qtRussian);
    pv::applyAppearance();
    pv::MainWindow window;
    window.show();
    return app.exec();
}