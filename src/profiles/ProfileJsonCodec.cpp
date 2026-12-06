#include "ProfileJsonCodec.h"

#include "../app/JsonValidation.h"
#include "../actions/ActionManager.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSet>
#include <algorithm>
#include <utility>

Profile ProfileJsonCodec::parseProfile(const QJsonObject &o,bool *valid) {
    Profile p;*valid=false;const int schema=o.value(QStringLiteral("schemaVersion")).toInt();
    if(!JsonValidation::integer(o,QStringLiteral("schemaVersion"),1,3) || (schema<1 || schema>3) || !o.value(QStringLiteral("hotkeys")).isArray())return p;
    for(const QString &key:{QStringLiteral("id"),QStringLiteral("name"),QStringLiteral("description"),QStringLiteral("icon"),QStringLiteral("screenshotDirectory")})if(!JsonValidation::string(o,key))return p;
    if(!JsonValidation::boolean(o,QStringLiteral("isDefault")) || !JsonValidation::integer(o,QStringLiteral("activationKey"),0,0x01ffffff) || !JsonValidation::integer(o,QStringLiteral("activationModifiers"),0,0x1fffffff))return p;
    p.id=o.value(QStringLiteral("id")).toString();p.name=o.value(QStringLiteral("name")).toString().trimmed();p.description=o.value(QStringLiteral("description")).toString();p.icon=o.value(QStringLiteral("icon")).toString(QStringLiteral("◉"));p.screenshotDirectory=o.value(QStringLiteral("screenshotDirectory")).toString();
    p.activationKey=o.value(QStringLiteral("activationKey")).toInt();p.activationModifiers=o.value(QStringLiteral("activationModifiers")).toInt();p.isDefault=o.value(QStringLiteral("isDefault")).toBool();p.legacyActions=schema==1;
    if(!JsonValidation::safeId(p.id) || p.name.isEmpty() || p.name.size()>200 || p.description.size()>2000 || p.icon.size()>8 || !QDir::isAbsolutePath(p.screenshotDirectory))return p;
    const int mask=int(Qt::ControlModifier|Qt::AltModifier|Qt::ShiftModifier|Qt::MetaModifier);
    if((p.activationModifiers & ~mask)!=0 || (p.activationKey!=0 && p.activationModifiers==0))return p;
    const QJsonArray assignments=o.value(QStringLiteral("hotkeys")).toArray();if(assignments.size()>1000)return p;QSet<QString> ids;
    for(const auto &v:assignments) {
        if(!v.isObject())return p;const auto a=v.toObject();
        for(const QString &key:{QStringLiteral("id"),QStringLiteral("actionType"),QStringLiteral("targetProfileId"),QStringLiteral("sequenceId")})if(!JsonValidation::string(a,key))return p;
        if(!JsonValidation::boolean(a,QStringLiteral("enabled")) || !JsonValidation::integer(a,QStringLiteral("key"),0,0x01ffffff) || !JsonValidation::integer(a,QStringLiteral("modifiers"),0,0x1fffffff))return p;
        if(schema>=3&&!JsonValidation::string(a,QStringLiteral("layoutId")))return p;
        HotkeyAssignment item;item.id=a.value(QStringLiteral("id")).toString();item.key=a.value(QStringLiteral("key")).toInt();item.modifiers=a.value(QStringLiteral("modifiers")).toInt();item.actionType=a.value(QStringLiteral("actionType")).toString(QStringLiteral("saveScreenshot"));item.targetProfileId=a.value(QStringLiteral("targetProfileId")).toString();item.sequenceId=a.value(QStringLiteral("sequenceId")).toString();item.layoutId=a.value(QStringLiteral("layoutId")).toString();item.enabled=a.value(QStringLiteral("enabled")).toBool(true);
        if(!JsonValidation::safeId(item.id) || ids.contains(item.id) || !QStringList{QStringLiteral("saveScreenshot"),QStringLiteral("switchProfile"),QStringLiteral("sequence"),QStringLiteral("applyWindowLayout")}.contains(item.actionType) || (item.layoutId.size()&&!JsonValidation::safeId(item.layoutId)) || (item.modifiers & ~mask)!=0 || (item.key!=0 && item.modifiers==0))return p;
        ids.insert(item.id);p.hotkeys.append(item);
    }
    if(schema>=2) {
        if(!o.value(QStringLiteral("sequences")).isArray())return p;
        const auto sequences=o.value(QStringLiteral("sequences")).toArray();if(sequences.size()>100)return p;QSet<QString> sequenceIds;
        for(const auto &v:sequences){ActionSequence sequence;if(!v.isObject() || !ActionManager::parseSequence(v.toObject(),&sequence) || sequenceIds.contains(sequence.id))return p;sequenceIds.insert(sequence.id);p.sequences.append(sequence);}
        for(const auto &binding:p.hotkeys)if(binding.actionType==QStringLiteral("sequence") && !sequenceIds.contains(binding.sequenceId) && (binding.enabled || !binding.sequenceId.isEmpty()))return p;
    }
    *valid=true;return p;
}
QJsonObject ProfileJsonCodec::serializeProfile(const Profile &p) {
    QJsonArray assignments,sequences;
    for(const auto &a:p.hotkeys)assignments.append(QJsonObject{{QStringLiteral("id"),a.id},{QStringLiteral("key"),a.key},{QStringLiteral("modifiers"),a.modifiers},{QStringLiteral("actionType"),a.actionType},{QStringLiteral("targetProfileId"),a.targetProfileId},{QStringLiteral("sequenceId"),a.sequenceId},{QStringLiteral("layoutId"),a.layoutId},{QStringLiteral("enabled"),a.enabled}});
    for(const auto &s:p.sequences)sequences.append(ActionManager::serializeSequence(s));
    return {{QStringLiteral("schemaVersion"),3},{QStringLiteral("id"),p.id},{QStringLiteral("name"),p.name},{QStringLiteral("description"),p.description},{QStringLiteral("icon"),p.icon},{QStringLiteral("screenshotDirectory"),p.screenshotDirectory},{QStringLiteral("activationKey"),p.activationKey},{QStringLiteral("activationModifiers"),p.activationModifiers},{QStringLiteral("isDefault"),p.isDefault},{QStringLiteral("hotkeys"),assignments},{QStringLiteral("sequences"),sequences}};
}

bool ProfileJsonCodec::writeExport(const QString &path, const Profile &profile, QString *error)
{
    return JsonValidation::write(path, serializeProfile(profile), error, MaximumProfileBytes);
}

ProfileJsonCodec::ImportReadResult ProfileJsonCodec::readImport(const QString &path, Profile *profile)
{
    if (!profile)
        return ImportReadResult::InvalidExport;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaximumProfileBytes)
        return ImportReadResult::ReadError;
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(file.readAll(), &error);
    bool valid = false;
    Profile parsed = parseProfile(document.object(), &valid);
    if (error.error != QJsonParseError::NoError || !valid || parsed.legacyActions)
        return ImportReadResult::InvalidExport;
    *profile = std::move(parsed);
    return ImportReadResult::Success;
}
