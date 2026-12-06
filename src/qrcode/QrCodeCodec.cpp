#include "QrCodeCodec.h"
#include "QrCodeLimits.h"

#include <BarcodeFormat.h>
#include <BitMatrix.h>
#include <CharacterSet.h>
#include <MultiFormatWriter.h>
#include <ReadBarcode.h>
#include <ReaderOptions.h>

#include <QFileInfo>
#include <QImageReader>
#include <algorithm>
#include <exception>
#include <limits>

namespace {

bool validErrorCorrection(const QString &level)
{
    return level == QStringLiteral("L") || level == QStringLiteral("M") ||
           level == QStringLiteral("Q") || level == QStringLiteral("H");
}

QStringList decodeValidatedImage(const QImage &image, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return QStringList{};
    };
    if (image.isNull())
        return fail(QStringLiteral("The selected source does not contain a readable image."));
    const qint64 pixels = qint64(image.width()) * image.height();
    if (pixels <= 0 || pixels > QrCodeLimits::MaximumImagePixels || image.sizeInBytes() <= 0 ||
        image.sizeInBytes() > QrCodeLimits::MaximumImageBytes)
        return fail(QStringLiteral("Image exceeds the 64 megapixel / 256 MiB limit."));

    const QImage grayscale = image.convertToFormat(QImage::Format_Grayscale8);
    if (grayscale.isNull() || grayscale.sizeInBytes() > QrCodeLimits::MaximumImageBytes)
        return fail(QStringLiteral("Could not prepare the image within the 256 MiB limit."));

    const ZXing::ImageView view(grayscale.constBits(), grayscale.width(), grayscale.height(),
                                ZXing::ImageFormat::Lum, grayscale.bytesPerLine(), 1);
    const ZXing::ReaderOptions options = ZXing::ReaderOptions()
                                             .formats(ZXing::BarcodeFormat::QRCode)
                                             .tryRotate(true);
    const ZXing::Barcodes barcodes = ZXing::ReadBarcodes(view, options);
    QStringList decoded;
    decoded.reserve(static_cast<qsizetype>(barcodes.size()));
    for (const ZXing::Barcode &barcode : barcodes) {
        if (!barcode.isValid())
            continue;
        const std::string text = barcode.text();
        decoded.append(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())));
    }
    if (decoded.isEmpty())
        return fail(QStringLiteral("No QR code was detected in this image."));
    if (error)
        error->clear();
    return decoded;
}
}

QImage QrCodeCodec::generateImage(const QString &text, int pixelsPerModule,
                                    int marginModules, const QString &errorCorrection,
                                    QString *error)
{
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return QImage();
    };
    const QByteArray utf8 = text.toUtf8();
    if (text.trimmed().isEmpty())
        return fail(QStringLiteral("Enter text or a URL to generate a QR code."));
    if (utf8.size() > QrCodeLimits::MaximumInputBytes)
        return fail(QStringLiteral("QR content is limited to 20 KiB of UTF-8 text."));
    if (pixelsPerModule < 1 || pixelsPerModule > QrCodeLimits::MaximumQrModulePixels ||
        marginModules < 0 || marginModules > QrCodeLimits::MaximumQrMarginModules ||
        !validErrorCorrection(errorCorrection))
        return fail(QStringLiteral("Choose a module size from 1–20, margin from 0–20, and error correction L/M/Q/H."));
    try {
        const int errorCorrectionValue = errorCorrection == QStringLiteral("L") ? 2 :
                                         errorCorrection == QStringLiteral("M") ? 4 :
                                         errorCorrection == QStringLiteral("Q") ? 6 : 8;
        ZXing::MultiFormatWriter writer(ZXing::BarcodeFormat::QRCode);
        writer.setEncoding(ZXing::CharacterSet::UTF8)
              .setEccLevel(errorCorrectionValue)
              .setMargin(marginModules);
        const std::string utf8Text(utf8.constData(), static_cast<size_t>(utf8.size()));
        const ZXing::BitMatrix matrix = writer.encode(utf8Text, 0, 0);
        if (matrix.width() <= 0 || matrix.height() <= 0)
            return fail(QStringLiteral("The QR library returned an empty matrix."));

        const qint64 width = qint64(matrix.width()) * pixelsPerModule;
        const qint64 height = qint64(matrix.height()) * pixelsPerModule;
        const qint64 pixels = width * height;
        if (width > std::numeric_limits<int>::max() || height > std::numeric_limits<int>::max() ||
            pixels <= 0 || pixels > QrCodeLimits::MaximumImagePixels || pixels * 4 > QrCodeLimits::MaximumImageBytes)
            return fail(QStringLiteral("Generated QR image exceeds the 64 megapixel / 256 MiB limit."));
        QImage output(static_cast<int>(width), static_cast<int>(height), QImage::Format_RGB32);
        if (output.isNull())
            return fail(QStringLiteral("Could not allocate the generated QR image."));
        output.fill(Qt::white);
        for (int y = 0; y < matrix.height(); ++y) {
            for (int repeatY = 0; repeatY < pixelsPerModule; ++repeatY) {
                QRgb *line = reinterpret_cast<QRgb *>(output.scanLine(y * pixelsPerModule + repeatY));
                for (int x = 0; x < matrix.width(); ++x) {
                    const QRgb color = matrix.get(x, y) ? qRgb(0, 0, 0) : qRgb(255, 255, 255);
                    std::fill_n(line + x * pixelsPerModule, pixelsPerModule, color);
                }
            }
        }
        if (error)
            error->clear();
        return output;
    } catch (const std::exception &exception) {
        return fail(QStringLiteral("QR generation failed: %1").arg(QString::fromUtf8(exception.what())));
    }
}

QStringList QrCodeCodec::decodeImage(const QImage &image, QString *error)
{
    return decodeValidatedImage(image, error);
}

QStringList QrCodeCodec::decodeFileImage(const QString &path, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return QStringList{};
    };
    const QFileInfo file(path);
    if (!file.exists() || !file.isFile())
        return fail(QStringLiteral("The image file is unavailable: %1").arg(path));
    if (file.size() < 0 || file.size() > QrCodeLimits::MaximumImageBytes)
        return fail(QStringLiteral("Image file exceeds the 256 MiB limit."));
    QImageReader reader(file.absoluteFilePath());
    reader.setAutoTransform(true);
    const QSize dimensions = reader.size();
    if (dimensions.isValid()) {
        const qint64 pixels = qint64(dimensions.width()) * dimensions.height();
        if (pixels <= 0 || pixels > QrCodeLimits::MaximumImagePixels || pixels * 4 > QrCodeLimits::MaximumImageBytes)
            return fail(QStringLiteral("Image exceeds the 64 megapixel / 256 MiB limit."));
    }
    const QImage image = reader.read();
    if (image.isNull())
        return fail(QStringLiteral("Could not read image: %1").arg(reader.errorString()));
    return decodeValidatedImage(image, error);
}

