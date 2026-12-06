#include "UnitTests.h"

void UnitTests::qrFileDecodeClipboardOwnershipAndGalleryRegistration()
{
    QString error;
    const QImage generated = QrCodeManager::generateImage(QStringLiteral("https://small.example/local"), 4, 4,
                                                          QStringLiteral("M"), &error);
    QVERIFY2(!generated.isNull(), qPrintable(error));
    const QString path = QDir(AppDataPaths::root()).filePath(QStringLiteral("qr-decode-source.png"));
    QVERIFY(generated.save(path));
    const QStringList fileResults = QrCodeManager::decodeFileImage(path, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(fileResults, QStringList{QStringLiteral("https://small.example/local")});

    ApplicationController controller;
    QrCodeManager *qr = controller.qrCode();
    QSignalSpy external(controller.screenshots()->clipboardService(),
                        &ClipboardService::externalContentAvailable);
    QVERIFY(qr->generate(QStringLiteral("clipboard-owned QR"), 3, 4, QStringLiteral("L")));
    QTRY_VERIFY_WITH_TIMEOUT(!qr->busy(), 5000);
    QVERIFY(qr->copyGeneratedImage());
    QTest::qWait(120);
    QCOMPARE(external.count(), 0);
    QVERIFY(!QGuiApplication::clipboard()->image().isNull());

    controller.screenshots()->setDestinationOverride(
        QDir(AppDataPaths::root()).filePath(QStringLiteral("unavailable-qr-gallery")));
    QVERIFY(qr->saveGeneratedToGallery().isEmpty());
    QVERIFY(qr->statusIsError());
    QVERIFY(qr->status().contains(QStringLiteral("destination"), Qt::CaseInsensitive));
    controller.screenshots()->setDestinationOverride(AppDataPaths::root());
    QVERIFY(qr->saveGeneratedToGallery(QStringLiteral("missing-qr-tag")).isEmpty());
    QVERIFY(qr->statusIsError());
    QVERIFY(qr->status().contains(QStringLiteral("tag"), Qt::CaseInsensitive));
    const QString tagId = controller.screenshots()->createTag(QStringLiteral("QR export"));
    QVERIFY(!tagId.isEmpty());
    controller.screenshots()->setDestinationOverride(AppDataPaths::root());
    QSignalSpy saves(controller.screenshots(), &ScreenshotManager::saveFinished);
    const QString saved = qr->saveGeneratedToGallery(tagId);
    QVERIFY(!saved.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(saves.count(), 1, 5000);
    QVERIFY(saves.first().at(1).toBool());
    bool found = false;
    for (const ScreenshotRecord &record : controller.screenshots()->database()->screenshots()) {
        if (QFileInfo(record.path).absoluteFilePath() == QFileInfo(saved).absoluteFilePath()) {
            found = true;
            QCOMPARE(record.source, QStringLiteral("qr-generated"));
            QCOMPARE(record.tags, QStringList{QStringLiteral("QR export")});
        }
    }
    QVERIFY(found);
    QVERIFY(QFileInfo::exists(path));
}

void UnitTests::qrSequenceActionsPersistAndRunSafely()
{
    ApplicationController controller;
    ActionManager *actions = controller.actions();
    const QString generateSequence = actions->createSequence(QStringLiteral("Generate QR"));
    QVERIFY(!generateSequence.isEmpty());
    const QString generateStep = actions->addStep(generateSequence, QStringLiteral("generateQr"));
    QVERIFY(!generateStep.isEmpty());
    QVERIFY(actions->updateStep(generateSequence, generateStep,
                               {{QStringLiteral("qrText"), QStringLiteral("sequence Unicode ✓")},
                                {QStringLiteral("qrPixelsPerModule"), 4},
                                {QStringLiteral("qrMarginModules"), 5},
                                {QStringLiteral("qrErrorCorrection"), QStringLiteral("H")}}));
    const ActionSequence *stored = actions->sequenceById(generateSequence);
    QVERIFY(stored);
    const QJsonObject encoded = ActionManager::serializeSequence(*stored);
    ActionSequence restored;
    QVERIFY(ActionManager::parseSequence(encoded, &restored));
    QCOMPARE(restored.steps.first().qrText, QStringLiteral("sequence Unicode ✓"));
    QCOMPARE(restored.steps.first().qrErrorCorrection, QStringLiteral("H"));
    QCOMPARE(restored.steps.first().qrPixelsPerModule, 4);
    QCOMPARE(restored.steps.first().qrMarginModules, 5);
    QVERIFY(actions->validationError(generateSequence).isEmpty());
    QVERIFY(controller.actionRunner()->start(generateSequence));
    QTRY_VERIFY_WITH_TIMEOUT(!controller.actionRunner()->running(), 5000);
    QVERIFY(!QGuiApplication::clipboard()->image().isNull());

    QString error;
    const QImage qrImage = QrCodeManager::generateImage(QStringLiteral("decode sequence result"), 4, 4,
                                                        QStringLiteral("M"), &error);
    QVERIFY2(!qrImage.isNull(), qPrintable(error));
    const QString imagePath = QDir(AppDataPaths::root()).filePath(QStringLiteral("qr-sequence-input.png"));
    QVERIFY(qrImage.save(imagePath));
    const QString decodeSequence = actions->createSequence(QStringLiteral("Decode QR"));
    QVERIFY(!decodeSequence.isEmpty());
    const QString decodeStep = actions->addStep(decodeSequence, QStringLiteral("decodeQrImage"));
    QVERIFY(!decodeStep.isEmpty());
    QVERIFY(actions->updateStep(decodeSequence, decodeStep, {{QStringLiteral("path"), imagePath}}));
    QVERIFY(actions->validationError(decodeSequence).isEmpty());
    QVERIFY(controller.actionRunner()->start(decodeSequence));
    QTRY_VERIFY_WITH_TIMEOUT(!controller.actionRunner()->running(), 5000);
    QVERIFY(controller.actionRunner()->status().contains(QStringLiteral("decode sequence result")));
    QCOMPARE(controller.qrCode()->results()->resultAt(0), QStringLiteral("decode sequence result"));
}

void UnitTests::qrGenerationUnicodeAndErrorCorrectionRoundTrips()
{
    const QString content = QStringLiteral("https://small.example/qr?city=İstanbul&lang=日本語 🚀");
    for (const QString &level : {QStringLiteral("L"), QStringLiteral("M"), QStringLiteral("Q"), QStringLiteral("H")}) {
        QString error;
        const QImage image = QrCodeManager::generateImage(content, 5, 4, level, &error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        QCOMPARE(image.width() % 5, 0);
        QCOMPARE(image.height() % 5, 0);
        QCOMPARE(image.pixelColor(0, 0), QColor(Qt::white));
        const QStringList results = QrCodeManager::decodeImage(image, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(results.contains(content));
    }
}

void UnitTests::qrDecodeRotatedMultipleAndInvalidImages()
{
    QString error;
    const QImage first = QrCodeManager::generateImage(QStringLiteral("first QR"), 5, 4, QStringLiteral("M"), &error);
    QVERIFY2(!first.isNull(), qPrintable(error));
    const QImage second = QrCodeManager::generateImage(QStringLiteral("second QR"), 5, 4, QStringLiteral("Q"), &error);
    QVERIFY2(!second.isNull(), qPrintable(error));

    const QImage rotated = first.transformed(QTransform().rotate(90));
    const QStringList rotatedResults = QrCodeManager::decodeImage(rotated, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(rotatedResults.contains(QStringLiteral("first QR")));

    QImage combined(first.width() + second.width() + 40,
                    qMax(first.height(), second.height()), QImage::Format_RGB32);
    combined.fill(Qt::white);
    QPainter painter(&combined);
    painter.drawImage(0, 0, first);
    painter.drawImage(first.width() + 40, 0, second);
    painter.end();
    const QStringList multiple = QrCodeManager::decodeImage(combined, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(multiple.contains(QStringLiteral("first QR")));
    QVERIFY(multiple.contains(QStringLiteral("second QR")));

    QImage blank(64, 64, QImage::Format_RGB32);
    blank.fill(Qt::white);
    QVERIFY(QrCodeManager::decodeImage(blank, &error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("No QR code")));
    QVERIFY(QrCodeManager::generateImage(QString(), 8, 4, QStringLiteral("M"), &error).isNull());
    QVERIFY(error.contains(QStringLiteral("Enter text")));
    QVERIFY(QrCodeManager::generateImage(QStringLiteral("ok"), 0, 4, QStringLiteral("M"), &error).isNull());
    QVERIFY(error.contains(QStringLiteral("module size")));
}
