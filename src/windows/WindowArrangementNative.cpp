#include "WindowArrangementNative.h"
#include "WindowArrangementMatching.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QVector>
#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace WindowArrangementNative {
#ifdef Q_OS_WIN
// Minimized GetWindowRect coordinates describe the iconic window, not its
// restored position. WINDOWPLACEMENT uses workspace coordinates for app windows.
bool readWindowGeometry(quintptr handle,ArrangementWindow *window)
{
    HWND hwnd = reinterpret_cast<HWND>(handle);
    WINDOWPLACEMENT placement{};placement.length=sizeof(placement);
    MONITORINFOEXW info{};info.cbSize=sizeof(info);
    if(!GetWindowPlacement(hwnd,&placement)||
       !GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info))return false;
    const bool minimized=IsIconic(hwnd)!=FALSE;
    window->maximized=IsZoomed(hwnd)!=FALSE ||
        (minimized&&(placement.flags&WPF_RESTORETOMAXIMIZED)!=0);
    RECT rect{};
    if(minimized||window->maximized){
        rect=placement.rcNormalPosition;
        if((GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)==0)
            OffsetRect(&rect,info.rcWork.left-info.rcMonitor.left,info.rcWork.top-info.rcMonitor.top);
    }else if(!GetWindowRect(hwnd,&rect))return false;
    window->rect=QRect(rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top);
    window->monitor=QString::fromWCharArray(info.szDevice);
    window->workArea=QRect(info.rcWork.left,info.rcWork.top,info.rcWork.right-info.rcWork.left,info.rcWork.bottom-info.rcWork.top);
    return !window->rect.isEmpty()&&!window->workArea.isEmpty();
}
struct DisplayName { QString name; QString identity; };
QHash<QString,DisplayName> displayNames()
{
    for (int attempt=0;attempt<3;++attempt) {
        UINT32 pathCount=0,modeCount=0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&pathCount,&modeCount)!=ERROR_SUCCESS)
            break;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const LONG status=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&pathCount,paths.data(),
                                             &modeCount,modes.data(),nullptr);
        if (status==ERROR_INSUFFICIENT_BUFFER) continue;
        if (status!=ERROR_SUCCESS) break;
        QHash<QString,DisplayName> names;
        for (UINT32 i=0;i<pathCount;++i) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(source),
                           paths[i].sourceInfo.adapterId,paths[i].sourceInfo.id};
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header={DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof(target),
                           paths[i].targetInfo.adapterId,paths[i].targetInfo.id};
            if (DisplayConfigGetDeviceInfo(&source.header)!=ERROR_SUCCESS ||
                DisplayConfigGetDeviceInfo(&target.header)!=ERROR_SUCCESS) continue;
            const QString device=QString::fromWCharArray(source.viewGdiDeviceName).toCaseFolded();
            if (!names.contains(device))
                names.insert(device,{QString::fromWCharArray(target.monitorFriendlyDeviceName).trimmed(),
                                     QString::fromWCharArray(target.monitorDevicePath)});
        }
        return names;
    }
    return {};
}
#else
bool readWindowGeometry(quintptr handle, ArrangementWindow *window) { Q_UNUSED(handle) Q_UNUSED(window) return false; }
#endif

namespace {
QString normalizedExecutable(const QString &path) { return WindowArrangementMatching::identity(path); }
}

bool identityIsCurrent(const ArrangementWindow &window,const QString &titleRule){
#ifdef Q_OS_WIN
    HWND hwnd=reinterpret_cast<HWND>(window.handle);if(!IsWindow(hwnd))return false;
    DWORD processId=0;GetWindowThreadProcessId(hwnd,&processId);if(!processId||processId!=window.processId)return false;
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,processId);if(!process)return false;
    wchar_t executable[32768]{};DWORD size=DWORD(std::size(executable));
    const bool readExecutable=QueryFullProcessImageNameW(process,0,executable,&size)!=FALSE;
    CloseHandle(process);
    if(!readExecutable||normalizedExecutable(QString::fromWCharArray(executable,int(size)))!=normalizedExecutable(window.executable))return false;
    if(!titleRule.isEmpty()){
        wchar_t title[1024]{};const int length=GetWindowTextW(hwnd,title,int(std::size(title)));
        if(length<=0||!QString::fromWCharArray(title,length).contains(titleRule,Qt::CaseInsensitive))return false;
    }
    return true;
#else
    Q_UNUSED(window) Q_UNUSED(titleRule) return false;
#endif
}
bool placeWindow(const ArrangementWindow &window,const QRect &rect,bool maximize,const QString &titleRule){
#ifdef Q_OS_WIN
    if(rect.isEmpty()||!identityIsCurrent(window,titleRule))return false;
    HWND hwnd=reinterpret_cast<HWND>(window.handle);
    WINDOWPLACEMENT placement{};placement.length=sizeof(placement);
    if(!GetWindowPlacement(hwnd,&placement))return false;
    RECT target{rect.x(),rect.y(),rect.x()+rect.width(),rect.y()+rect.height()};
    MONITORINFO info{};info.cbSize=sizeof(info);
    if(!GetMonitorInfoW(MonitorFromRect(&target,MONITOR_DEFAULTTONEAREST),&info))return false;
    if((GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)==0)
        OffsetRect(&target,info.rcMonitor.left-info.rcWork.left,info.rcMonitor.top-info.rcWork.top);
    // Set restored bounds and show state together, clearing any previous
    // restore-to-maximized flag. Posting avoids blocking on an unresponsive app.
    placement.rcNormalPosition=target;
    placement.flags=WPF_ASYNCWINDOWPLACEMENT;
    placement.showCmd=maximize?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE;
    return SetWindowPlacement(hwnd,&placement)!=FALSE;
#else
    Q_UNUSED(window) Q_UNUSED(rect) Q_UNUSED(maximize) Q_UNUSED(titleRule) return false;
#endif
}

QVector<ArrangementMonitor> enumerateMonitors(){
    QVector<ArrangementMonitor> result;
#ifdef Q_OS_WIN
    const auto names=displayNames();
    struct Context{QVector<ArrangementMonitor>*items;const QHash<QString,DisplayName>*names;};Context context{&result,&names};
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR handle,HDC,LPRECT,LPARAM data)->BOOL{auto *ctx=reinterpret_cast<Context*>(data);MONITORINFOEXW info{};info.cbSize=sizeof(info);if(!GetMonitorInfoW(handle,&info))return TRUE;ArrangementMonitor m;m.device=QString::fromWCharArray(info.szDevice);const auto name=ctx->names->value(m.device.toCaseFolded());m.name=name.name;m.identity=name.identity.isEmpty()?m.device:name.identity;m.bounds=QRect(info.rcMonitor.left,info.rcMonitor.top,info.rcMonitor.right-info.rcMonitor.left,info.rcMonitor.bottom-info.rcMonitor.top);m.workArea=QRect(info.rcWork.left,info.rcWork.top,info.rcWork.right-info.rcWork.left,info.rcWork.bottom-info.rcWork.top);m.primary=(info.dwFlags&MONITORINFOF_PRIMARY)!=0;ctx->items->append(m);return TRUE;},reinterpret_cast<LPARAM>(&context));
#endif
    return result;
}
QVector<ArrangementWindow> enumerateWindows(){
    QVector<ArrangementWindow> result;
#ifdef Q_OS_WIN
    const DWORD ownPid=GetCurrentProcessId();
    struct Context{QVector<ArrangementWindow>*items;DWORD ownPid;};Context context{&result,ownPid};
    EnumWindows([](HWND hwnd,LPARAM data)->BOOL{auto *ctx=reinterpret_cast<Context*>(data);if(!IsWindowVisible(hwnd)||(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)!=0)return TRUE;DWORD pid=0;GetWindowThreadProcessId(hwnd,&pid);if(!pid||pid==ctx->ownPid)return TRUE;
        wchar_t title[1024]{};const int len=GetWindowTextW(hwnd,title,1024);if(len<=0)return TRUE;
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);QString executable;if(process){wchar_t path[32768]{};DWORD size=DWORD(std::size(path));if(QueryFullProcessImageNameW(process,0,path,&size))executable=QString::fromWCharArray(path,int(size));CloseHandle(process);}if(executable.isEmpty())return TRUE;
        ArrangementWindow w;w.handle=reinterpret_cast<quintptr>(hwnd);w.processId=pid;w.title=QString::fromWCharArray(title,len);w.executable=executable;
        if(readWindowGeometry(reinterpret_cast<quintptr>(hwnd),&w))ctx->items->append(w);return TRUE;
    },reinterpret_cast<LPARAM>(&context));
#endif
    return result;
}

}
