#include "updater-core.h"
#include "json.hpp"
#include <Windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <vector>
#include <cstdio>
#include <algorithm>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace obslink { namespace upd {

static std::wstring W(const std::string& s)
{
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

bool VersionFromTag(const std::string& tag, int& major, int& minor)
{
    const char* p = tag.c_str();
    if (*p == 'v' || *p == 'V') p++;
    return std::sscanf(p, "%d.%d", &major, &minor) == 2;
}

bool VersionFromPlugin(const std::string& v, int& major, int& minor)
{
    int a = 0, b = 0, c = 0;
    if (std::sscanf(v.c_str(), "%d.%d.%d", &a, &b, &c) != 3) return false;
    major = a;
    minor = b * 10 + c;
    return true;
}

bool IsNewer(const std::string& tag, const std::string& pluginVersion)
{
    int tm, tn, pm, pn;
    if (!VersionFromTag(tag, tm, tn) || !VersionFromPlugin(pluginVersion, pm, pn)) return false;
    return tm > pm || (tm == pm && tn > pn);
}

namespace {
struct Handles {
    HINTERNET s = nullptr, c = nullptr, r = nullptr;
    ~Handles() { if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); if (s) WinHttpCloseHandle(s); }
};

// ouvre la requete GET et recoit les en-tetes ; code HTTP dans 'status'
bool OpenGet(Handles& h, const std::string& url, const wchar_t* accept, DWORD& status, std::string& err)
{
    std::wstring wu = W(url);
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[2048] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2047;
    if (!WinHttpCrackUrl(wu.c_str(), 0, 0, &uc)) { err = "adresse invalide"; return false; }
    h.s = WinHttpOpen(L"OBSLink-updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!h.s) { err = "WinHttpOpen"; return false; }
    WinHttpSetTimeouts(h.s, 10000, 10000, 20000, 30000);
    h.c = WinHttpConnect(h.s, host, uc.nPort, 0);
    if (!h.c) { err = "connexion impossible"; return false; }
    const bool tls = uc.nScheme == INTERNET_SCHEME_HTTPS;
    const wchar_t* acc[] = {accept, nullptr};
    h.r = WinHttpOpenRequest(h.c, L"GET", path, nullptr, WINHTTP_NO_REFERER, accept ? acc : WINHTTP_DEFAULT_ACCEPT_TYPES, tls ? WINHTTP_FLAG_SECURE : 0);
    if (!h.r) { err = "requete impossible"; return false; }
    if (!WinHttpSendRequest(h.r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(h.r, nullptr)) {
        err = "pas de reponse (erreur Windows " + std::to_string(GetLastError()) + ")";
        return false;
    }
    DWORD sz = sizeof(status);
    WinHttpQueryHeaders(h.r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
    return true;
}
} // namespace

bool FetchLatest(const std::string& apiUrl, Release& out, std::string& err)
{
    Handles h;
    DWORD status = 0;
    if (!OpenGet(h, apiUrl, L"application/vnd.github+json", status, err)) return false;
    if (status != 200) { err = "reponse HTTP " + std::to_string(status); return false; }
    std::string body;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(h.r, &avail) || avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD got = 0;
        if (!WinHttpReadData(h.r, &chunk[0], avail, &got) || got == 0) break;
        body.append(chunk, 0, got);
        if (body.size() > 4 * 1024 * 1024) { err = "reponse trop grande"; return false; }
    }
    auto j = nlohmann::json::parse(body, nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("tag_name") || !j["tag_name"].is_string()) { err = "reponse illisible"; return false; }
    out = Release();
    out.tag = j["tag_name"].get<std::string>();
    if (j.contains("body") && j["body"].is_string()) out.body = j["body"].get<std::string>();
    if (j.contains("assets") && j["assets"].is_array()) {
        for (auto& a : j["assets"]) {
            if (!a.is_object() || !a.contains("name") || !a["name"].is_string()) continue;
            std::string n = a["name"].get<std::string>();
            if (n != "Installer-OBSLink.exe") continue;
            out.assetName = n;
            if (a.contains("browser_download_url") && a["browser_download_url"].is_string()) out.assetUrl = a["browser_download_url"].get<std::string>();
            if (a.contains("size") && a["size"].is_number_unsigned()) out.size = a["size"].get<unsigned long long>();
            if (a.contains("digest") && a["digest"].is_string()) {
                std::string d = a["digest"].get<std::string>();
                if (d.rfind("sha256:", 0) == 0) out.sha256 = d.substr(7);
            }
        }
    }
    return true;
}

std::string Sha256File(const std::wstring& path)
{
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return std::string();
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 && BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        std::vector<unsigned char> buf(1 << 16);
        size_t n;
        while ((n = fread(buf.data(), 1, buf.size(), f)) > 0) BCryptHashData(hash, buf.data(), (ULONG)n, 0);
        unsigned char dig[32];
        if (BCryptFinishHash(hash, dig, 32, 0) == 0) {
            static const char* hx = "0123456789abcdef";
            for (int i = 0; i < 32; i++) { hex += hx[dig[i] >> 4]; hex += hx[dig[i] & 15]; }
        }
    }
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    fclose(f);
    return hex;
}

bool Download(const std::string& url, const std::wstring& path, unsigned long long expectSize, const std::string& sha256hex,
              const std::function<bool(unsigned long long, unsigned long long)>& progress, std::string& err)
{
    Handles h;
    DWORD status = 0;
    if (!OpenGet(h, url, nullptr, status, err)) return false;
    if (status != 200) { err = "reponse HTTP " + std::to_string(status); return false; }
    unsigned long long total = 0;
    {
        wchar_t len[32] = {};
        DWORD sz = sizeof(len);
        if (WinHttpQueryHeaders(h.r, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, len, &sz, WINHTTP_NO_HEADER_INDEX)) total = _wcstoui64(len, nullptr, 10);
    }
    if (!total) total = expectSize;
    std::wstring tmp = path + L".part";
    FILE* f = nullptr;
    if (_wfopen_s(&f, tmp.c_str(), L"wb") != 0 || !f) { err = "ecriture impossible dans le dossier de mise a jour"; return false; }
    unsigned long long done = 0;
    bool ok = true;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(h.r, &avail)) { err = "telechargement interrompu"; ok = false; break; }
        if (avail == 0) break;
        std::vector<char> chunk(avail);
        DWORD got = 0;
        if (!WinHttpReadData(h.r, chunk.data(), avail, &got)) { err = "telechargement interrompu"; ok = false; break; }
        if (got == 0) break;
        if (fwrite(chunk.data(), 1, got, f) != got) { err = "disque plein ?"; ok = false; break; }
        done += got;
        if (progress && !progress(done, total)) { err = "annule"; ok = false; break; }
    }
    fclose(f);
    if (ok && expectSize && done != expectSize) { err = "taille recue " + std::to_string(done) + " au lieu de " + std::to_string(expectSize); ok = false; }
    if (ok && done < 100000) { err = "fichier trop petit"; ok = false; }
    if (ok && !sha256hex.empty()) {
        std::string got = Sha256File(tmp);
        std::string want = sha256hex;
        std::transform(want.begin(), want.end(), want.begin(), [](unsigned char c) { return (char)tolower(c); });
        if (got != want) { err = "empreinte SHA-256 differente de celle annoncee par GitHub"; ok = false; }
    }
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    DeleteFileW(path.c_str());
    if (!MoveFileW(tmp.c_str(), path.c_str())) { err = "renommage impossible"; DeleteFileW(tmp.c_str()); return false; }
    return true;
}

}} // namespace
