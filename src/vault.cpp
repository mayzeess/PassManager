#include "vault.h"

#include <QCborArray>
#include <QCborValue>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QtEndian>
#include <sodium.h>

#include <algorithm>
#include <tuple>
#include <utility>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <io.h>
#else
#include <sys/stat.h>
#endif

namespace pv {
namespace {

using AeadSize = unsigned long long;
constexpr int keySize = crypto_aead_xchacha20poly1305_ietf_KEYBYTES;
constexpr int nonceSize = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;
constexpr int tagSize = crypto_aead_xchacha20poly1305_ietf_ABYTES;
constexpr int saltSize = crypto_pwhash_SALTBYTES;
constexpr int headerSize = 8 + saltSize + 8;
constexpr quint32 timeCost = 3;
constexpr quint32 memoryKiB = 128 * 1024;
constexpr qsizetype fileLimit = 64 * 1024 * 1024;
constexpr qsizetype valueLimit = 1024 * 1024;
const QByteArray magic("PVLT\x01\r\n\x1a", 8);
const QString invalidVault = QStringLiteral("Не удалось открыть хранилище. Проверьте мастер-пароль и целостность файла.");

unsigned char *asBytes(QByteArray &b) { return reinterpret_cast<unsigned char *>(b.data()); }
const unsigned char *asBytes(const QByteArray &b) { return reinterpret_cast<const unsigned char *>(b.constData()); }

void wipe(QByteArray &b) {
    if (!b.isEmpty()) sodium_memzero(b.data(), static_cast<size_t>(b.size()));
}

struct SodiumFree {
    void operator()(unsigned char *p) const { sodium_free(p); }
};
using KeyBuffer = std::unique_ptr<unsigned char, SodiumFree>;

KeyBuffer keyBuffer(size_t length) {
    if (sodium_init() < 0) throw Error(QStringLiteral("Не удалось запустить библиотеку шифрования."));
    KeyBuffer p(static_cast<unsigned char *>(sodium_malloc(length)));
    if (!p) throw Error(QStringLiteral("Недостаточно памяти для ключа."));
    return p;
}

QString resolvePath(const QString &input) {
    if (input.isEmpty()) throw Error(QStringLiteral("Выберите файл хранилища."));
    QFileInfo info(input);
    if (info.exists()) return info.canonicalFilePath();
    if (info.isSymLink()) throw Error(QStringLiteral("Путь указывает на недоступный файл."));
    const auto parent = info.absoluteDir().canonicalPath();
    if (parent.isEmpty()) throw Error(QStringLiteral("Выбранная папка недоступна."));
    return QDir(parent).absoluteFilePath(info.fileName());
}

QString newVaultPath(const QString &path) {
    const auto resolved = resolvePath(path);
    if (QFileInfo::exists(resolved)) throw Error(QStringLiteral("Файл уже существует. Выберите новое имя."));
    return resolved;
}

void requireMasterPassword(const Secret &password) {
    if (password.bytes().isEmpty()) throw Error(QStringLiteral("Введите мастер-пароль."));
}

// Two different names can refer to the same file through a hard link.
auto fileIdentity(const QString &path) {
    QFile file(path);
    const auto error = QStringLiteral("Не удалось проверить, что для копии выбран отдельный файл.");
    if (!file.open(QIODevice::ReadOnly)) throw Error(error);
#ifdef Q_OS_WIN
    BY_HANDLE_FILE_INFORMATION info{};
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
    if (!GetFileInformationByHandle(handle, &info)) throw Error(error);
    return std::make_tuple(info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow);
#else
    struct stat info{};
    if (fstat(file.handle(), &info) != 0) throw Error(error);
    return std::make_pair(info.st_dev, info.st_ino);
#endif
}

QByteArray newHeader() {
    if (sodium_init() < 0) throw Error(QStringLiteral("Недоступен генератор случайных чисел."));
    QByteArray h(headerSize, '\0');
    std::copy(magic.cbegin(), magic.cend(), h.begin());
    randombytes_buf(h.data() + magic.size(), saltSize);
    qToBigEndian<quint32>(timeCost, h.data() + 8 + saltSize);
    qToBigEndian<quint32>(memoryKiB, h.data() + 12 + saltSize);
    return h;
}

void checkHeader(const QByteArray &h) {
    if (h.size() != headerSize || !h.startsWith(magic))
        throw Error(QStringLiteral("Неизвестный формат или повреждённый заголовок хранилища."));
    // Version 1 accepts one bounded KDF profile, including when input is untrusted.
    if (qFromBigEndian<quint32>(h.constData() + 8 + saltSize) != timeCost ||
        qFromBigEndian<quint32>(h.constData() + 12 + saltSize) != memoryKiB)
        throw Error(QStringLiteral("Недопустимые параметры шифрования в файле."));
}

QByteArray seal(const QByteArray &plain, const QByteArray &aad, const unsigned char *key) {
    QByteArray out(nonceSize + plain.size() + tagSize, Qt::Uninitialized);
    randombytes_buf(out.data(), nonceSize);
    AeadSize size = 0;
    if (crypto_aead_xchacha20poly1305_ietf_encrypt(
            asBytes(out) + nonceSize, &size, asBytes(plain), plain.size(),
            asBytes(aad), aad.size(), nullptr, asBytes(out), key) != 0)
        throw Error(QStringLiteral("Не удалось зашифровать данные."));
    return out;
}

QByteArray unseal(const QByteArray &sealed, const QByteArray &aad, const unsigned char *key) {
    if (sealed.size() < nonceSize + tagSize) throw Error(invalidVault);
    // Keep an addressable output byte even for an authenticated empty value.
    const auto length = sealed.size() - nonceSize - tagSize;
    QByteArray out(std::max<qsizetype>(length, 1), Qt::Uninitialized);
    AeadSize written = 0;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(
            asBytes(out), &written, nullptr, asBytes(sealed) + nonceSize,
            sealed.size() - nonceSize, asBytes(aad), aad.size(), asBytes(sealed), key) != 0) {
        wipe(out);
        throw Error(invalidVault);
    }
    out.resize(static_cast<qsizetype>(written));
    return out;
}

QByteArray readFile(const QString &path) {
    QFile f(path);
    if (!QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly))
        throw Error(QStringLiteral("Не удалось прочитать файл. Проверьте путь и права доступа."));
    if (f.size() > fileLimit) throw Error(QStringLiteral("Файл превышает лимит 64 МиБ."));
    const auto bytes = f.read(fileLimit + 1);
    if (f.error() != QFileDevice::NoError || bytes.size() > fileLimit || !f.atEnd())
        throw Error(QStringLiteral("Не удалось полностью прочитать файл."));
    return bytes;
}

void writeFile(const QString &path, const QByteArray &bytes) {
    QSaveFile f(path);
    f.setDirectWriteFallback(false);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
        throw Error(QStringLiteral("Не удалось сохранить файл. Проверьте свободное место и права на папку."));
}

void takeWriteLock(QLockFile &lock) {
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        throw Error(QStringLiteral("Файл занят или папка недоступна для записи. Повторите сохранение."));
}

QByteArray fingerprint(const QByteArray &bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

QByteArray pack(const QList<Entry> &entries) {
    QCborArray catalog;
    for (const auto &entry : entries) {
        QCborArray fields;
        for (const auto &field : entry.fields)
            fields.append(QCborArray{field.id.toRfc4122(), field.name, field.sealedValue});
        catalog.append(QCborArray{entry.id.toRfc4122(), entry.title, fields});
    }
    return QCborValue(catalog).toCbor();
}

QUuid readId(const QCborValue &value, QSet<QUuid> &seen) {
    const auto raw = value.toByteArray();
    const auto id = QUuid::fromRfc4122(raw);
    if (raw.size() != 16 || id.isNull() || seen.contains(id)) throw Error(invalidVault);
    seen.insert(id);
    return id;
}

bool validLabel(const QString &name) {
    return !name.trimmed().isEmpty() && name.size() <= 4096;
}

QList<Entry> unpack(const QByteArray &plain) {
    QCborParserError error{};
    const auto root = QCborValue::fromCbor(plain, &error);
    if (error.error != QCborError::NoError || !root.isArray()) throw Error(invalidVault);
    QSet<QUuid> seen;
    QList<Entry> entries;
    for (const auto &item : root.toArray()) {
        const auto row = item.toArray();
        if (row.size() != 3 || !row.at(2).isArray()) throw Error(invalidVault);
        Entry entry{readId(row.at(0), seen), row.at(1).toString(), {}};
        if (!validLabel(entry.title)) throw Error(invalidVault);
        for (const auto &value : row.at(2).toArray()) {
            const auto f = value.toArray();
            if (f.size() != 3 || !f.at(2).isByteArray()) throw Error(invalidVault);
            Field field{readId(f.at(0), seen), f.at(1).toString(), f.at(2).toByteArray()};
            if (!validLabel(field.name) || field.sealedValue.size() < nonceSize + tagSize ||
                field.sealedValue.size() > valueLimit + nonceSize + tagSize) throw Error(invalidVault);
            entry.fields.append(std::move(field));
        }
        if (entry.fields.isEmpty()) throw Error(invalidVault);
        entries.append(std::move(entry));
    }
    return entries;
}

template<class List>
decltype(auto) byId(List &items, const QUuid &id) {
    const auto it = std::find_if(items.begin(), items.end(), [&](const auto &item) { return item.id == id; });
    if (it == items.end()) throw Error(QStringLiteral("Запись или поле больше не существует."));
    return *it;
}

} // namespace

struct Vault::Keys {
    KeyBuffer catalog = keyBuffer(keySize);
    KeyBuffer value = keyBuffer(keySize);
};

Error::Error(const QString &text) : std::runtime_error(text.toUtf8().constData()), message(text) {}
Secret::Secret(QByteArray bytes) : bytes_(std::move(bytes)) {}
Secret::~Secret() { wipe(bytes_); }
Secret::Secret(Secret &&other) noexcept : bytes_(std::move(other.bytes_)) {}

Vault::Vault(QString path, QByteArray header, const Secret &password)
    : path_(std::move(path)), header_(std::move(header)), keys_(std::make_unique<Keys>()) {
    requireMasterPassword(password);
    checkHeader(header_);
    auto master = keyBuffer(crypto_kdf_KEYBYTES);
    if (crypto_pwhash(master.get(), crypto_kdf_KEYBYTES, password.bytes().constData(),
                      password.bytes().size(), asBytes(header_) + magic.size(), timeCost,
                      size_t(memoryKiB) * 1024, crypto_pwhash_ALG_ARGON2ID13) != 0)
        throw Error(QStringLiteral("Для открытия хранилища требуется 128 МиБ свободной памяти."));
    constexpr char context[] = "PVault01";
    static_assert(sizeof(context) - 1 == crypto_kdf_CONTEXTBYTES);
    if (crypto_kdf_derive_from_key(keys_->catalog.get(), keySize, 1, context, master.get()) != 0 ||
        crypto_kdf_derive_from_key(keys_->value.get(), keySize, 2, context, master.get()) != 0)
        throw Error(QStringLiteral("Не удалось подготовить ключи хранилища."));
}

Vault::~Vault() = default;

void Vault::validateCreation(const QString &path, const Secret &password) {
    newVaultPath(path);
    requireMasterPassword(password);
}

std::unique_ptr<Vault> Vault::create(const QString &path, const Secret &password) {
    const auto resolved = newVaultPath(path);
    auto vault = std::unique_ptr<Vault>(new Vault(resolved, newHeader(), password));
    vault->commit({});
    return vault;
}

std::unique_ptr<Vault> Vault::open(const QString &path, const Secret &password) {
    const auto resolved = resolvePath(path);
    const auto bytes = readFile(resolved);
    const auto header = bytes.left(headerSize);
    checkHeader(header);
    if (bytes.size() < headerSize + nonceSize + tagSize) throw Error(invalidVault);
    auto vault = std::unique_ptr<Vault>(new Vault(resolved, header, password));
    const Secret catalog(unseal(bytes.mid(headerSize), header, vault->keys_->catalog.get()));
    vault->entries_ = unpack(catalog.bytes());
    vault->fingerprint_ = fingerprint(bytes);
    return vault;
}

const Entry &Vault::entry(const QUuid &id) const { return byId(entries_, id); }

Secret Vault::readField(const QUuid &entryId, const QUuid &fieldId) const {
    const auto &field = byId(entry(entryId).fields, fieldId);
    return Secret(unseal(field.sealedValue, entryId.toRfc4122() + fieldId.toRfc4122(), keys_->value.get()));
}

QUuid Vault::saveEntry(const QUuid &id, const QString &title, const std::vector<FieldEdit> &fields) {
    if (!validLabel(title)) throw Error(QStringLiteral("Введите название записи длиной до 4096 символов."));
    if (fields.empty()) throw Error(QStringLiteral("Добавьте хотя бы одно поле."));
    auto next = entries_;
    Entry *old = id.isNull() ? nullptr : &byId(next, id);
    Entry updated{id.isNull() ? QUuid::createUuid() : id, title, {}};
    QSet<QUuid> used;
    for (const auto &edit : fields) {
        if (!validLabel(edit.name)) throw Error(QStringLiteral("Введите название каждого поля длиной до 4096 символов."));
        if ((!old && !edit.id.isNull()) || used.contains(edit.id)) throw Error(invalidVault);
        Field field = edit.id.isNull() ? Field{QUuid::createUuid(), edit.name, {}} : byId(std::as_const(old->fields), edit.id);
        field.name = edit.name;
        if (edit.replacement) {
            if (edit.replacement->bytes().size() > valueLimit) throw Error(QStringLiteral("Значение поля превышает 1 МиБ."));
            field.sealedValue = seal(edit.replacement->bytes(), updated.id.toRfc4122() + field.id.toRfc4122(), keys_->value.get());
        }
        if (field.sealedValue.isEmpty()) throw Error(QStringLiteral("У нового поля отсутствует значение."));
        used.insert(field.id);
        updated.fields.append(std::move(field));
    }
    if (old) *old = updated;
    else next.append(updated);
    commit(std::move(next));
    return updated.id;
}

void Vault::removeEntry(const QUuid &id) {
    removeEntries({id});
}

void Vault::removeEntries(const QSet<QUuid> &ids) {
    if (ids.isEmpty()) return;
    auto next = entries_;
    const auto end = std::remove_if(next.begin(), next.end(), [&ids](const Entry &entry) {
        return ids.contains(entry.id);
    });
    if (std::distance(end, next.end()) != ids.size())
        throw Error(QStringLiteral("Одна из выбранных записей больше не существует."));
    next.erase(end, next.end());
    commit(std::move(next));
}

QByteArray Vault::savedBytes() const {
    auto bytes = readFile(path_);
    if (fingerprint(bytes) != fingerprint_)
        throw Error(QStringLiteral("Файл изменился после открытия. Откройте его заново."));
    return bytes;
}

void Vault::commit(QList<Entry> next) {
    QLockFile lock(path_ + QStringLiteral(".lock"));
    takeWriteLock(lock);
    if (fingerprint_.isEmpty()) {
        if (QFileInfo::exists(path_)) throw Error(QStringLiteral("Файл уже существует. Выберите новое имя."));
    } else {
        savedBytes(); // Reject stale edits and external corruption before replacing anything.
    }
    const Secret catalog(pack(next));
    if (catalog.bytes().size() + headerSize + nonceSize + tagSize > fileLimit)
        throw Error(QStringLiteral("Хранилище превышает лимит 64 МиБ."));
    const QByteArray bytes = header_ + seal(catalog.bytes(), header_, keys_->catalog.get());
    const auto nextFingerprint = fingerprint(bytes);
    writeFile(path_, bytes);
    entries_.swap(next);
    fingerprint_ = nextFingerprint;
}

void Vault::backup(const QString &destination, bool allowReplace) const {
    const auto target = resolvePath(destination);
    if (QFileInfo(target) == QFileInfo(path_) ||
        (QFileInfo::exists(target) && fileIdentity(target) == fileIdentity(path_)))
        throw Error(QStringLiteral("Выберите для копии другой файл."));
    QLockFile lock(target + QStringLiteral(".lock"));
    takeWriteLock(lock);
    if (!allowReplace && QFileInfo::exists(target))
        throw Error(QStringLiteral("Копия уже существует. Подтвердите её замену."));
    writeFile(target, savedBytes());
}

} // namespace pv

