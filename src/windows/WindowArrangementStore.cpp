#include "WindowArrangementManager.h"

#include "../app/AppDataPaths.h"
#include "../app/JsonValidation.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <cmath>
#include <utility>

namespace {
QString makeLayoutId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool recoverMinimizedLayout(QJsonObject object, WindowLayout *layout)
{
    if (!object.value(QStringLiteral("slots")).isArray())
        return false;
    auto entries = object.value(QStringLiteral("slots")).toArray();
    bool repaired = false;
    for (int i = 0; i < entries.size(); ++i) {
        auto slot = entries.at(i).toObject();
        const auto x = slot.value(QStringLiteral("x"));
        const auto y = slot.value(QStringLiteral("y"));
        const auto width = slot.value(QStringLiteral("width"));
        const auto height = slot.value(QStringLiteral("height"));
        if (!x.isDouble() || !y.isDouble() || !width.isDouble() || !height.isDouble())
            continue;
        if (!std::isfinite(x.toDouble()) || !std::isfinite(y.toDouble()) ||
            x.toDouble() >= -4 || y.toDouble() >= -4 || width.toDouble() <= 0 || width.toDouble() >= 0.5 ||
            height.toDouble() <= 0 || height.toDouble() >= 0.1)
            continue;
        const auto center = WindowArrangementGeometry::placement(QStringLiteral("center"));
        slot.insert(QStringLiteral("x"), center.x);
        slot.insert(QStringLiteral("y"), center.y);
        slot.insert(QStringLiteral("width"), center.width);
        slot.insert(QStringLiteral("height"), center.height);
        entries[i] = slot;
        repaired = true;
    }
    object.insert(QStringLiteral("slots"), entries);
    WindowArrangementStore store;
    return repaired && store.parseLayout(object, layout);
}

void addError(QStringList *errors, const QString &message)
{
    if (errors)
        errors->append(message);
}
}

QJsonObject WindowArrangementStore::serializeLayout(const WindowLayout &layout) const
{
    QJsonArray entries;
    for (const auto &slot : layout.rules)
        entries.append(QJsonObject{{QStringLiteral("executable"), slot.executable},
                                   {QStringLiteral("titleRule"), slot.titleRule},
                                   {QStringLiteral("monitor"), slot.monitor},
                                   {QStringLiteral("x"), slot.rect.x},
                                   {QStringLiteral("y"), slot.rect.y},
                                   {QStringLiteral("width"), slot.rect.width},
                                   {QStringLiteral("height"), slot.rect.height},
                                   {QStringLiteral("maximized"), slot.maximized}});
    return {{QStringLiteral("id"), layout.id}, {QStringLiteral("name"), layout.name},
            {QStringLiteral("profileId"), layout.profileId}, {QStringLiteral("slots"), entries}};
}

bool WindowArrangementStore::parseLayout(const QJsonObject &object, WindowLayout *layout) const
{
    if (!layout || !JsonValidation::string(object, QStringLiteral("id")) ||
        !JsonValidation::string(object, QStringLiteral("name")) ||
        !JsonValidation::string(object, QStringLiteral("profileId")) ||
        !object.value(QStringLiteral("slots")).isArray())
        return false;
    WindowLayout parsed;
    parsed.id = object.value(QStringLiteral("id")).toString();
    parsed.name = object.value(QStringLiteral("name")).toString().trimmed();
    parsed.profileId = object.value(QStringLiteral("profileId")).toString();
    if (!JsonValidation::safeId(parsed.id) || parsed.name.isEmpty() || parsed.name.size() > 120 ||
        !JsonValidation::safeId(parsed.profileId))
        return false;
    const auto entries = object.value(QStringLiteral("slots")).toArray();
    if (entries.isEmpty() || entries.size() > 100)
        return false;
    for (const auto &value : entries) {
        if (!value.isObject())
            return false;
        const auto item = value.toObject();
        for (const auto &key : {QStringLiteral("executable"), QStringLiteral("titleRule"), QStringLiteral("monitor")})
            if (!JsonValidation::string(item, key))
                return false;
        if (!JsonValidation::boolean(item, QStringLiteral("maximized")) ||
            !item.value(QStringLiteral("x")).isDouble() || !item.value(QStringLiteral("y")).isDouble() ||
            !item.value(QStringLiteral("width")).isDouble() || !item.value(QStringLiteral("height")).isDouble())
            return false;
        WindowLayoutSlot slot;
        slot.executable = item.value(QStringLiteral("executable")).toString();
        slot.titleRule = item.value(QStringLiteral("titleRule")).toString();
        slot.monitor = item.value(QStringLiteral("monitor")).toString();
        slot.maximized = item.value(QStringLiteral("maximized")).toBool();
        slot.rect = WindowArrangementGeometry::NormalizedRect{
            item.value(QStringLiteral("x")).toDouble(), item.value(QStringLiteral("y")).toDouble(),
            item.value(QStringLiteral("width")).toDouble(), item.value(QStringLiteral("height")).toDouble()};
        if (slot.executable.isEmpty() || slot.executable.size() > 32768 || slot.titleRule.size() > 300 ||
            slot.monitor.size() > 100 || !std::isfinite(slot.rect.x) || !std::isfinite(slot.rect.y) ||
            !std::isfinite(slot.rect.width) || !std::isfinite(slot.rect.height) || slot.rect.x < -4 ||
            slot.rect.x > 4 || slot.rect.y < -4 || slot.rect.y > 4 || slot.rect.width <= 0 ||
            slot.rect.height <= 0 || slot.rect.width > 4 || slot.rect.height > 4)
            return false;
        parsed.rules.append(slot);
    }
    *layout = std::move(parsed);
    return true;
}

bool WindowArrangementStore::load(QVector<WindowLayout> *layouts,
                                  QHash<QString, QString> *monitorNicknames,
                                  QString *startupNotice, QStringList *errors)
{
    if (!layouts || !monitorNicknames)
        return false;
    QDir().mkpath(AppDataPaths::root());
    const QString path = QDir(AppDataPaths::root()).filePath(QStringLiteral("window-layouts.json"));
    QFile file(path);
    if (!file.exists())
        return true;
    auto fail = [this, errors](const QString &message) {
        m_invalid = true;
        addError(errors, message);
        return false;
    };
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024)
        return fail(QStringLiteral("Window layouts could not be read; the original file was preserved."));
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &parse);
    file.close();
    const auto root = doc.object();
    if (parse.error != QJsonParseError::NoError || !doc.isObject() ||
        root.value(QStringLiteral("schemaVersion")).toInt() != 1 ||
        !root.value(QStringLiteral("layouts")).isArray())
        return fail(QStringLiteral("Window layout storage is invalid; the original file was preserved."));

    const auto nicknames = root.value(QStringLiteral("monitorNicknames"));
    if (!nicknames.isUndefined()) {
        if (!nicknames.isObject())
            return fail(QStringLiteral("Saved monitor names are invalid; the original file was preserved."));
        const auto names = nicknames.toObject();
        for (auto it = names.begin(); it != names.end(); ++it) {
            if (it.key().isEmpty() || it.key().size() > 1024 || !it.value().isString() ||
                it.value().toString().trimmed().isEmpty() || it.value().toString().size() > 120) {
                monitorNicknames->clear();
                return fail(QStringLiteral("Saved monitor names are invalid; the original file was preserved."));
            }
            monitorNicknames->insert(it.key(), it.value().toString());
        }
    }

    QSet<QString> ids;
    const auto array = root.value(QStringLiteral("layouts")).toArray();
    if (array.size() > 500)
        return fail(QStringLiteral("Window layout file exceeds the supported limit."));
    bool recovered = false;
    for (const auto &value : array) {
        WindowLayout layout;
        bool valid = value.isObject() && parseLayout(value.toObject(), &layout);
        if (!valid && value.isObject()) {
            valid = recoverMinimizedLayout(value.toObject(), &layout);
            recovered |= valid;
        }
        if (!valid || ids.contains(layout.id)) {
            m_invalid = true;
            layouts->clear();
            addError(errors, QStringLiteral("Some saved window layouts are invalid; the original file was preserved."));
            return false;
        }
        ids.insert(layout.id);
        layouts->append(layout);
    }

    if (recovered) {
        const QString backup = path + QStringLiteral(".before-minimized-recovery-") + makeLayoutId() + QStringLiteral(".bak");
        QString saveError;
        if (!QFile::copy(path, backup) || !save(*layouts, *monitorNicknames, &saveError)) {
            m_invalid = true;
            layouts->clear();
            if (!saveError.isEmpty())
                addError(errors, saveError);
            addError(errors, QStringLiteral("Could not safely recover minimized-window layouts; the original file was preserved."));
            return false;
        }
        if (startupNotice)
            *startupNotice = QStringLiteral("Recovered saved layouts with invalid minimized-window positions. Affected windows will be centered. Original backup: %1").arg(backup);
    }
    return true;
}

bool WindowArrangementStore::save(const QVector<WindowLayout> &layouts,
                                  const QHash<QString, QString> &monitorNicknames,
                                  QString *error) const
{
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (m_invalid)
        return fail(QStringLiteral("Window layouts cannot be changed until the invalid saved file is repaired; the original was preserved."));

    QJsonArray serializedLayouts;
    for (const auto &layout : layouts) {
        const auto object = serializeLayout(layout);
        WindowLayout validated;
        if (!parseLayout(object, &validated))
            return fail(QStringLiteral("A window layout contains invalid data and could not be saved. Existing saved layouts were preserved."));
        serializedLayouts.append(object);
    }
    QJsonObject names;
    for (auto it = monitorNicknames.cbegin(); it != monitorNicknames.cend(); ++it)
        names.insert(it.key(), it.value());
    const QByteArray data = QJsonDocument(QJsonObject{{QStringLiteral("schemaVersion"), 1},
                                                       {QStringLiteral("layouts"), serializedLayouts},
                                                       {QStringLiteral("monitorNicknames"), names}})
                                .toJson(QJsonDocument::Indented);
    if (data.size() > 8 * 1024 * 1024)
        return fail(QStringLiteral("Saved window layouts exceed the 8 MiB storage limit."));
    QSaveFile file(QDir(AppDataPaths::root()).filePath(QStringLiteral("window-layouts.json")));
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(QStringLiteral("Could not save window layouts: %1").arg(file.errorString()));
    if (error)
        error->clear();
    return true;
}
