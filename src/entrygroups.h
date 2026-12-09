#pragma once

#include "vault.h"
#include <QDir>
#include <QLockFile>
#include <QMap>
#include <QSet>
#include <QSettings>
#include <QStringList>

namespace pv {

struct EntryGroup {
    QUuid id;
    QString name;
    QSet<QUuid> members;
};

// Only user-defined labels and entry IDs belong in the local preferences.
class GroupSettings {
public:
    explicit GroupSettings(const Vault &vault) : scope_(vault.preferencesId()) {}

    QMap<QUuid, EntryGroup> load() const {
        QSettings settings;
        settings.beginGroup(prefix());
        settings.sync();
        QMap<QUuid, EntryGroup> groups;
        for (const auto &key : settings.childKeys()) {
            const QUuid id(key);
            const auto fields = settings.value(key).toMap();
            EntryGroup group{id, fields.value("name").toString(), {}};
            if (id.isNull() || group.name.trimmed().isEmpty())
                throw Error(QStringLiteral("Не удалось прочитать список групп."));
            for (const auto &member : fields.value("members").toStringList()) group.members.insert(QUuid(member));
            groups.insert(id, group);
        }
        check(settings);
        return groups;
    }

    // Compare the edited group under the lock. Concurrent changes to other
    // groups are independent, and an old editor cannot restore a deleted group.
    void save(const EntryGroup *before, const EntryGroup *after) const {
        const auto id = after ? after->id : before->id;
        QLockFile lock(QDir(QDir::tempPath()).filePath(QStringLiteral("pv-groups-%1.lock").arg(scope_)));
        if (!lock.tryLock(0)) throw Error(QStringLiteral("Группы сейчас сохраняются. Повторите действие."));
        QSettings settings;
        settings.sync();
        check(settings);
        const auto key = prefix() + '/' + id.toString(QUuid::WithoutBraces);
        const auto current = settings.value(key);
        if ((before && current.toMap() != pack(*before)) || (!before && current.isValid()))
            throw Error(QStringLiteral("Группа изменилась в другом окне. Откройте список групп заново."));
        if (after) settings.setValue(key, pack(*after));
        else settings.remove(key);
        settings.sync();
        check(settings);
    }

private:
    QString prefix() const { return QStringLiteral("entryGroups/") + scope_; }

    static QVariantMap pack(const EntryGroup &group) {
        QStringList members;
        for (const auto &id : group.members) members.append(id.toString(QUuid::WithoutBraces));
        members.sort();
        return {{QStringLiteral("name"), group.name}, {QStringLiteral("members"), members}};
    }
    static void check(const QSettings &settings) {
        if (settings.status() != QSettings::NoError)
            throw Error(QStringLiteral("Не удалось получить доступ к настройкам групп."));
    }
    QString scope_;
};

} // namespace pv
