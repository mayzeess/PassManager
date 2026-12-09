#include "vault.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QTemporaryDir>
#include <iostream>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <unistd.h>
#endif

using namespace pv;

namespace {

void require(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }

template<class Fn> void rejected(Fn action, const char *why) {
    try { action(); } catch (const Error &) { return; }
    throw std::runtime_error(why);
}

QByteArray read(const QString &name) {
    QFile f(name);
    require(f.open(QIODevice::ReadOnly), "fixture read");
    return f.readAll();
}

void put(const QString &name, const QByteArray &bytes) {
    QFile f(name);
    require(f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(bytes) == bytes.size(), "fixture write");
}

Secret password() { return Secret(QStringLiteral("Тестовая фраза 例 2026 🔑").toUtf8()); }
const auto title = QStringLiteral("Второй Steam — тест Ж");
const auto loginName = QStringLiteral("Почта для восстановления");
const auto secretName = QStringLiteral("Кодовое слово");
const auto login = QStringLiteral(" example+проверка@example.invalid ").toUtf8();
const auto phrase = QStringLiteral("  Ж🔐A&<x>! \r\nстрока 2\t ").toUtf8();

FieldEdit value(const QString &name, QByteArray raw, const QUuid &id = {}) {
    return {id, name, std::optional<Secret>(std::in_place, std::move(raw))};
}

void writeSample(const QString &path) {
    auto v = Vault::create(path, password());
    std::vector<FieldEdit> fields;
    fields.push_back(value(loginName, login));
    fields.push_back(value(secretName, phrase));
    fields.push_back(value(QStringLiteral("Пустое поле"), {}));
    v->saveEntry({}, title, fields);
}

void checkSample(const QString &path) {
    auto v = Vault::open(path, password());
    require(v->entries().size() == 1, "sample count");
    const auto &e = v->entries().at(0);
    require(e.title == title && e.fields.size() == 3, "portable title and count");
    require(e.fields[0].name == loginName && e.fields[1].name == secretName, "portable labels");
    require(v->readField(e.id, e.fields[0].id).bytes() == login, "portable email");
    require(v->readField(e.id, e.fields[1].id).bytes() == phrase, "portable multiline, whitespace and Unicode");
    require(v->readField(e.id, e.fields[2].id).bytes().isEmpty(), "empty value");
}

void run() {
    QTemporaryDir tmp;
    require(tmp.isValid(), "temporary folder");
    const auto path = tmp.filePath(QStringLiteral("рабочий файл.vault"));
    const auto backup = tmp.filePath(QStringLiteral("резерв.vault"));
    writeSample(path);
    checkSample(path);
    const auto original = read(path);
    for (const auto &known : {title.toUtf8(), loginName.toUtf8(), secretName.toUtf8(), login, phrase, password().bytes()})
        require(!original.contains(known), "plaintext marker on disk");
    rejected([&] { Vault::open(path, Secret("wrong")); }, "wrong password accepted");
    rejected([&] { Vault::create(path, password()); }, "create replaced an existing file");
    auto a = Vault::open(path, password());
    a->backup(backup, false);
    require(original == read(backup), "backup is not byte-for-byte identical");
    checkSample(backup);
    rejected([&] { a->backup(path, true); }, "self-backup");
    const auto alias = tmp.filePath(QStringLiteral("ссылка.vault"));
#ifdef Q_OS_WIN
    const bool linked = CreateHardLinkW(reinterpret_cast<LPCWSTR>(alias.utf16()),
                                        reinterpret_cast<LPCWSTR>(path.utf16()), nullptr);
#else
    const bool linked = ::link(QFile::encodeName(path).constData(), QFile::encodeName(alias).constData()) == 0;
#endif
    if (linked) rejected([&] { a->backup(alias, true); }, "backed up onto a hard link to the vault");
    rejected([&] { a->backup(backup, false); }, "replaced backup without consent");

    auto other = Vault::open(path, password());
    const auto e = a->entries().first();
    std::vector<FieldEdit> fields;
    fields.push_back({e.fields[0].id, QStringLiteral("Переименовано"), std::nullopt});
    fields.push_back(value(secretName, QByteArray("new") + '\0' + "bytes", e.fields[1].id));
    const auto updated = a->saveEntry(e.id, e.title, fields);
    require(updated == e.id && a->entry(e.id).fields.size() == 2, "edit or remove a field");
    require(a->entry(e.id).fields[0].sealedValue == e.fields[0].sealedValue, "unmodified value was decrypted or rewritten");
    require(a->readField(e.id, e.fields[1].id).bytes() == QByteArray("new\0bytes", 9), "embedded zero");
    require(a->readField(e.id, e.fields[1].id).toText() == QStringLiteral("new\0bytes"), "embedded zero in displayed text");
    require(read(backup) == original, "backup changed after source edit");
    rejected([&] { other->removeEntry(e.id); }, "lost concurrent update");
    const auto latest = read(path);
    {
        QLockFile busy(path + ".lock");
        require(busy.tryLock(0), "test lock");
        rejected([&] { a->removeEntry(e.id); }, "saved through another writer");
    }
    require(read(path) == latest && a->entries().size() == 1, "failed save changed file or session");
    std::vector<FieldEdit> invalid;
    invalid.push_back(value(QStringLiteral("Слишком длинное значение"), QByteArray(1024 * 1024 + 1, 'x')));
    rejected([&] { a->saveEntry({}, title, invalid); }, "oversize value accepted");
    require(read(path) == latest && a->entries().size() == 1, "failed validation changed state");

    a->backup(backup, true);
    require(read(backup) == latest, "overwrite backup");
    a->removeEntry(e.id);
    require(Vault::open(path, password())->entries().isEmpty(), "deletion not persisted");
    require(Vault::open(backup, password())->entries().size() == 1, "backup restore");
    const auto good = read(path);
    for (const auto pos : {0, 9, 24, 28, 33, int(good.size() - 1)}) {
        auto corrupt = good;
        corrupt[pos] = char(corrupt.at(pos) ^ 1);
        put(path, corrupt);
        rejected([&] { Vault::open(path, password()); }, "modified vault opened");
    }
    put(path, good.left(12));
    rejected([&] { Vault::open(path, password()); }, "truncated vault opened");
    rejected([&] { a->backup(backup, true); }, "damaged source replaced a good backup");
    require(read(backup) == latest, "previous backup lost");
    const auto restored = tmp.filePath(QStringLiteral("restored.vault"));
    put(restored, original);
    checkSample(restored);
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        const auto args = app.arguments();
        if (args.size() == 3 && args[1] == "--write-fixture") writeSample(args[2]);
        else if (args.size() == 3 && args[1] == "--read-fixture") checkSample(args[2]);
        else if (args.size() == 1) run();
        else throw std::runtime_error("Usage: vault_tests [--write-fixture|--read-fixture path]");
        std::cout << "PASS vault storage\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}

