TEMPLATE = app
TARGET = PasswordVault
QT += core gui widgets
CONFIG += c++17

!versionAtLeast(QT_VERSION, 5.15.2): error("Qt 5.15.2 or newer is required.")
equals(QT_MAJOR_VERSION, 6):!versionAtLeast(QT_VERSION, 6.2): error("For Qt 6, select version 6.2 or newer.")

SOURCES += src/main.cpp \
           src/mainwindow.cpp \
           src/entrydialog.cpp \
           src/appearance.cpp \
           src/clipboard.cpp \
           src/vault.cpp
HEADERS += src/mainwindow.h src/entrydialog.h src/clipboard.h src/vault.h
RESOURCES += assets/vault.qrc

win32 {
    !equals(QT_ARCH, x86_64): error("Choose a Desktop Qt 64-bit x86_64 kit.")
    RC_FILE = assets/windows.rc
    RC_INCLUDEPATH += $$PWD/assets
    SODIUM_ROOT = $$PWD/third_party/sodium
    INCLUDEPATH += $$SODIUM_ROOT/include
    win32-g++ {
        LIBS += "$$SODIUM_ROOT/mingw64/libsodium.dll.a" -luser32
        sodiumRuntime.files = $$SODIUM_ROOT/mingw64/libsodium-26.dll
    } else:win32-msvc* {
        QMAKE_CXXFLAGS += /utf-8
        LIBS += "$$SODIUM_ROOT/msvc64/libsodium.lib" user32.lib
        sodiumRuntime.files = $$SODIUM_ROOT/msvc64/libsodium.dll
    } else {
        error("Choose a Desktop Qt MinGW or MSVC x64 kit.")
    }

    CONFIG -= debug_and_release debug_and_release_target build_all
    CONFIG(debug, debug|release): DESTDIR = debug
    else: DESTDIR = release
    sodiumRuntime.path = $$DESTDIR
    COPIES += sodiumRuntime
} else {
    LIBS += -lsodium
}

DISTFILES += \
    gitignore
