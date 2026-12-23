# OBSLink 1.13

**Multi-output plugin for OBS Studio with per-source "Sound off" / Plugin OBS Studio de sortie multiple avec « Son désactivé » par source audio.**

© 2026 F5PBG — GPL v2 — derived from [obs-multi-rtmp](https://github.com/sorayuki/obs-multi-rtmp) (SoraYuki).
Tested on OBS Studio 33.0.x, Windows 10/11 x64. / Testé sous OBS Studio 33.0.x, Windows 10/11 x64.

[English](#english) · [Français](#français)

---

## English

### What it does
OBSLink adds a dock **"OBSLink - Sortie multiple"** to OBS Studio: you can stream to several platforms at the same time (Twitch, YouTube, kick, Facebook…), each target being started/stopped independently.

* **Per-source "Sound off" (the main feature).** In *Edit target → Audio*, one line per OBS audio source (desktop audio, mic, VLC, radio…) with a *Son désactivé* checkbox. Example: everything goes to Twitch, but the radio sources are muted on YouTube. It works live, through a private OBS audio track reserved while the target runs (original routing restored on stop; a journal repairs it after a crash).
* **No need to start the main stream.** A target using "Reuse OBS streaming encoder" (kick, Facebook…) works even if the main OBS stream is not running: OBSLink then creates one shared video + audio encoder from your OBS output settings (simple or advanced mode). If the main stream *is* running, its encoder is reused as before.
* **Live per-source mute.** Each target has a **♪** button: tick a source (e.g. VLC) to mute it for that output *while live*, without stopping or restarting the stream (needs the target's own AAC encoder).
* **Chat docks (new in 1.01).** Three docks, "OBSLink - Chat Twitch / kick / YouTube", show the platform chats inside OBS (OBS built-in browser). Channel names are filled in automatically from your OBS profile (Twitch name, YouTube channel; kick reuses the Twitch name and can be changed). YouTube follows your current live by itself (`@channel/live`). Sign in once inside a dock if you want to write in the chat. Dock menu **♪** (or right-click on the bar): sound on each new message (choose a Windows sound or any .wav/.mp3/.wma/.m4a file, volume 0-100 %, test button), dark mode, reload, **reset** (rebuilds the chat from scratch), "same size as the Twitch dock". Each new message shows its time (HH:MM). **YouTube (1.05): the dock shows its own copy of the chat, so nothing can disappear once received: a deleted message stays visible, in red, with its original text; the newest message is never hidden; automatic-moderation messages are shown too (read only). For an unlisted or members-only live, paste the video link in the dock field (the channel's /live page only finds public lives).** **1.08: the Twitch and kick docks stay scrolled to the bottom so the latest message is never cut off (scroll up to read, it resumes when you come back down); the settings button is now a gear icon.** A sound plays for every new message, even identical ones (kick: identical text at least 2 s apart). Sizes and settings are remembered (`%APPDATA%\obs-studio\plugin_config\OBSLink\chat.json`).
* **Chat scrolling speed (1.11).** In each chat dock (gear icon → *Sound and scrolling settings…*, or right-click → *Chat scrolling*): Normal, **slowed ÷2 to ÷6** (the chat moves N times slower than incoming messages) or **Stop** (the scrollbar stays put and you move it yourself with the wheel). Touching the chat always takes over for 4 seconds. Saved per dock.
* **Hover a nickname for 3 seconds (1.11).** A small window opens with only that person's messages still shown in the chat; scroll it with the mouse wheel; it closes by itself as soon as the mouse leaves it. On kick the nickname is guessed from the line text.
* **Automatic update (1.11).** Menu *Import/Export* of the OBSLink dock: tick *OBSLink automatic update* (on by default) or click *Check for an update now…*. OBSLink reads the latest GitHub release (public API, nothing about you is sent), offers the download in a non-blocking window, checks size and SHA-256, and installs it **only when you close OBS** (Windows then asks for administrator permission). Settings: `%APPDATA%\obs-studio\plugin_config\OBSLink\settings.json`.
* **Target status for other programs (1.13).** OBSLink now writes the live state of every target (`live`, `connecting`, `error`, `idle`) to `%APPDATA%\obs-studio\plugin_config\OBSLink\status.json` each time it changes, so a Stream Deck or any script can show what is really streaming. The start/stop hotkeys (`obs-multi-rtmp.start.<id>` / `obs-multi-rtmp.stop.<id>`) are unchanged.
* **Gear icon on the sound button (1.12).** The small button just before *Start* on each target (per-source mute menu) now shows a gear instead of a hard-to-read note symbol.
* Per-target encoder, resolution, FPS, bitrate, audio track, output scene.
* Import / export of all settings (confirmation before exporting stream keys), and a "show / copy all settings" window (keys masked).
* Interface in English and French (other languages fall back to English).

### Install
1. Download **`Installer-OBSLink.exe`** from the [latest release](../../releases/latest).
2. **Close OBS Studio**, run the installer, accept the UAC prompt.
3. It removes the old "Sortie multiple" (obs-multi-rtmp) plugin (backup in `C:\ProgramData\obs-studio\plugins-sauvegarde-OBSLink`) and installs OBSLink in `C:\ProgramData\obs-studio\plugins\OBSLink`.
4. Options: `/desinstaller` (uninstall), `/silencieux` (no window), `/diagnostic` (read-only check, changes nothing), `/maj` (used by the automatic update: waits for OBS to close, then installs).
5. **Repair (1.09):** running the installer again repairs a failed install. It finds OBS (registry, Steam, portable or a folder you choose), removes duplicate OBSLink copies, removes the leftover "obs-multi-rtmp [PLUGIN NOT FOUND]" entry from the plugin manager, test-loads `OBSLink.dll` and explains any failure (missing Visual C++ runtime, OBS too old, not 64-bit), and writes `OBSLink-rapport-installation.txt` on the Desktop. OBSLink is fully standalone: do **not** install obs-multi-rtmp (both use the same dock id and hotkeys, so they cannot run together). If the dock is missing, check the **Docks** menu in OBS.
6. **Older OBS (1.10):** fixes `OBSLink.dll` failing to load on OBS builds with an older Qt (error "procedure entry point ... QPainter::setBrush ... not found"). The gear icon is now drawn with calls available in every Qt 6 version.

The dock appears in OBS under *Docks* ("OBSLink - Sortie multiple"). Your existing obs-multi-rtmp configuration (`obs-multi-rtmp.json` in the profile) is read as is.

### Notes and limits
* **TikTok is not supported.** The TikTok stream key is bound to the live room created by TikTok LIVE Studio; OBS cannot hold a TikTok live alone (key conflict, then cut). An earlier prototype was removed in 1.00.
* "Sound off" checkboxes are greyed when the target reuses the main OBS audio encoder: pick the target's own AAC encoder to enable them (YouTube has its own by default).
* **YouTube error "Forbidden" when creating a broadcast (does not appear to come from OBSLink).** The window "YouTube broadcast setup" is OBS's own YouTube integration (your Google account in *Settings → Stream*); OBSLink makes no call to the YouTube API, does not use your Google account and does not write to OBS's stream settings. A few users saw this message right after installing OBSLink; no link has been found in the code, and the cause was not formally confirmed. Google answers "403 Forbidden" when: a custom thumbnail is selected but the channel is not phone-verified (click *Remove* next to the thumbnail and retry); live streaming is not enabled on the channel (studio.youtube.com → *Go live*, up to 24 h after activation); or OBS's Google permissions are incomplete (*Settings → Stream → Disconnect account*, then reconnect and tick every permission). To double-check, run `Installer-OBSLink.exe /desinstaller`: if the error remains, OBSLink is not involved. You can also stream to YouTube with a plain stream key in an OBSLink target, which needs none of this.
* Tested locally (RTMP test server + volume measurement) and on real platforms by the author; not every platform combination has been tested.

### Build
Requirements: Visual Studio 2022 Build Tools (C++), CMake ≥ 3.20, Qt 6 (MSVC 2022 x64, in `_deps\qt6`), OBS Studio sources 33.x (`libobs` and `frontend/api` in `_src\obs`), OBS installed in `C:\Program Files\obs-studio`.

```powershell
powershell -File build.ps1      # -> dist\OBSLink\bin\64bit\OBSLink.dll + data\locale
```
The installer (`installer\Installer.cs`, C# .NET Framework) embeds `payload.zip` (the `dist\OBSLink` folder):
```powershell
Compress-Archive dist\OBSLink\* dist\payload.zip
csc /target:winexe /out:dist\Installer-OBSLink.exe /win32icon:resources\OBSLink.ico /resource:dist\payload.zip,payload.zip /r:System.Windows.Forms.dll /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll installer\Installer.cs
```
Code map: `chat-docks.*` + `browser-panel.hpp` (chat docks, from obs-browser), `track-mixer.*` (per-source audio routing), `edit-widget.cpp` (target editor), `push-widget.cpp` (output + encoders, shared fallback encoders), `output-config.*` (JSON config), `obs-multi-rtmp.cpp` (dock, import/export), `data/locale/*.ini` (texts).

---

## Français

### Ce que fait le plugin
OBSLink ajoute à OBS Studio le dock **« OBSLink - Sortie multiple »** : diffusion simultanée vers plusieurs plateformes (Twitch, YouTube, kick, Facebook…), chaque cible se démarre et s'arrête indépendamment.

* **« Son désactivé » par source audio (fonction principale).** Dans *Modifier la cible → Audio*, une ligne par source audio d'OBS (audio du bureau, micro, VLC, radio…) avec une case *Son désactivé*. Exemple : tout part vers Twitch, mais les sources radio sont coupées vers YouTube. Fonctionne en direct, via une piste audio OBS privée réservée tant que la cible tourne (routage d'origine rétabli à l'arrêt ; un journal répare après un plantage).
* **Plus besoin de lancer le streaming principal.** Une cible qui « réutilise l'encodeur d'OBS » (kick, Facebook…) fonctionne même si le streaming principal n'est pas lancé : OBSLink crée alors un encodeur vidéo et audio partagé, d'après les réglages de sortie d'OBS (mode simple ou avancé). Si le streaming principal tourne, son encodeur est réutilisé comme avant.
* **Coupure du son par source en direct.** Chaque cible a un bouton **♪** : cochez une source (ex. VLC) pour la couper sur cette sortie *pendant le direct*, sans arrêter ni relancer le stream (il faut l'encodeur AAC propre à la cible).
* **Docks de chat (nouveau en 1.01).** Trois docks « OBSLink - Chat Twitch / kick / YouTube » affichent les chats dans OBS (navigateur intégré d'OBS). Les noms de chaîne sont remplis automatiquement d'après votre profil OBS (nom Twitch, chaîne YouTube ; kick reprend le nom Twitch, modifiable). YouTube suit tout seul votre direct en cours (`@chaîne/live`). Connectez-vous une fois dans un dock pour écrire dans le chat. Menu **♪** du dock (ou clic droit sur la barre) : son à chaque nouveau message (son Windows ou fichier .wav/.mp3/.wma/.m4a, volume 0-100 %, bouton Tester), mode sombre, recharger, **réinitialiser** (recrée le chat de zéro), « même taille que le dock Twitch ». Chaque nouveau message affiche son heure (HH:MM). **YouTube (1.05) : le dock affiche sa propre copie du chat, rien ne peut disparaître une fois reçu : un message supprimé reste visible, en rouge, avec son texte d'origine ; le dernier message n'est jamais masqué ; les messages de modération automatique sont affichés aussi (lecture seule). Pour un direct non répertorié ou réservé aux membres, collez le lien de la vidéo dans le champ du dock (la page /live de la chaîne ne trouve que les directs publics).** **1.08 : les docks Twitch et kick restent collés en bas, le dernier message n'est plus coupé (remontez pour lire, le défilement reprend quand vous redescendez) ; le bouton de réglages est maintenant une roue dentée.** Un son à chaque nouveau message, même identique (kick : texte identique à au moins 2 s d'écart). Tailles et réglages mémorisés (`%APPDATA%\obs-studio\plugin_config\OBSLink\chat.json`).
* **Vitesse de défilement du chat (1.11).** Dans chaque dock de chat (roue dentée → *Réglages du son et du défilement…*, ou clic droit → *Défilement du chat*) : Normal, **ralenti ÷2 à ÷6** (le chat avance N fois moins vite que les messages qui arrivent) ou **Arrêt** (l'ascenseur ne bouge plus, vous le faites avancer à la molette). Toucher au chat reprend la main pendant 4 secondes. Réglage mémorisé par dock.
* **Survol d'un pseudo pendant 3 secondes (1.11).** Une petite fenêtre s'ouvre avec les seuls messages de cette personne encore affichés dans le chat ; molette pour la parcourir ; elle se ferme toute seule dès que la souris en sort. Sur kick, le pseudo est deviné d'après le texte de la ligne.
* **Mise à jour automatique (1.11).** Menu *Import/Export* du dock OBSLink : cochez *Mise à jour automatique d'OBSLink* (activée par défaut) ou cliquez *Rechercher une mise à jour maintenant…*. OBSLink lit la dernière version publiée sur GitHub (API publique, rien sur vous n'est envoyé), propose le téléchargement dans une fenêtre qui ne bloque rien, vérifie taille et SHA-256, et l'installe **seulement quand vous fermez OBS** (Windows demande alors l'autorisation administrateur). Réglages : `%APPDATA%\obs-studio\plugin_config\OBSLink\settings.json`.
* **État des cibles pour d'autres programmes (1.13).** OBSLink écrit maintenant l'état réel de chaque cible (`live`, `connecting`, `error`, `idle`) dans `%APPDATA%\obs-studio\plugin_config\OBSLink\status.json` à chaque changement : un Stream Deck ou un script peut afficher ce qui diffuse vraiment. Les raccourcis démarrer/arrêter (`obs-multi-rtmp.start.<id>` / `obs-multi-rtmp.stop.<id>`) ne changent pas.
* **Roue dentée sur le bouton du son (1.12).** Le petit bouton juste avant *Démarrer* sur chaque cible (menu de coupure du son par source) affiche maintenant une roue dentée au lieu d'une note peu lisible.
* Encodeur, résolution, FPS, débit, piste audio et scène de sortie par cible.
* Import / export de tous les réglages (confirmation avant d'exporter les clés), fenêtre « Afficher / copier tous les paramètres » (clés masquées).
* Interface en français et en anglais (autres langues : anglais).

### Installation
1. Télécharger **`Installer-OBSLink.exe`** dans la [dernière version](../../releases/latest).
2. **Fermer OBS Studio**, lancer l'installateur, accepter la fenêtre d'autorisation Windows (UAC).
3. Il retire l'ancien plugin « Sortie multiple » (obs-multi-rtmp ; sauvegarde dans `C:\ProgramData\obs-studio\plugins-sauvegarde-OBSLink`) et installe OBSLink dans `C:\ProgramData\obs-studio\plugins\OBSLink`.
4. Options : `/desinstaller`, `/silencieux`, `/diagnostic` (analyse seule, ne modifie rien), `/maj` (utilisée par la mise à jour automatique : attend la fermeture d'OBS puis installe).
5. **Réparation (1.09) :** relancer l'installeur répare une installation ratée. Il trouve OBS (registre, Steam, portable ou dossier au choix), retire les copies en double d'OBSLink, supprime l'entrée orpheline « obs-multi-rtmp [PLUGIN INTROUVABLE] » du Gestionnaire de plugins, teste le chargement de `OBSLink.dll` et explique l'échec (Visual C++ manquant, OBS trop ancien, pas en 64 bits), puis écrit `OBSLink-rapport-installation.txt` sur le Bureau. OBSLink est totalement autonome : **n'installez pas** obs-multi-rtmp (même identifiant de dock et mêmes raccourcis, les deux ne peuvent pas fonctionner ensemble). Si le dock manque, regardez le menu **Docks** d'OBS.
6. **OBS ancien (1.10) :** corrige le plugin qui ne se chargeait pas sur un OBS à Qt plus ancien (erreur « point d'entrée de procédure ... QPainter::setBrush ... introuvable »). La roue dentée est dessinée avec des appels présents dans tous les Qt 6.

Le dock s'affiche dans le menu *Docks* d'OBS. Votre configuration obs-multi-rtmp existante (`obs-multi-rtmp.json` du profil) est lue telle quelle.

### Remarques et limites
* **TikTok n'est pas pris en charge.** La clé TikTok est liée au live créé par TikTok LIVE Studio ; OBS ne peut pas tenir seul un live TikTok (conflit de clé puis coupure). Un prototype a été retiré dans la 1.00.
* Les cases « Son désactivé » sont grisées si la cible réutilise l'encodeur audio principal d'OBS : choisir un encodeur AAC propre à la cible pour les activer (YouTube a déjà le sien).
* **L'erreur YouTube « Forbidden » à la création d'une diffusion (ne semble pas venir d'OBSLink).** La fenêtre « Configuration de la diffusion YouTube » est l'intégration YouTube d'OBS lui-même (votre compte Google dans *Paramètres → Flux*) ; OBSLink n'appelle pas l'API YouTube, n'utilise pas votre compte Google et n'écrit pas dans les réglages de flux d'OBS. Quelques utilisateurs ont vu ce message juste après l'installation d'OBSLink ; aucun lien n'a été trouvé dans le code et la cause n'a pas été confirmée formellement. Google répond « 403 Forbidden » quand : une miniature personnalisée est choisie alors que la chaîne n'est pas vérifiée par téléphone (cliquez sur *Supprimer* à côté de la miniature et recommencez) ; le direct n'est pas activé sur la chaîne (studio.youtube.com → *Passer en direct*, jusqu'à 24 h après l'activation) ; ou les autorisations Google d'OBS sont incomplètes (*Paramètres → Flux → Se déconnecter du compte*, puis reconnectez-vous en cochant toutes les autorisations). Pour vérifier, lancez `Installer-OBSLink.exe /desinstaller` : si l'erreur reste, OBSLink n'y est pour rien. Vous pouvez aussi diffuser vers YouTube avec une simple clé de stream dans une cible OBSLink, sans rien de tout cela.
* Testé en local (serveur RTMP de test + mesure du volume) et sur de vraies plateformes par l'auteur ; toutes les combinaisons n'ont pas été essayées.

### Compilation
Voir la section *Build* ci-dessus (`build.ps1`, installateur `installer\Installer.cs`).

---
73 de F5PBG
