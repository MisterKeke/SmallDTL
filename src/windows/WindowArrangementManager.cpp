#include "WindowArrangementManager.h"
#include "WindowArrangementNative.h"
#include "WindowArrangementMatching.h"

#include "../app/AppDataPaths.h"
#include "../app/JsonValidation.h"
#include "../profiles/ProfileManager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <cmath>
#include <utility>
#include <vector>
#include <QUuid>
#include <QtConcurrent/QtConcurrentRun>


namespace {
QString makeId(){return QUuid::createUuid().toString(QUuid::WithoutBraces);}
QString normalizedExecutable(const QString &path){return WindowArrangementMatching::identity(path);}
QVariantMap slotToMap(const WindowLayoutSlot &slot,int index){
    return {{QStringLiteral("index"),index},{QStringLiteral("executable"),slot.executable},
            {QStringLiteral("titleRule"),slot.titleRule},{QStringLiteral("monitor"),slot.monitor},
            {QStringLiteral("maximized"),slot.maximized},
            {QStringLiteral("x"),slot.rect.x},{QStringLiteral("y"),slot.rect.y},
            {QStringLiteral("width"),slot.rect.width},{QStringLiteral("height"),slot.rect.height}};
}
}

WindowArrangementManager::WindowArrangementManager(ProfileManager *profiles,QObject *parent)
    : QAbstractListModel(parent),m_profiles(profiles)
{
    loadLayouts();
    connect(&m_windowWatcher,&QFutureWatcher<QVector<ArrangementWindow>>::finished,this,[this]{
        finishWindowJob(m_windowWatcher.result());
    });
    connect(m_profiles,&ProfileManager::activeProfileChanged,this,[this]{
        setSelectedLayoutId({});m_previewLayoutId.clear();m_resolutions.clear();m_preview.clear();
        emit previewChanged();emit layoutsChanged();
    });
    connect(m_profiles,&ProfileManager::profilesChanged,this,[this]{
        bool removed=false;for(int i=m_layouts.size()-1;i>=0;--i)if(!m_profiles->profileById(m_layouts.at(i).profileId)){m_layouts.removeAt(i);removed=true;}
        if(removed){saveLayouts();if(layoutIndex(m_selectedLayoutId)<0)setSelectedLayoutId({});if(layoutIndex(m_previewLayoutId)<0){m_previewLayoutId.clear();m_resolutions.clear();m_preview.clear();emit previewChanged();}}
        emit layoutsChanged();
    });
    refreshWindows();
}

int WindowArrangementManager::rowCount(const QModelIndex &parent)const{return parent.isValid()?0:m_windows.size();}
QVariant WindowArrangementManager::data(const QModelIndex &index,int role)const{
    if(!index.isValid()||index.row()<0||index.row()>=m_windows.size())return{};
    const ArrangementWindow &w=m_windows.at(index.row());
    switch(role){case WindowIdRole:return QString::number(w.handle);case TitleRole:return w.title;
    case ExecutableRole:return w.executable;case MonitorRole:return w.monitor;case SelectedRole:return w.selected;
    case MaximizeRole:return w.maximized;case MonitorLabelRole:return monitorLabel(w.monitor);default:return{};}
}
QHash<int,QByteArray> WindowArrangementManager::roleNames()const{return{{WindowIdRole,"windowId"},{TitleRole,"title"},{ExecutableRole,"executable"},{MonitorRole,"monitor"},{SelectedRole,"selected"},{MaximizeRole,"maximized"},{MonitorLabelRole,"monitorLabel"}};}
QVariantList WindowArrangementManager::layouts()const{
    QVariantList result;const QString active=m_profiles->activeProfileId();
    for(const WindowLayout &layout:m_layouts)if(layout.profileId==active)
        result.append(QVariantMap{{QStringLiteral("id"),layout.id},{QStringLiteral("layoutId"),layout.id},{QStringLiteral("name"),layout.name},{QStringLiteral("count"),layout.rules.size()}});
    return result;
}
void WindowArrangementManager::setSelectedLayoutId(const QString &id){if(m_selectedLayoutId==id)return;m_selectedLayoutId=id;emit selectedLayoutIdChanged();}
void WindowArrangementManager::setBusy(bool value){if(m_busy==value)return;m_busy=value;emit busyChanged();}
void WindowArrangementManager::setStatus(const QString &message,bool isError){if(m_status==message)return;m_status=message;emit statusChanged();if(isError)emit errorOccurred(message);}
int WindowArrangementManager::windowIndex(quintptr handle)const{for(int i=0;i<m_windows.size();++i)if(m_windows.at(i).handle==handle)return i;return-1;}
int WindowArrangementManager::layoutIndex(const QString &id)const{for(int i=0;i<m_layouts.size();++i)if(m_layouts.at(i).id==id)return i;return-1;}
QVector<int> WindowArrangementManager::selectedRows()const{QVector<int> rows;for(int i=0;i<m_windows.size();++i)if(m_windows.at(i).selected)rows.append(i);return rows;}
void WindowArrangementManager::updateMonitorList(){
    m_monitorRecords=enumerateMonitors();m_monitors.clear();
    for(const Monitor &monitor:m_monitorRecords)m_monitors.append(QVariantMap{{QStringLiteral("device"),monitor.device},{QStringLiteral("name"),monitorLabel(monitor.device)},{QStringLiteral("friendlyName"),monitor.name},{QStringLiteral("nickname"),monitorNickname(monitor.device)},{QStringLiteral("primary"),monitor.primary},{QStringLiteral("x"),monitor.workArea.x()},{QStringLiteral("y"),monitor.workArea.y()},{QStringLiteral("width"),monitor.workArea.width()},{QStringLiteral("height"),monitor.workArea.height()}});
    emit monitorsChanged();
    if(!m_windows.isEmpty())emit dataChanged(index(0),index(m_windows.size()-1),{MonitorLabelRole});
}

QString WindowArrangementManager::monitorNickname(const QString &device)const{
    for(const Monitor &monitor:m_monitorRecords)if(monitor.device==device)
        return m_monitorNicknames.value(monitor.identity);
    return {};
}
QString WindowArrangementManager::monitorLabel(const QString &device)const{
    for(int i=0;i<m_monitorRecords.size();++i){
        const Monitor &monitor=m_monitorRecords.at(i);if(monitor.device!=device)continue;
        QString name=m_monitorNicknames.value(monitor.identity,monitor.name);
        if(name.isEmpty())name=QStringLiteral("Display %1").arg(i+1);
        int duplicates=0;
        for(const Monitor &other:m_monitorRecords)
            if(m_monitorNicknames.value(other.identity,other.name)==name)++duplicates;
        if(duplicates>1)name+=QStringLiteral(" (Display %1)").arg(i+1);
        return QStringLiteral("%1 · %2 × %3%4").arg(name).arg(monitor.bounds.width())
            .arg(monitor.bounds.height()).arg(monitor.primary?QStringLiteral(" · Primary"):QString());
    }
    return QStringLiteral("Disconnected display");
}
bool WindowArrangementManager::setMonitorNickname(const QString &device,const QString &nickname){
    const QString cleaned=nickname.trimmed();
    if(cleaned.size()>120){setStatus(QStringLiteral("Monitor nicknames can contain at most 120 characters."),true);return false;}
    const auto found=std::find_if(m_monitorRecords.cbegin(),m_monitorRecords.cend(),
                                [&device](const Monitor &monitor){return monitor.device==device;});
    if(found==m_monitorRecords.cend()){setStatus(QStringLiteral("The selected display is no longer available."),true);return false;}
    const auto previous=m_monitorNicknames;
    if(cleaned.isEmpty())m_monitorNicknames.remove(found->identity);
    else m_monitorNicknames.insert(found->identity,cleaned);
    if(!saveLayouts()){m_monitorNicknames=previous;return false;}
    updateMonitorList();rebuildPreview();return true;
}

void WindowArrangementManager::refreshWindows(){
    enqueueWindowJob(WindowJob{});
}

bool WindowArrangementManager::enqueueWindowJob(const WindowJob &job)
{
    if (job.kind == WindowJobKind::Refresh) {
        if ((m_hasCurrentWindowJob && m_currentWindowJob.kind == WindowJobKind::Refresh) ||
            std::any_of(m_windowJobs.cbegin(), m_windowJobs.cend(), [](const WindowJob &queued) {
                return queued.kind == WindowJobKind::Refresh;
            }))
            return true;
    }
    if (m_windowJobs.size() >= 16) {
        const QString message = QStringLiteral("The window operation queue is full; try again after the current refresh finishes.");
        setStatus(message, true);
        if (job.kind == WindowJobKind::Apply)
            emit layoutApplyFinished(job.requestId, false, message);
        return false;
    }
    m_windowJobs.enqueue(job);
    setBusy(true);
    startNextWindowJob();
    return true;
}

void WindowArrangementManager::startNextWindowJob()
{
    if (m_windowWatcher.isRunning() || m_hasCurrentWindowJob || m_windowJobs.isEmpty()) {
        setBusy(m_windowWatcher.isRunning() || m_hasCurrentWindowJob || !m_windowJobs.isEmpty());
        return;
    }
    m_currentWindowJob = m_windowJobs.dequeue();
    m_hasCurrentWindowJob = true;
    updateMonitorList();
    if (m_currentWindowJob.kind == WindowJobKind::Refresh)
        setStatus(QStringLiteral("Refreshing open windows…"));
    else if (m_currentWindowJob.kind == WindowJobKind::Preview)
        setStatus(QStringLiteral("Refreshing windows for layout preview…"));
    else
        setStatus(QStringLiteral("Refreshing windows before applying the layout…"));
    setBusy(true);
    m_windowWatcher.setFuture(QtConcurrent::run(&WindowArrangementManager::enumerateWindows));
}

void WindowArrangementManager::finishWindowJob(const QVector<ArrangementWindow> &windows)
{
    const WindowJob job = m_currentWindowJob;
    QHash<quintptr, ArrangementWindow> previous;
    for (const ArrangementWindow &window : std::as_const(m_windows))
        if (window.selected)
            previous.insert(window.handle, window);
    QVector<ArrangementWindow> refreshed = windows;
    for (ArrangementWindow &window : refreshed) {
        const auto old = previous.constFind(window.handle);
        window.selected = old != previous.cend() && old->processId == window.processId &&
                          normalizedExecutable(old->executable) == normalizedExecutable(window.executable);
    }
    beginResetModel();
    m_windows = std::move(refreshed);
    endResetModel();
    emit windowsChanged();

    if (job.kind == WindowJobKind::Refresh) {
        rebuildPreview();
        if(!m_startupNotice.isEmpty()){
            setStatus(m_startupNotice);m_startupNotice.clear();
        }else setStatus(QStringLiteral("Found %1 eligible open window(s). Select windows to arrange.").arg(m_windows.size()));
    } else if (job.kind == WindowJobKind::Preview) {
        if (m_selectedLayoutId == job.layoutId) {
            m_previewLayoutId = job.layoutId;
            m_resolutions = job.resolutions;
            rebuildPreview();
            setStatus(QStringLiteral("Layout preview refreshed. Review matched, missing, and ambiguous windows."));
        }
    } else {
        m_previewLayoutId = job.layoutId;
        m_resolutions = job.resolutions;
        rebuildPreview();
        const bool cancelled = m_cancelledApplyRequests.remove(job.requestId) > 0;
        QString error;
        const bool success = !cancelled && applyFreshLayout(job.layoutId, &error);
        if (cancelled) {
            error = QStringLiteral("Window layout application was cancelled.");
            setStatus(error);
        } else if (!success) {
            if (error.isEmpty()) error = QStringLiteral("Could not apply the saved window layout.");
            setStatus(error, true);
        }
        emit layoutApplyFinished(job.requestId, success, error);
    }

    m_currentWindowJob = {};
    m_hasCurrentWindowJob = false;
    setBusy(!m_windowJobs.isEmpty());
    startNextWindowJob();
}
void WindowArrangementManager::setWindowSelected(const QString &windowId,bool selected){
    bool ok=false;const quintptr handle=windowId.toULongLong(&ok);const int row=ok?windowIndex(handle):-1;if(row<0)return;
    if(m_windows[row].selected==selected)return;m_windows[row].selected=selected;emit dataChanged(index(row),index(row),{SelectedRole});
}
void WindowArrangementManager::selectRange(int first,int last,bool additive,bool toggle){
    if(m_windows.isEmpty())return;first=qBound(0,first, m_windows.size()-1);last=qBound(0,last,m_windows.size()-1);
    if(!additive&&!toggle)for(int i=0;i<m_windows.size();++i)m_windows[i].selected=false;
    const int low=qMin(first,last),high=qMax(first,last);
    for(int i=low;i<=high;++i)m_windows[i].selected=toggle?!m_windows[i].selected:true;
    emit dataChanged(index(0),index(m_windows.size()-1),{SelectedRole});
}
void WindowArrangementManager::selectAll(){for(auto &window:m_windows)window.selected=true;if(!m_windows.isEmpty())emit dataChanged(index(0),index(m_windows.size()-1),{SelectedRole});}
void WindowArrangementManager::clearSelection(){for(auto &window:m_windows)window.selected=false;if(!m_windows.isEmpty())emit dataChanged(index(0),index(m_windows.size()-1),{SelectedRole});}

WindowArrangementManager::Monitor WindowArrangementManager::monitorFor(const QString &device)const{
    for(const Monitor &monitor:m_monitorRecords)if(monitor.device==device)return monitor;
    for(const Monitor &monitor:m_monitorRecords)if(monitor.primary)return monitor;
    return m_monitorRecords.isEmpty()?Monitor{}:m_monitorRecords.first();
}
void WindowArrangementManager::capturePrevious(const QVector<quintptr> &handles){
    QVector<Snapshot> snapshot;
#ifdef Q_OS_WIN
    for(quintptr value:handles){const int row=windowIndex(value);if(row<0)continue;ArrangementWindow window=m_windows.at(row);if(WindowArrangementNative::identityIsCurrent(window)&&WindowArrangementNative::readWindowGeometry(value,&window))snapshot.append({value,window.processId,window.executable,window.rect,window.maximized});}
#else
    Q_UNUSED(handles)
#endif
    if(!snapshot.isEmpty())m_previous=std::move(snapshot);
}
bool WindowArrangementManager::windowIdentityIsCurrent(const ArrangementWindow &window,const QString &titleRule)const{
    return WindowArrangementNative::identityIsCurrent(window,titleRule);
}
bool WindowArrangementManager::placeWindow(const ArrangementWindow &window,const QRect &rect,bool maximize,const QString &titleRule)const{
    return WindowArrangementNative::placeWindow(window,rect,maximize,titleRule);
}
bool WindowArrangementManager::arrangeSelected(const QString &placement){
    updateMonitorList();
    const QVector<int> rows=selectedRows();if(rows.isEmpty()){setStatus(QStringLiteral("Select one or more windows first."),true);return false;}
    const auto normalized=WindowArrangementGeometry::placement(placement);QVector<quintptr> handles;for(int row:rows)handles.append(m_windows.at(row).handle);capturePrevious(handles);int placed=0,failed=0;
    for(int row:rows){const auto &window=m_windows.at(row);const Monitor monitor=monitorFor(window.monitor);
        const QRect target=WindowArrangementGeometry::denormalize(normalized,monitor.workArea);
        if(placeWindow(window,target,placement==QStringLiteral("maximize")))++placed;else ++failed;}
    setStatus(QStringLiteral("Arrangement requested for %1 window(s); %2 unavailable.").arg(placed).arg(failed),failed>0);return failed==0;
}
bool WindowArrangementManager::moveSelectedToMonitor(const QString &device){
    updateMonitorList();
    const QVector<int> rows=selectedRows();if(rows.isEmpty()){setStatus(QStringLiteral("Select one or more windows first."),true);return false;}
    if(std::none_of(m_monitorRecords.cbegin(),m_monitorRecords.cend(),[&device](const Monitor &monitor){return monitor.device==device;})){setStatus(QStringLiteral("The selected monitor is no longer connected. Refresh and choose an available monitor."),true);return false;}
    const Monitor targetMonitor=monitorFor(device);if(targetMonitor.workArea.isEmpty()){setStatus(QStringLiteral("No usable monitor work area is available."),true);return false;}
    QVector<quintptr> handles;for(int row:rows)handles.append(m_windows.at(row).handle);capturePrevious(handles);int placed=0,failed=0;
    for(int row:rows){const auto &window=m_windows.at(row);const auto source=window.workArea.isEmpty()?targetMonitor.workArea:window.workArea;
        const auto normalized=WindowArrangementGeometry::normalize(window.rect,source);
        if(placeWindow(window,WindowArrangementGeometry::denormalize(normalized,targetMonitor.workArea),false))++placed;else ++failed;}
    setStatus(QStringLiteral("Move requested for %1 window(s); %2 unavailable.").arg(placed).arg(failed),failed>0);return failed==0;
}
bool WindowArrangementManager::restorePreviousArrangement(){
    if(m_previous.isEmpty()){setStatus(QStringLiteral("There is no previous arrangement to restore."),true);return false;}
    QVector<Snapshot> snapshots=m_previous;m_previous.clear();int restored=0,failed=0;
    for(const auto &snapshot:snapshots){ArrangementWindow window;window.handle=snapshot.handle;window.processId=snapshot.processId;window.executable=snapshot.executable;if(placeWindow(window,snapshot.rect,snapshot.maximized))++restored;else ++failed;}
    setStatus(QStringLiteral("Restore requested for %1 window(s); %2 unavailable.").arg(restored).arg(failed),failed>0);return failed==0;
}

QString WindowArrangementManager::saveSelectedLayout(const QString &name){
    const QString normalized=name.trimmed();const auto rows=selectedRows();
    if(normalized.isEmpty()||normalized.size()>120||rows.isEmpty()){setStatus(rows.isEmpty()?QStringLiteral("Select windows before saving a layout."):QStringLiteral("Enter a layout name of 1–120 characters."),true);return{};}
    if(m_layouts.size()>=500||rows.size()>100){setStatus(m_layouts.size()>=500?QStringLiteral("The maximum of 500 saved layouts has been reached."):QStringLiteral("A layout can contain at most 100 window rules."),true);return{};}
    WindowLayout layout;layout.id=makeId();layout.name=normalized;layout.profileId=m_profiles->activeProfileId();
    for(int row:rows){auto window=m_windows.at(row);
#ifdef Q_OS_WIN
        if(!windowIdentityIsCurrent(window)||!WindowArrangementNative::readWindowGeometry(window.handle,&window)){
            setStatus(QStringLiteral("A selected window is no longer available. Refresh and select the windows again."),true);return{};
        }
#endif
        if(window.executable.isEmpty()||window.workArea.isEmpty()){
            setStatus(QStringLiteral("A selected window has no usable identity or display geometry."),true);return{};
        }
        // Keep saved values within the same bounds enforced when loading them.
        const auto rect=WindowArrangementGeometry::normalize(
            WindowArrangementGeometry::denormalize(WindowArrangementGeometry::normalize(window.rect,window.workArea),window.workArea),window.workArea);
        layout.rules.append({window.executable,QString(),window.monitor,rect,window.maximized});}
    m_layouts.append(layout);if(!saveLayouts()){m_layouts.removeLast();return{};}setSelectedLayoutId(layout.id);emit layoutsChanged();setStatus(QStringLiteral("Saved layout %1 with %2 window rule(s).").arg(layout.name).arg(layout.rules.size()));return layout.id;
}
bool WindowArrangementManager::renameLayout(const QString &id,const QString &name){const int row=layoutIndex(id);const QString normalized=name.trimmed();if(row<0||normalized.isEmpty()||normalized.size()>120)return false;const QString old=m_layouts[row].name;m_layouts[row].name=normalized;if(!saveLayouts()){m_layouts[row].name=old;return false;}emit layoutsChanged();return true;}
bool WindowArrangementManager::deleteLayout(const QString &id)
{
    const int row = layoutIndex(id);
    if (row < 0) return false;
    QVector<Profile> profiles = m_profiles->profiles();
    profiles.append(m_profiles->globalProfile());
    for (const Profile &profile : profiles) {
        for (const auto &binding : profile.hotkeys) {
            if (binding.actionType == QStringLiteral("applyWindowLayout") && binding.layoutId == id) {
                setStatus(QStringLiteral("Remove the shortcut referencing this layout in %1 before deleting it.").arg(profile.name), true);
                return false;
            }
        }
        for (const auto &sequence : profile.sequences) for (const auto &step : sequence.steps) {
            if (step.type == QStringLiteral("applyWindowLayout") && step.layoutId == id) {
                setStatus(QStringLiteral("Remove the layout step from %1 in %2 before deleting this layout.").arg(sequence.name, profile.name), true);
                return false;
            }
        }
    }
    const WindowLayout old = m_layouts.takeAt(row);
    if (!saveLayouts()) { m_layouts.insert(row, old); return false; }
    if (m_selectedLayoutId == id) setSelectedLayoutId({});
    if (m_previewLayoutId == id) { m_previewLayoutId.clear(); m_preview.clear(); emit previewChanged(); }
    emit layoutsChanged();
    return true;
}
QVariantList WindowArrangementManager::layoutSlots(const QString &id)const{QVariantList result;const int row=layoutIndex(id);if(row<0)return result;for(int i=0;i<m_layouts[row].rules.size();++i)result.append(slotToMap(m_layouts[row].rules.at(i),i));return result;}
bool WindowArrangementManager::setTitleRule(const QString &id,int slotIndex,const QString &rule){const int row=layoutIndex(id);if(row<0||slotIndex<0||slotIndex>=m_layouts[row].rules.size()||rule.size()>300)return false;const QString old=m_layouts[row].rules[slotIndex].titleRule;m_layouts[row].rules[slotIndex].titleRule=rule.trimmed();if(!saveLayouts()){m_layouts[row].rules[slotIndex].titleRule=old;return false;}if(m_previewLayoutId==id){m_resolutions.remove(slotIndex);rebuildPreview();}return true;}
bool WindowArrangementManager::previewLayout(const QString &id)
{
    if (layoutIndex(id) < 0) {
        setStatus(QStringLiteral("The saved layout is unavailable."), true);
        return false;
    }
    WindowJob job;
    job.kind = WindowJobKind::Preview;
    job.layoutId = id;
    if (m_previewLayoutId == id)
        job.resolutions = m_resolutions;
    setSelectedLayoutId(id);
    m_preview.clear();
    emit previewChanged();
    return enqueueWindowJob(job);
}

bool WindowArrangementManager::resolveAmbiguous(int slotIndex,const QString &windowId)
{
    bool ok = false;
    const quintptr handle = windowId.toULongLong(&ok);
    const int layout = layoutIndex(m_previewLayoutId);
    if (!ok || layout < 0 || slotIndex < 0 || slotIndex >= m_layouts.at(layout).rules.size())
        return false;
    const int row = windowIndex(handle);
    if (row < 0)
        return false;
    const auto &slot = m_layouts.at(layout).rules.at(slotIndex);
    const ArrangementWindow &window = m_windows.at(row);
    if (normalizedExecutable(window.executable) != normalizedExecutable(slot.executable) ||
        (!slot.titleRule.isEmpty() && !window.title.contains(slot.titleRule, Qt::CaseInsensitive)) ||
        !windowIdentityIsCurrent(window, slot.titleRule))
        return false;
    m_resolutions.insert(slotIndex, handle);
    rebuildPreview();
    return true;
}
void WindowArrangementManager::rebuildPreview(){
    QVariantList rows;const int li=layoutIndex(m_previewLayoutId);if(li<0){m_preview.clear();emit previewChanged();return;}
    QStringList executables,titles;for(const auto &window:m_windows){executables.append(window.executable);titles.append(window.title);}
    for(int slotIndex=0;slotIndex<m_layouts[li].rules.size();++slotIndex){const auto &slot=m_layouts[li].rules.at(slotIndex);QVariantList candidates;
        const QVector<int> matched=WindowArrangementMatching::matchingRows(slot.executable,slot.titleRule,executables,titles);
        for(int row:matched){const auto &window=m_windows.at(row);candidates.append(QVariantMap{{QStringLiteral("id"),QString::number(window.handle)},{QStringLiteral("title"),window.title}});}
        QString state=candidates.isEmpty()?QStringLiteral("Missing"):candidates.size()>1?QStringLiteral("Ambiguous"):QStringLiteral("Matched");
        const quintptr resolved=m_resolutions.value(slotIndex,0);bool stillCandidate=false;
        if(resolved){for(const auto &candidate:candidates)if(candidate.toMap().value(QStringLiteral("id")).toString()==QString::number(resolved)){stillCandidate=true;break;}if(!stillCandidate){m_resolutions.remove(slotIndex);}else state=QStringLiteral("Resolved");}
        const Monitor monitor=monitorFor(slot.monitor);const bool monitorMissing=monitor.device!=slot.monitor;
        rows.append(QVariantMap{{QStringLiteral("index"),slotIndex},{QStringLiteral("executable"),slot.executable},
            {QStringLiteral("titleRule"),slot.titleRule},{QStringLiteral("monitor"),slot.monitor},
            {QStringLiteral("monitorMissing"),monitorMissing},{QStringLiteral("monitorLabel"),monitorLabel(slot.monitor)},{QStringLiteral("status"),state},
            {QStringLiteral("candidates"),candidates},{QStringLiteral("resolvedId"),stillCandidate?QString::number(resolved):QString()}});
    }
    m_preview=rows;emit previewChanged();
}
bool WindowArrangementManager::applyLayout(const QString &id)
{
    return requestApplyLayout(id) != 0;
}

quint64 WindowArrangementManager::requestApplyLayout(const QString &id)
{
    if (layoutIndex(id) < 0) {
        setStatus(QStringLiteral("The saved layout is unavailable."), true);
        return 0;
    }
    WindowJob job;
    job.kind = WindowJobKind::Apply;
    job.layoutId = id;
    job.requestId = m_nextApplyRequestId++;
    if (job.requestId == 0)
        job.requestId = m_nextApplyRequestId++;
    if (m_previewLayoutId == id)
        job.resolutions = m_resolutions;
    setSelectedLayoutId(id);
    if (m_previewLayoutId != id) {
        m_preview.clear();
        emit previewChanged();
    }
    if (!enqueueWindowJob(job))
        return 0;
    return job.requestId;
}

void WindowArrangementManager::cancelApplyLayout(quint64 requestId)
{
    if (!requestId)
        return;
    QQueue<WindowJob> retained;
    while (!m_windowJobs.isEmpty()) {
        const WindowJob job = m_windowJobs.dequeue();
        if (job.kind != WindowJobKind::Apply || job.requestId != requestId)
            retained.enqueue(job);
    }
    m_windowJobs = std::move(retained);
    if (m_hasCurrentWindowJob && m_currentWindowJob.kind == WindowJobKind::Apply &&
        m_currentWindowJob.requestId == requestId)
        m_cancelledApplyRequests.insert(requestId);
    setBusy(m_windowWatcher.isRunning() || m_hasCurrentWindowJob || !m_windowJobs.isEmpty());
}

bool WindowArrangementManager::applyFreshLayout(const QString &id,QString *error)
{
    const int layoutRow = layoutIndex(id);
    if (layoutRow < 0) {
        if (error) *error = QStringLiteral("The saved window layout is no longer available.");
        return false;
    }
    const WindowLayout layout = m_layouts.at(layoutRow);
    struct Placement { ArrangementWindow window; QRect rect; bool maximize=false; QString titleRule; };
    QVector<Placement> placements;
    int skipped = 0;
    for (int slotIndex = 0; slotIndex < layout.rules.size(); ++slotIndex) {
        const WindowLayoutSlot &slot = layout.rules.at(slotIndex);
        QStringList executables, titles;
        for (const ArrangementWindow &window : m_windows) {
            executables.append(window.executable);
            titles.append(window.title);
        }
        const QVector<int> candidates = WindowArrangementMatching::matchingRows(
            slot.executable, slot.titleRule, executables, titles);
        const quintptr resolved = m_resolutions.value(slotIndex, 0);
        if (candidates.size() > 1 && !resolved) {
            if (error) *error = QStringLiteral("The refreshed layout preview has ambiguous matches. Resolve them in Window Arrangements before applying.");
            return false;
        }
        int matchedRow = -1;
        if (resolved) {
            matchedRow = windowIndex(resolved);
            if (matchedRow < 0 || !candidates.contains(matchedRow)) {
                if (error) *error = QStringLiteral("A previously resolved window is no longer a valid match. Review the refreshed preview.");
                return false;
            }
        } else if (candidates.size() == 1) {
            matchedRow = candidates.first();
        }
        if (matchedRow < 0) {
            ++skipped;
            continue;
        }
        const ArrangementWindow window = m_windows.at(matchedRow);
        if (!windowIdentityIsCurrent(window, slot.titleRule)) {
            ++skipped;
            continue;
        }
        const Monitor monitor = monitorFor(slot.monitor);
        if (monitor.workArea.isEmpty()) {
            ++skipped;
            continue;
        }
        placements.append({window, WindowArrangementGeometry::denormalize(slot.rect, monitor.workArea),
                           slot.maximized, slot.titleRule});
    }
    if (placements.isEmpty()) {
        const QString message = QStringLiteral("No current windows matched this layout; missing or inaccessible matches were skipped.");
        if (error) *error = message;
        setStatus(message, true);
        return false;
    }
    QVector<quintptr> handles;
    for (const Placement &placement : std::as_const(placements))
        handles.append(placement.window.handle);
    capturePrevious(handles);
    int placed = 0;
    for (const Placement &placement : std::as_const(placements)) {
        if (placeWindow(placement.window, placement.rect, placement.maximize, placement.titleRule))
            ++placed;
        else
            ++skipped;
    }
    const bool disconnected = std::any_of(layout.rules.cbegin(), layout.rules.cend(), [this](const WindowLayoutSlot &slot) {
        return monitorFor(slot.monitor).device != slot.monitor;
    });
    const QString message = QStringLiteral("Applied %1 window(s); skipped %2 missing or unavailable match(es).%3")
                                .arg(placed).arg(skipped)
                                .arg(disconnected ? QStringLiteral(" Disconnected monitors used the primary monitor.") : QString());
    setStatus(message, placed == 0 || skipped > 0);
    if (placed == 0 && error)
        *error = message;
    return placed > 0;
}
QVariantList WindowArrangementManager::layoutOptions()const{QVariantList result;for(const auto &layout:m_layouts)result.append(QVariantMap{{QStringLiteral("id"),layout.id},{QStringLiteral("name"),layout.name},{QStringLiteral("profileId"),layout.profileId},{QStringLiteral("profileName"),m_profiles->profileById(layout.profileId)?m_profiles->profileById(layout.profileId)->name:QStringLiteral("Unavailable profile")}});return result;}
bool WindowArrangementManager::containsLayout(const QString &id)const{return layoutIndex(id)>=0;}
QVariantMap WindowArrangementManager::layoutInfo(const QString &id)const{const int row=layoutIndex(id);if(row<0)return{};const auto &layout=m_layouts[row];return{{QStringLiteral("id"),layout.id},{QStringLiteral("name"),layout.name},{QStringLiteral("profileId"),layout.profileId},{QStringLiteral("count"),layout.rules.size()}};}

QJsonObject WindowArrangementManager::serializeLayout(const WindowLayout &layout){
    return WindowArrangementStore().serializeLayout(layout);
}
bool WindowArrangementManager::parseLayout(const QJsonObject &object,WindowLayout *layout){
    return WindowArrangementStore().parseLayout(object,layout);
}

void WindowArrangementManager::loadLayouts(){
    QStringList errors;
    m_store.load(&m_layouts,&m_monitorNicknames,&m_startupNotice,&errors);
    for (const auto &message : errors)
        setStatus(message,true);
}
bool WindowArrangementManager::saveLayouts()const{
    QString error;
    if (m_store.save(m_layouts,m_monitorNicknames,&error))
        return true;
    const_cast<WindowArrangementManager*>(this)->setStatus(error,true);
    return false;
}

QVector<WindowArrangementManager::Monitor> WindowArrangementManager::enumerateMonitors(){     return WindowArrangementNative::enumerateMonitors(); } QVector<ArrangementWindow> WindowArrangementManager::enumerateWindows(){     return WindowArrangementNative::enumerateWindows(); }
