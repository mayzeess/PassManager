#pragma once

#include <QByteArray>
#include <QList>
#include <QSet>
#include <QString>
#include <QUuid>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

namespace pv {

class Error : public std::runtime_error {
public:
    explicit Error(const QString &message);
    const QString message;
};

// Owns a temporary UTF-8 value. Copies of the secret are deliberately explicit.
class Secret {
public:
    explicit Secret(QByteArray bytes);
    ~Secret();
    Secret(const Secret &) = delete;
    Secret &operator=(const Secret &) = delete;
    Secret(Secret &&other) noexcept;
    Secret &operator=(Secret &&other) = delete;
    const QByteArray &bytes() const { return bytes_; }
    QString toText() const { return QString::fromUtf8(bytes_.constData(), bytes_.size()); }
private:
    QByteArray bytes_;
};

struct Field {
    QUuid id;
    QString name;
    QByteArray sealedValue;
};

struct Entry {
    QUuid id;
    QString title;
    QList<Field> fields;
};

// A missing replacement keeps an existing field encrypted throughout the edit.
struct FieldEdit {
    QUuid id;
    QString name;
    std::optional<Secret> replacement;
};

class Vault {
public:
    static void validateCreation(const QString &path, const Secret &password);
    static std::unique_ptr<Vault> create(const QString &path, const Secret &password);
    static std::unique_ptr<Vault> open(const QString &path, const Secret &password);

    const QString &path() const { return path_; }
    // The public header is stable across saves, moves and backup copies.
    QString preferencesId() const { return QString::fromLatin1(header_.toHex()); }
    const QList<Entry> &entries() const { return entries_; }
    const Entry &entry(const QUuid &id) const;
    Secret readField(const QUuid &entryId, const QUuid &fieldId) const;
    QUuid saveEntry(const QUuid &id, const QString &title, const std::vector<FieldEdit> &fields);
    void removeEntry(const QUuid &id);
    void removeEntries(const QSet<QUuid> &ids);
    void backup(const QString &destination, bool allowReplace) const;

    Vault(const Vault &) = delete;
    Vault &operator=(const Vault &) = delete;
    ~Vault();

private:
    struct Keys;
    Vault(QString path, QByteArray header, const Secret &password);
    void commit(QList<Entry> next);
    QByteArray savedBytes() const;

    QString path_;
    QByteArray header_;
    std::unique_ptr<Keys> keys_;
    QList<Entry> entries_;
    QByteArray fingerprint_;
};

} // namespace pv

