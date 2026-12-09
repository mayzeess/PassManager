#include "clipboard.h"
#include "vault.h"
#include <QWidget>
#include <sodium.h>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstring>

namespace {
class GlobalBlock {
public:
    explicit GlobalBlock(size_t size) : size_(size), handle_(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size)) {
        if (!handle_) throw pv::Error(QStringLiteral("Недостаточно памяти для буфера обмена."));
    }
    GlobalBlock(const GlobalBlock &) = delete;
    ~GlobalBlock() {
        if (!handle_) return;
        if (void *data = GlobalLock(handle_)) {
            sodium_memzero(data, size_);
            GlobalUnlock(handle_);
        }
        GlobalFree(handle_);
    }
    void write(const void *src, size_t count) {
        void *data = GlobalLock(handle_);
        if (!data) throw pv::Error(QStringLiteral("Буфер обмена недоступен."));
        std::memcpy(data, src, count);
        GlobalUnlock(handle_);
    }
    bool transfer(UINT format) {
        if (!SetClipboardData(format, handle_)) return false;
        handle_ = nullptr;
        return true;
    }
private:
    size_t size_;
    HGLOBAL handle_;
};
}
#else
#include <QClipboard>
#include <QGuiApplication>
#endif

void pv::copySecret(const Secret &secret, QWidget *owner) {
    auto text = secret.toText();
#ifdef Q_OS_WIN
    if (text.contains(QChar::Null))
        throw Error(QStringLiteral("Текстовый буфер Windows не поддерживает нулевой символ в значении."));
    const auto byteCount = static_cast<size_t>(text.size()) * sizeof(wchar_t);
    GlobalBlock content(byteCount + sizeof(wchar_t));
    content.write(text.utf16(), byteCount);
    if (!text.isEmpty()) sodium_memzero(text.data(), byteCount);
    GlobalBlock marker(sizeof(DWORD));
    const auto privateFormat = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    if (!privateFormat || !OpenClipboard(reinterpret_cast<HWND>(owner->window()->winId())))
        throw Error(QStringLiteral("Буфер обмена занят. Попробуйте скопировать ещё раз."));
    const bool copied = EmptyClipboard() && marker.transfer(privateFormat) && content.transfer(CF_UNICODETEXT);
    CloseClipboard();
    if (!copied) throw Error(QStringLiteral("Не удалось поместить значение в буфер обмена."));
#else
    Q_UNUSED(owner);
    QGuiApplication::clipboard()->setText(text);
#endif
}

