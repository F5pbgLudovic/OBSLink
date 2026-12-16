#pragma once
// OBSLink : coeur de la mise a jour automatique (sans Qt ni OBS : testable seul).
// Interroge l'API publique de GitHub (releases/latest), telecharge l'installeur et verifie sa taille et son empreinte SHA-256.
// Aucune donnee de l'utilisateur n'est envoyee (simple requete HTTPS GET, agent « OBSLink-updater »).
#include <string>
#include <functional>

namespace obslink { namespace upd {

struct Release {
    std::string tag;       // ex. « v1.11 »
    std::string body;      // notes de version
    std::string assetUrl;  // adresse de l'installeur
    std::string assetName;
    std::string sha256;    // empreinte annoncee par GitHub (peut etre vide)
    unsigned long long size = 0;
};

// « v1.11 » -> (1, 11) ; version du plugin « 1.1.1 » -> (1, 11) (1.0.9 = 1.09, 1.1.0 = 1.10)
bool VersionFromTag(const std::string& tag, int& major, int& minor);
bool VersionFromPlugin(const std::string& v, int& major, int& minor);
bool IsNewer(const std::string& tag, const std::string& pluginVersion);

bool FetchLatest(const std::string& apiUrl, Release& out, std::string& err);

// telecharge vers 'path' ; progress(fait, total) renvoie false pour annuler
bool Download(const std::string& url, const std::wstring& path, unsigned long long expectSize, const std::string& sha256hex,
              const std::function<bool(unsigned long long, unsigned long long)>& progress, std::string& err);

std::string Sha256File(const std::wstring& path);

}} // namespace
