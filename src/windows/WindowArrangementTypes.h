#pragma once

#include <QRect>
#include <QString>

struct ArrangementWindow {
    quintptr handle = 0;
    quint32 processId = 0;
    QString title;
    QString executable;
    QString monitor;
    QRect rect;
    QRect workArea;
    bool maximized = false;
    bool selected = false;
};

struct ArrangementMonitor {
    QString device;
    QString name;
    QRect bounds;
    QRect workArea;
    bool primary = false;
    QString identity;
};
