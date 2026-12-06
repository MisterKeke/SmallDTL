#pragma once

#include <QString>
#include <QStringList>
#include <QImage>

class QrCodeCodec final
{
public:
    static QImage generateImage(const QString &text, int pixelsPerModule,
                                int marginModules, const QString &errorCorrection,
                                QString *error = nullptr);
    static QStringList decodeImage(const QImage &image, QString *error = nullptr);
    static QStringList decodeFileImage(const QString &path, QString *error = nullptr);
};
