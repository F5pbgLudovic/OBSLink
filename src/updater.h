#pragma once
#include <QMenu>

namespace obslink {
// ajoute au menu les entrees « Mise a jour automatique » (coche) et « Rechercher une mise a jour maintenant... »
void UpdaterAddMenu(QMenu* menu);
// OBS a fini de charger : verification automatique (une fois par 12 h), sans bloquer
void OnUpdaterLoaded();
// OBS se ferme : si une mise a jour est telechargee, l'installeur est lance (il attend la fin d'OBS)
void OnUpdaterExit();
}
