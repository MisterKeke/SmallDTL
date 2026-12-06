#pragma once

#include <QtGlobal>

namespace QrCodeLimits {
inline constexpr qint64 MaximumImageBytes = 256LL * 1024 * 1024;
inline constexpr qint64 MaximumImagePixels = 64LL * 1024 * 1024;
inline constexpr qint64 MaximumInputBytes = 20LL * 1024;
inline constexpr int MaximumQrModulePixels = 20;
inline constexpr int MaximumQrMarginModules = 20;
}
