#pragma once

#include "WindowArrangementTypes.h"

#include <QVector>

namespace WindowArrangementNative {
QVector<ArrangementWindow> enumerateWindows();
QVector<ArrangementMonitor> enumerateMonitors();
bool readWindowGeometry(quintptr handle, ArrangementWindow *window);
bool identityIsCurrent(const ArrangementWindow &window, const QString &titleRule = {});
bool placeWindow(const ArrangementWindow &window, const QRect &rect, bool maximize = false,
                 const QString &titleRule = {});
}
