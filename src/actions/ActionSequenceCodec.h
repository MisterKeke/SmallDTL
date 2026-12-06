#pragma once

#include "ActionDefinition.h"
#include <QJsonObject>
#include <QStringList>

class ActionSequenceCodec final
{
public:
    static constexpr int MaximumSteps = 100;
    struct LegacyReadResult {
        bool found = false;
        bool canMigrate = false;
        QVector<ActionSequence> sequences;
        QStringList messages;
    };

    static QJsonObject serializeSequence(const ActionSequence &sequence);
    static bool parseSequence(const QJsonObject &object, ActionSequence *sequence);
    static bool isKnownStepType(const QString &type);
    static LegacyReadResult readLegacyConfig(const QString &path);
};
