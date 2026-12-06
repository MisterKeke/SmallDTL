#include "ActionSequenceCodec.h"

#include "../app/JsonValidation.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSet>
#include <utility>

bool ActionSequenceCodec::isKnownStepType(const QString &type)
{
    return type == QStringLiteral("launchApplication") || type == QStringLiteral("openFolder") ||
           type == QStringLiteral("openFile") || type == QStringLiteral("openUrl") ||
           type == QStringLiteral("saveScreenshot") || type == QStringLiteral("switchProfile") ||
           type == QStringLiteral("wait") || type == QStringLiteral("generateQr") ||
           type == QStringLiteral("decodeQrImage") || type == QStringLiteral("applyWindowLayout");
}

QJsonObject ActionSequenceCodec::serializeSequence(const ActionSequence &sequence)
{
    QJsonArray steps;
    for (const ActionStep &step : sequence.steps) {
        steps.append(QJsonObject{{QStringLiteral("id"), step.id}, {QStringLiteral("type"), step.type},
                                 {QStringLiteral("enabled"), step.enabled}, {QStringLiteral("path"), step.path},
                                 {QStringLiteral("arguments"), step.arguments}, {QStringLiteral("url"), step.url},
                                 {QStringLiteral("qrText"), step.qrText},
                                 {QStringLiteral("qrErrorCorrection"), step.qrErrorCorrection},
                                 {QStringLiteral("qrPixelsPerModule"), step.qrPixelsPerModule},
                                 {QStringLiteral("qrMarginModules"), step.qrMarginModules},
                                 {QStringLiteral("targetProfileId"), step.targetProfileId},
                                 {QStringLiteral("layoutId"), step.layoutId},
                                 {QStringLiteral("delayMs"), step.delayMs}});
    }
    return {{QStringLiteral("id"), sequence.id}, {QStringLiteral("name"), sequence.name},
            {QStringLiteral("enabled"), sequence.enabled}, {QStringLiteral("steps"), steps}};
}

bool ActionSequenceCodec::parseSequence(const QJsonObject &object, ActionSequence *sequence)
{
    sequence->id = object.value(QStringLiteral("id")).toString();
    sequence->name = object.value(QStringLiteral("name")).toString().trimmed();
    sequence->enabled = object.value(QStringLiteral("enabled")).toBool(true);
    if (!JsonValidation::safeId(sequence->id) || sequence->name.isEmpty() || sequence->name.size()>200 || !JsonValidation::boolean(object,QStringLiteral("enabled")) ||
        !object.value(QStringLiteral("steps")).isArray())
        return false;
    const QJsonArray steps = object.value(QStringLiteral("steps")).toArray();
    if (steps.size() > ActionSequenceCodec::MaximumSteps)
        return false;
    QSet<QString> stepIds;
    for (const QJsonValue &value : steps) {
        if (!value.isObject())
            return false;
        const QJsonObject item = value.toObject();
        for(const QString &key:{QStringLiteral("id"),QStringLiteral("type"),QStringLiteral("path"),QStringLiteral("arguments"),QStringLiteral("url"),QStringLiteral("targetProfileId")})if(!JsonValidation::string(item,key))return false;
        if(!JsonValidation::boolean(item,QStringLiteral("enabled")) || !JsonValidation::integer(item,QStringLiteral("delayMs"),0,2147483647))return false;
        if (item.contains(QStringLiteral("qrText")) && !JsonValidation::string(item, QStringLiteral("qrText"))) return false;
        if (item.contains(QStringLiteral("qrErrorCorrection")) && !JsonValidation::string(item, QStringLiteral("qrErrorCorrection"))) return false;
        if (item.contains(QStringLiteral("qrPixelsPerModule")) && !JsonValidation::integer(item, QStringLiteral("qrPixelsPerModule"), 1, 20)) return false;
        if (item.contains(QStringLiteral("qrMarginModules")) && !JsonValidation::integer(item, QStringLiteral("qrMarginModules"), 0, 20)) return false;
        if (item.contains(QStringLiteral("layoutId")) && !JsonValidation::string(item, QStringLiteral("layoutId"))) return false;
        ActionStep step;
        step.id = item.value(QStringLiteral("id")).toString();
        step.type = item.value(QStringLiteral("type")).toString();
        step.enabled = item.value(QStringLiteral("enabled")).toBool(true);
        step.path = item.value(QStringLiteral("path")).toString();
        step.arguments = item.value(QStringLiteral("arguments")).toString();
        step.url = item.value(QStringLiteral("url")).toString();
        step.qrText = item.value(QStringLiteral("qrText")).toString();
        step.qrErrorCorrection = item.value(QStringLiteral("qrErrorCorrection")).toString(QStringLiteral("M"));
        step.qrPixelsPerModule = item.value(QStringLiteral("qrPixelsPerModule")).toInt(8);
        step.qrMarginModules = item.value(QStringLiteral("qrMarginModules")).toInt(4);
        step.targetProfileId = item.value(QStringLiteral("targetProfileId")).toString();
        step.layoutId = item.value(QStringLiteral("layoutId")).toString();
        step.delayMs = item.value(QStringLiteral("delayMs")).toInt(1000);
        if (!JsonValidation::safeId(step.id) || stepIds.contains(step.id) || !ActionSequenceCodec::isKnownStepType(step.type))
            return false;
        stepIds.insert(step.id);
        sequence->steps.append(step);
    }
    return true;
}

ActionSequenceCodec::LegacyReadResult ActionSequenceCodec::readLegacyConfig(const QString &path)
{
    LegacyReadResult result;
    QFile file(path);
    if (!file.exists())
        return result;
    result.found = true;
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) {
        result.messages.append(QStringLiteral("Legacy actions cannot be read; the file is preserved."));
        return result;
    }

    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(file.readAll(), &error);
    const auto root = document.object();
    if (error.error != QJsonParseError::NoError ||
        root.value(QStringLiteral("schemaVersion")).toInt() != 1 ||
        !root.value(QStringLiteral("sequences")).isArray()) {
        if (root.value(QStringLiteral("schemaVersion")).toInt() <= 1)
            JsonValidation::backup(path, QStringLiteral(".corrupt-"));
        result.messages.append(QStringLiteral("Legacy action data is invalid or newer than supported. The original is preserved."));
        return result;
    }

    QSet<QString> ids;
    bool invalid = false;
    for (const auto &value : root.value(QStringLiteral("sequences")).toArray()) {
        ActionSequence sequence;
        if (!value.isObject() || !parseSequence(value.toObject(), &sequence) ||
            ids.contains(sequence.id) || result.sequences.size() >= 100) {
            invalid = true;
            continue;
        }
        ids.insert(sequence.id);
        result.sequences.append(std::move(sequence));
    }
    if (invalid) {
        JsonValidation::backup(path, QStringLiteral(".corrupt-"));
        result.messages.append(QStringLiteral("Invalid legacy action records were skipped; the original is preserved."));
    }
    result.canMigrate = true;
    return result;
}
