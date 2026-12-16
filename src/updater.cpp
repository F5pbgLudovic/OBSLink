#include "pch.h"
#include "updater.h"
#include "updater-core.h"
#include "plugin-support.h"
#include "json.hpp"
#include <QProgressDialog>
#include <QPointer>
#include <QFile>
#include <util/platform.h>
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <atomic>
#include <fstream>
#include <thread>
#include <memory>
#include <Windows.h>

namespace obslink {

static const char* kApiUrl = "https://api.github.com/repos/F5pbgLudovic/OBSLink/releases/latest";
static std::atomic<bool> g_busy{false};

// ---- reglages (plugin_config/OBSLink/settings.json) ----
static std::string SettingsFile()
{
    char dir[512];
    if (os_get_config_path(dir, sizeof(dir), "obs-studio/plugin_config/OBSLink") <= 0) return std::string();
    os_mkdirs(dir);
    return std::string(dir) + "/settings.json";
}

static nlohmann::json ReadSettings()
{
    try {
        std::string f = SettingsFile();
        if (f.empty()) return nlohmann::json::object();
        std::ifstream in(f);
        if (!in) return nlohmann::json::object();
        auto j = nlohmann::json::parse(in, nullptr, false);
        return j.is_object() ? j : nlohmann::json::object();
    } catch (...) { return nlohmann::json::object(); }
}

static void WriteSettings(const nlohmann::json& j)
{
    try {
        std::string f = SettingsFile();
        if (f.empty()) return;
        std::ofstream out(f, std::ios::trunc);
        out << j.dump(2);
    } catch (...) {}
}

static bool AutoEnabled() { return ReadSettings().value("auto_update", true); }

static std::wstring UpdateDir()
{
    QString d = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/OBSLink-update";
    QDir().mkpath(d);
    return QDir::toNativeSeparators(d).toStdWString();
}

static QWidget* MainWin() { return static_cast<QWidget*>(obs_frontend_get_main_window()); }

template <class F> static void OnUi(F&& f) { QMetaObject::invokeMethod(MainWin(), std::forward<F>(f), Qt::QueuedConnection); }

// ---- telechargement ----
static void StartDownload(const upd::Release& rel)
{
    if (g_busy.exchange(true)) return;
    auto dlg = new QProgressDialog(QString::fromUtf8(obs_module_text("Update.Downloading")).arg(QString::fromStdString(rel.tag)), QString::fromUtf8(obs_module_text("Update.Cancel")), 0, 100, MainWin());
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::NonModal);
    dlg->setMinimumDuration(0);
    dlg->setAutoClose(false);
    dlg->setAutoReset(false);
    dlg->show();
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    QObject::connect(dlg, &QProgressDialog::canceled, [cancel]() { *cancel = true; });
    QPointer<QProgressDialog> pd(dlg);
    std::thread([rel, pd, cancel]() {
        std::wstring dest = UpdateDir() + L"\\Installer-OBSLink-" + std::wstring(rel.tag.begin(), rel.tag.end()) + L".exe";
        std::string err;
        int lastPct = -1;
        bool ok = upd::Download(rel.assetUrl, dest, rel.size, rel.sha256,
            [&](unsigned long long done, unsigned long long total) {
                int pct = total ? (int)(done * 100 / total) : 0;
                if (pct != lastPct) { lastPct = pct; OnUi([pd, pct]() { if (pd) pd->setValue(pct); }); }
                return !*cancel;
            }, err);
        OnUi([ok, err, dest, rel, pd]() {
            if (pd) pd->close();
            g_busy = false;
            if (!ok) {
                blog(LOG_WARNING, TAG "mise a jour : telechargement echoue : %s", err.c_str());
                if (err != "annule")
                    QMessageBox::warning(MainWin(), "OBSLink", QString::fromUtf8(obs_module_text("Update.DownloadFailed")).arg(QString::fromStdString(err)));
                return;
            }
            auto j = ReadSettings();
            j["pending_file"] = QString::fromStdWString(dest).toStdString();
            j["pending_tag"] = rel.tag;
            WriteSettings(j);
            blog(LOG_INFO, TAG "mise a jour %s telechargee et verifiee : %s", rel.tag.c_str(), QString::fromStdWString(dest).toStdString().c_str());
            QMessageBox::information(MainWin(), "OBSLink", QString::fromUtf8(obs_module_text("Update.Ready")).arg(QString::fromStdString(rel.tag)));
        });
    }).detach();
}

// ---- proposition ----
static void Propose(const upd::Release& rel)
{
    auto box = new QMessageBox(QMessageBox::Question, "OBSLink",
        QString::fromUtf8(obs_module_text("Update.Available")).arg(QString::fromStdString(rel.tag), QString::fromUtf8(PLUGIN_VERSION)), QMessageBox::NoButton, MainWin());
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::NonModal);
    auto bInstall = box->addButton(QString::fromUtf8(obs_module_text("Update.Install")), QMessageBox::AcceptRole);
    auto bLater = box->addButton(QString::fromUtf8(obs_module_text("Update.Later")), QMessageBox::RejectRole);
    auto bSkip = box->addButton(QString::fromUtf8(obs_module_text("Update.Skip")), QMessageBox::DestructiveRole);
    box->setDefaultButton(bLater);
    box->setEscapeButton(bLater);
    if (!rel.body.empty()) box->setDetailedText(QString::fromUtf8(rel.body.c_str()));
    QObject::connect(box, &QDialog::finished, box, [box, bInstall, bSkip, rel](int) {
        auto c = box->clickedButton();
        if (c == bInstall) StartDownload(rel);
        else if (c == bSkip) { auto j = ReadSettings(); j["skip_tag"] = rel.tag; WriteSettings(j); }
    });
    box->show();
}

// ---- verification ----
static void CheckNow(bool manual)
{
    if (g_busy.exchange(true)) {
        if (manual) QMessageBox::information(MainWin(), "OBSLink", QString::fromUtf8(obs_module_text("Update.Busy")));
        return;
    }
    std::thread([manual]() {
        upd::Release rel;
        std::string err;
        bool ok = upd::FetchLatest(kApiUrl, rel, err);
        OnUi([manual, ok, err, rel]() {
            g_busy = false;
            auto j = ReadSettings();
            if (ok) { j["last_check"] = (long long)QDateTime::currentSecsSinceEpoch(); WriteSettings(j); }
            if (!ok) {
                blog(LOG_INFO, TAG "mise a jour : verification impossible (%s)", err.c_str());
                if (manual) QMessageBox::warning(MainWin(), "OBSLink", QString::fromUtf8(obs_module_text("Update.CheckFailed")).arg(QString::fromStdString(err)));
                return;
            }
            if (!upd::IsNewer(rel.tag, PLUGIN_VERSION)) {
                blog(LOG_INFO, TAG "mise a jour : a jour (derniere version publiee %s, installee %s)", rel.tag.c_str(), PLUGIN_VERSION);
                if (manual) QMessageBox::information(MainWin(), "OBSLink", QString::fromUtf8(obs_module_text("Update.UpToDate")).arg(QString::fromUtf8(PLUGIN_VERSION), QString::fromStdString(rel.tag)));
                return;
            }
            blog(LOG_INFO, TAG "mise a jour : %s disponible (installee %s)", rel.tag.c_str(), PLUGIN_VERSION);
            if (rel.assetUrl.empty()) {
                if (manual) QMessageBox::warning(MainWin(), "OBSLink", QString::fromUtf8(obs_module_text("Update.NoAsset")).arg(QString::fromStdString(rel.tag)));
                return;
            }
            if (!manual && j.value("skip_tag", std::string()) == rel.tag) return;
            // deja telechargee ?
            std::string pend = j.value("pending_tag", std::string());
            if (pend == rel.tag && QFile::exists(QString::fromStdString(j.value("pending_file", std::string())))) {
                if (manual) QMessageBox::information(MainWin(), "OBSLink", QString::fromUtf8(obs_module_text("Update.Ready")).arg(QString::fromStdString(rel.tag)));
                return;
            }
            Propose(rel);
        });
    }).detach();
}

void UpdaterAddMenu(QMenu* menu)
{
    menu->addSeparator();
    auto act = menu->addAction(QString::fromUtf8(obs_module_text("Update.Auto")));
    act->setCheckable(true);
    act->setChecked(AutoEnabled());
    QObject::connect(act, &QAction::toggled, [](bool on) { auto j = ReadSettings(); j["auto_update"] = on; WriteSettings(j); });
    menu->addAction(QString::fromUtf8(obs_module_text("Update.CheckNow")), []() { CheckNow(true); });
}

void OnUpdaterLoaded()
{
    // menage : une mise a jour deja installee n'est plus en attente
    auto j = ReadSettings();
    std::string pend = j.value("pending_tag", std::string());
    if (!pend.empty() && !upd::IsNewer(pend, PLUGIN_VERSION)) {
        QFile::remove(QString::fromStdString(j.value("pending_file", std::string())));
        j.erase("pending_tag");
        j.erase("pending_file");
        WriteSettings(j);
    }
    if (!AutoEnabled()) return;
    long long last = j.value("last_check", 0LL);
    if (QDateTime::currentSecsSinceEpoch() - last < 12 * 3600) return;
    QTimer::singleShot(30000, MainWin(), []() { if (AutoEnabled()) CheckNow(false); });
}

void OnUpdaterExit()
{
    auto j = ReadSettings();
    std::string tag = j.value("pending_tag", std::string());
    std::string file = j.value("pending_file", std::string());
    if (tag.empty() || file.empty() || !upd::IsNewer(tag, PLUGIN_VERSION) || !QFile::exists(QString::fromStdString(file))) return;
    // processus intermediaire detache : il demande l'autorisation administrateur (UAC) et lance l'installeur,
    // qui attend lui-meme la fin complete d'OBS avant de remplacer le plugin
    std::wstring wf = QString::fromStdString(file).toStdWString();
    std::wstring esc;
    for (wchar_t c : wf) { if (c == L'\'') esc += L"''"; else esc += c; }
    std::wstring cmd = L"powershell.exe -NoProfile -WindowStyle Hidden -Command \"Start-Process -FilePath '" + esc + L"' -ArgumentList '/maj' -Verb RunAs\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS | CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        blog(LOG_INFO, TAG "mise a jour %s : installeur lance (il s'installe quand OBS est ferme)", tag.c_str());
    } else {
        blog(LOG_WARNING, TAG "mise a jour : lancement de l'installeur impossible (erreur %lu)", GetLastError());
    }
}

} // namespace obslink
