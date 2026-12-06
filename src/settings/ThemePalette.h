#pragma once

#include <QColor>
#include <QVariantMap>

class ThemePalette final
{
public:
    static QVariantMap build(bool dark, const QColor &accent, bool retro);
};
