#pragma once

#include "FileShelfManager.h"

#include <memory>

namespace FileShelfTransfer {
FileShelfManager::TransferSummary executeTransfers(
    const QVector<FileShelfManager::TransferItem> &items,
    const QString &destination, bool move,
    const std::shared_ptr<FileShelfManager::TransferControl> &control);
}
