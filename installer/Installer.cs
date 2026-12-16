// Installateur OBSLink : retire « Sortie multiple » (obs-multi-rtmp) s'il est présent, puis installe OBSLink.
// Le plugin est embarqué dans l'exécutable (ressource « payload.zip »). Aucune connexion Internet (la mise à jour automatique est faite par le plugin, pas par l'installeur).
// Options : /maj (mise à jour automatique lancée par OBSLink : attend la fermeture d'OBS)   /silencieux (sans fenêtre de confirmation)   /desinstaller (retire OBSLink)   /diagnostic (analyse seulement, ne modifie rien)
// Relancer l'installeur = RÉPARER une installation ratée (doublons, ancien plugin, entrée « introuvable », dépendances manquantes).
using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Text;
using System.Text.RegularExpressions;
using System.Runtime.InteropServices;
using Microsoft.Win32;
using System.Windows.Forms;

static class Installer
{
    const string Titre = "Installation d'OBSLink";
    static readonly string ProgramData = Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData);
    static readonly string ProgramFiles = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles);
    static readonly string AppData = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
    static StringBuilder log = new StringBuilder();
    static bool silencieux;

    [STAThread]
    static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        bool desinstaller = false, diag = false, maj = false;
        foreach (var a in args)
        {
            if (a.Equals("/silencieux", StringComparison.OrdinalIgnoreCase)) silencieux = true;
            if (a.Equals("/desinstaller", StringComparison.OrdinalIgnoreCase)) desinstaller = true;
            if (a.Equals("/diagnostic", StringComparison.OrdinalIgnoreCase)) diag = true;
            if (a.Equals("/maj", StringComparison.OrdinalIgnoreCase)) maj = true; // mise à jour lancée par le plugin : pas de question, attend la fermeture d'OBS
        }

        string obsDir = TrouveObs();
        if (obsDir == null)
        {
            Boite("OBS Studio (64 bits) n'a pas été trouvé automatiquement.\n\nSélectionnez le dossier d'OBS Studio (celui qui contient « bin\\64bit\\obs64.exe »).", MessageBoxIcon.Warning, true);
            if (!silencieux)
                using (var fb = new FolderBrowserDialog { Description = "Dossier d'OBS Studio (contient bin\\64bit\\obs64.exe)", ShowNewFolderButton = false })
                    if (fb.ShowDialog() == DialogResult.OK && File.Exists(Path.Combine(fb.SelectedPath, "bin", "64bit", "obs64.exe"))) obsDir = fb.SelectedPath;
            if (obsDir == null) { Boite("OBS Studio introuvable. Installez OBS Studio d'abord (https://obsproject.com).", MessageBoxIcon.Error); return 2; }
        }
        bool portable = File.Exists(Path.Combine(obsDir, "portable_mode.txt")) || File.Exists(Path.Combine(obsDir, "portable_mode"));
        string configObs = portable ? Path.Combine(obsDir, "config", "obs-studio") : Path.Combine(AppData, "obs-studio");
        log.AppendLine("OBS Studio : " + obsDir + (portable ? " (mode portable)" : ""));

        string question = diag ? "Analyser l'installation d'OBSLink (rien ne sera modifié) ?" : desinstaller
            ? "Retirer le plugin OBSLink d'OBS Studio ?"
            : "Ce programme va :\n\n • retirer le plugin « Sortie multiple » (obs-multi-rtmp) s'il est présent,\n • installer OBSLink (même fonctions, avec une coche « Son désactivé » par piste audio),\n • réparer une installation précédente ratée et vérifier que le plugin peut se charger.\n\nVos cibles (Twitch, YouTube...) sont conservées.\n\nContinuer ?";
        if (!silencieux && !maj && MessageBox.Show(question, Titre, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
            return 1;

        // mise à jour automatique : attendre (sans fenêtre) que OBS soit fermé, 30 min au plus
        if (maj) for (int i = 0; i < 1800 && Process.GetProcessesByName("obs64").Length > 0; i++) System.Threading.Thread.Sleep(1000);
        // OBS ouvert ? les DLL seraient verrouillées
        while (!diag && Process.GetProcessesByName("obs64").Length > 0)
        {
            if (silencieux) { Boite("OBS est ouvert : fermez-le puis relancez.", MessageBoxIcon.Warning); return 3; }
            var r = MessageBox.Show("OBS Studio est ouvert. Fermez-le, puis cliquez sur OK pour continuer.", Titre, MessageBoxButtons.OKCancel, MessageBoxIcon.Warning);
            if (r != DialogResult.OK) return 3;
        }

        Verifications(obsDir, configObs);
        if (diag) { string rap = Rapport(); Boite(log.ToString() + "\nRapport : " + rap, MessageBoxIcon.Information); return 0; }

        try
        {
            string sauvegarde = Path.Combine(ProgramData, "obs-studio", "plugins-sauvegarde-OBSLink", DateTime.Now.ToString("yyyy-MM-dd_HHmmss"));

            // 1) Retirer « Sortie multiple » (toutes les emplacements possibles), avec sauvegarde
            string[] anciens =
            {
                Path.Combine(ProgramData, "obs-studio", "plugins", "obs-multi-rtmp"),
                Path.Combine(AppData, "obs-studio", "plugins", "obs-multi-rtmp"),
            };
            foreach (var d in anciens)
            {
                if (!Directory.Exists(d)) continue;
                string dest = Path.Combine(sauvegarde, "obs-multi-rtmp-" + (d.StartsWith(ProgramData) ? "ProgramData" : "AppData"));
                CopieDossier(d, dest);
                Directory.Delete(d, true);
                log.AppendLine("Retiré : " + d);
            }
            // anciennes installations directes dans Program Files
            string pf64 = Path.Combine(obsDir, "obs-plugins", "64bit");
            foreach (var f in new[] { "obs-multi-rtmp.dll", "obs-multi-rtmp.pdb" })
            {
                string p = Path.Combine(pf64, f);
                if (!File.Exists(p)) continue;
                Directory.CreateDirectory(sauvegarde);
                File.Copy(p, Path.Combine(sauvegarde, f), true);
                File.Delete(p);
                log.AppendLine("Retiré : " + p);
            }
            string pfData = Path.Combine(obsDir, "data", "obs-plugins", "obs-multi-rtmp");
            if (Directory.Exists(pfData)) { CopieDossier(pfData, Path.Combine(sauvegarde, "obs-multi-rtmp-data")); Directory.Delete(pfData, true); log.AppendLine("Retiré : " + pfData); }

            // 2) Retirer toute copie d'OBSLink déjà présente (réinstallation, copie manuelle ratée, doublons)
            string cible = portable ? obsDir : Path.Combine(ProgramData, "obs-studio", "plugins", "OBSLink");
            string[] doublons =
            {
                Path.Combine(ProgramData, "obs-studio", "plugins", "OBSLink"),
                Path.Combine(AppData, "obs-studio", "plugins", "OBSLink"),
                Path.Combine(obsDir, "obs-plugins", "64bit", "OBSLink.dll"),
                Path.Combine(obsDir, "obs-plugins", "64bit", "OBSLink.pdb"),
                Path.Combine(obsDir, "data", "obs-plugins", "OBSLink"),
            };
            foreach (var d in doublons)
            {
                if (Directory.Exists(d)) { Directory.Delete(d, true); log.AppendLine("Ancienne copie retirée : " + d); }
                else if (File.Exists(d)) { File.Delete(d); log.AppendLine("Ancienne copie retirée : " + d); }
            }
            // entrée « obs-multi-rtmp [PLUGIN INTROUVABLE] » restée dans le Gestionnaire de plugins d'OBS
            NettoieGestionnaire(configObs);

            if (desinstaller)
            {
                Boite("OBSLink a été retiré.\n\n" + log, MessageBoxIcon.Information);
                return 0;
            }

            // 3) Installer OBSLink depuis la ressource embarquée
            string dll = portable ? Path.Combine(obsDir, "obs-plugins", "64bit", "OBSLink.dll") : Path.Combine(cible, "bin", "64bit", "OBSLink.dll");
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip"))
            using (var z = new ZipArchive(s, ZipArchiveMode.Read))
            {
                foreach (var e in z.Entries)
                {
                    if (e.FullName.EndsWith("/") || e.Length == 0 && e.Name == "") continue;
                    string rel = e.FullName.Replace('/', Path.DirectorySeparatorChar);
                    string dest;
                    if (!portable) dest = Path.Combine(cible, rel);
                    else if (rel.StartsWith("bin" + Path.DirectorySeparatorChar + "64bit")) dest = Path.Combine(obsDir, "obs-plugins", "64bit", Path.GetFileName(rel));
                    else dest = Path.Combine(obsDir, "data", "obs-plugins", "OBSLink", rel.Substring(rel.IndexOf(Path.DirectorySeparatorChar) + 1));
                    Directory.CreateDirectory(Path.GetDirectoryName(dest));
                    e.ExtractToFile(dest, true);
                }
            }
            log.AppendLine("OBSLink installé : " + dll);

            // 4) Vérification : le fichier est là, et Windows arrive à le charger avec les DLL d'OBS
            bool ok = File.Exists(dll) && new FileInfo(dll).Length > 100000;
            if (!ok) log.AppendLine("ERREUR : le fichier OBSLink.dll est absent ou incomplet après la copie.");
            string pb = TesteChargement(dll, Path.Combine(obsDir, "bin", "64bit"));
            if (pb != null) { ok = false; log.AppendLine("PROBLÈME : " + pb); }
            else log.AppendLine("Vérification : OBSLink.dll se charge correctement.");

            string rapport = Rapport();
            Boite((ok ? "OBSLink est installé.\n\n" : "OBSLink est copié MAIS un problème subsiste.\n\n") + log
                + (ok ? "\nOuvrez OBS : le dock « OBSLink - Sortie multiple » reprend vos cibles.\nSi le dock n'apparaît pas : menu Docks > OBSLink.\n(L'entrée « obs-multi-rtmp » du Gestionnaire de plugins disparaît toute seule.)"
                      : "\nEnvoyez le fichier de rapport à l'auteur :\n" + rapport),
                ok ? MessageBoxIcon.Information : MessageBoxIcon.Warning);
            return ok ? 0 : 6;
        }
        catch (UnauthorizedAccessException ex)
        {
            Boite("Accès refusé : " + ex.Message + "\n\nRelancez ce programme en « Exécuter en tant qu'administrateur ».", MessageBoxIcon.Error);
            return 4;
        }
        catch (Exception ex)
        {
            Boite("Erreur : " + ex.Message, MessageBoxIcon.Error);
            return 5;
        }
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool SetDllDirectory(string p);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr LoadLibraryEx(string f, IntPtr h, uint fl);
    [DllImport("kernel32.dll")] static extern bool FreeLibrary(IntPtr h);

    // Dossier d'OBS : registre, emplacements usuels (Program Files, Steam)
    static string TrouveObs()
    {
        var c = new System.Collections.Generic.List<string>();
        foreach (var v in new[] { RegistryView.Registry64, RegistryView.Registry32 })
            try { using (var k = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, v).OpenSubKey(@"SOFTWARE\OBS Studio")) { var p = k == null ? null : k.GetValue("") as string; if (p != null) c.Add(p); } } catch { }
        c.Add(Path.Combine(ProgramFiles, "obs-studio"));
        c.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), "obs-studio"));
        c.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), "Steam", "steamapps", "common", "OBS Studio"));
        c.Add(Path.Combine(ProgramFiles, "Steam", "steamapps", "common", "OBS Studio"));
        foreach (var p in c) if (File.Exists(Path.Combine(p, "bin", "64bit", "obs64.exe"))) return p;
        return null;
    }

    // Charge OBSLink.dll comme le ferait OBS : révèle dépendance manquante, mauvaise version de Qt/OBS...
    static string TesteChargement(string dll, string obsBin)
    {
        if (IntPtr.Size != 8) return null;
        SetDllDirectory(obsBin);
        IntPtr h = LoadLibraryEx(dll, IntPtr.Zero, 8 /* LOAD_WITH_ALTERED_SEARCH_PATH */);
        int err = Marshal.GetLastWin32Error();
        SetDllDirectory(null);
        if (h != IntPtr.Zero) { FreeLibrary(h); return null; }
        switch (err)
        {
            case 126: return "Windows ne trouve pas une DLL dont OBSLink dépend (erreur 126). Installez « Microsoft Visual C++ Redistributable 2015-2022 x64 » (https://aka.ms/vs/17/release/vc_redist.x64.exe) puis relancez cet installeur.";
            case 127: return "Cette version d'OBS Studio est incompatible avec OBSLink (erreur 127 : fonction introuvable). Mettez OBS Studio à jour (33.0 ou plus récent) puis relancez cet installeur.";
            case 193: return "Le fichier n'est pas un programme 64 bits valide (erreur 193) : OBS Studio 64 bits est requis.";
            case 5: return "Accès refusé au fichier (erreur 5) : antivirus ? Autorisez OBSLink.dll puis relancez cet installeur.";
            default: return "Windows n'arrive pas à charger OBSLink.dll (erreur " + err + ").";
        }
    }

    // Constats avant/après : versions, Visual C++, journal d'OBS
    static void Verifications(string obsDir, string configObs)
    {
        try
        {
            string bin = Path.Combine(obsDir, "bin", "64bit");
            var v = FileVersionInfo.GetVersionInfo(Path.Combine(bin, "obs64.exe"));
            log.AppendLine("Version d'OBS : " + v.FileVersion);
            string qt = Path.Combine(bin, "Qt6Core.dll");
            if (File.Exists(qt)) log.AppendLine("Qt d'OBS : " + FileVersionInfo.GetVersionInfo(qt).FileVersion);
            else log.AppendLine("ATTENTION : Qt6Core.dll absent d'OBS (version d'OBS trop ancienne : Qt 5 ?). OBSLink demande OBS 33 ou plus récent.");
            if (v.FileMajorPart < 31) log.AppendLine("ATTENTION : OBS " + v.FileVersion + " est ancien ; OBSLink a été testé avec OBS 33.");
            string sys = Environment.GetFolderPath(Environment.SpecialFolder.System);
            foreach (var f in new[] { "vcruntime140_1.dll", "msvcp140.dll" })
                if (!File.Exists(Path.Combine(sys, f)) && !File.Exists(Path.Combine(bin, f)))
                    log.AppendLine("ATTENTION : " + f + " manque (Microsoft Visual C++ Redistributable 2015-2022 x64 : https://aka.ms/vs/17/release/vc_redist.x64.exe).");
            // dernier journal d'OBS
            string logs = Path.Combine(configObs, "logs");
            if (Directory.Exists(logs))
            {
                var fichiers = new DirectoryInfo(logs).GetFiles("*.txt");
                Array.Sort(fichiers, (a, b) => b.LastWriteTime.CompareTo(a.LastWriteTime));
                if (fichiers.Length > 0)
                {
                    int n = 0; bool vu = false;
                    foreach (var l in File.ReadAllLines(fichiers[0].FullName))
                        if (l.IndexOf("OBSLink", StringComparison.OrdinalIgnoreCase) >= 0 || (l.IndexOf("obs-multi-rtmp", StringComparison.OrdinalIgnoreCase) >= 0 && l.IndexOf("fail", StringComparison.OrdinalIgnoreCase) >= 0))
                        { if (l.Contains("[OBSLink] version")) vu = true; if (n++ < 6) log.AppendLine("Journal OBS : " + l.Trim()); }
                    log.AppendLine(vu ? "Dernier lancement d'OBS : OBSLink était chargé." : "Dernier lancement d'OBS : OBSLink n'a PAS été chargé (" + fichiers[0].Name + ").");
                }
            }
        }
        catch (Exception ex) { log.AppendLine("Vérifications impossibles : " + ex.Message); }
    }

    // Supprime « obs-multi-rtmp » (plugin retiré) de plugin_manager\modules.json : plus de « PLUGIN INTROUVABLE »
    static void NettoieGestionnaire(string configObs)
    {
        try
        {
            string f = Path.Combine(configObs, "plugin_manager", "modules.json");
            if (!File.Exists(f)) return;
            string t = File.ReadAllText(f, Encoding.UTF8);
            const string obj = @"\{[^{}]*""module_name""\s*:\s*""obs-multi-rtmp""[^{}]*\}";
            string n = Regex.Replace(t, @",\s*" + obj, "");
            if (n == t) n = Regex.Replace(t, obj + @"\s*,?", "");
            if (n == t) return;
            File.Copy(f, f + ".avant-OBSLink", true);
            File.WriteAllText(f, n, new UTF8Encoding(false));
            log.AppendLine("Gestionnaire de plugins : entrée « obs-multi-rtmp » (introuvable) retirée.");
        }
        catch (Exception ex) { log.AppendLine("Gestionnaire de plugins non nettoyé : " + ex.Message); }
    }

    static string Rapport()
    {
        try
        {
            string f = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "OBSLink-rapport-installation.txt");
            File.WriteAllText(f, "OBSLink - rapport d'installation " + DateTime.Now + "\r\n\r\n" + log.ToString(), Encoding.UTF8);
            return f;
        }
        catch { return "(rapport non enregistré)"; }
    }

    static void Boite(string texte, MessageBoxIcon icone, bool mute = false)
    {
        if (mute && !silencieux) return;
        if (silencieux) { Console.WriteLine(texte); return; }
        MessageBox.Show(texte, Titre, MessageBoxButtons.OK, icone);
    }

    static void CopieDossier(string src, string dst)
    {
        Directory.CreateDirectory(dst);
        foreach (var f in Directory.GetFiles(src)) File.Copy(f, Path.Combine(dst, Path.GetFileName(f)), true);
        foreach (var d in Directory.GetDirectories(src)) CopieDossier(d, Path.Combine(dst, Path.GetFileName(d)));
    }
}
