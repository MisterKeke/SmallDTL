#pragma once

#include "ProfileManager.h"

class ProfileJsonCodec final
{
public:
    enum class ImportReadResult { ReadError, InvalidExport, Success };
    static constexpr qint64 MaximumProfileBytes = 4LL * 1024 * 1024;

    static Profile parseProfile(const QJsonObject &object, bool *valid);
    static QJsonObject serializeProfile(const Profile &profile);
    static bool writeExport(const QString &path, const Profile &profile, QString *error);
    static ImportReadResult readImport(const QString &path, Profile *profile);
};
