//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//      HISTORIQUE DE L'ALARME          //
//                                      //
//////////////////////////////////////////
//
// Garde les derniers événements signalés par l'Uno, avec leur date et heure :
//   - déclenchements de l'alarme (zone RDC ou étage) ;
//   - chutes de valeur ignorées par le filtre anti-parasites
//     (zone, durée en ms, valeur minimale lue, nombre de chutes regroupées).
//
// L'heure vient d'Internet (NTP) : sans Internet, l'événement est enregistré
// avec une heure inconnue (0). L'historique est sauvegardé en mémoire flash
// (NVS) : il survit aux redémarrages et aux coupures de courant.
// Les deux listes sont séparées : une rafale de parasites ne peut pas effacer
// les déclenchements.

#pragma once

#include <Arduino.h>

#define HISTORY_MAX_ALARMS 30 // déclenchements conservés
#define HISTORY_MAX_DROPS 30  // chutes ignorées conservées

void historyBegin();
void historyLoop(); // sauvegarde différée des chutes

// zone : index AlarmZone (Rdc, Etage...), -1 si inconnue
void historyAddAlarm(int zone);
void historyAddDrop(int zone, uint16_t durationMs, uint16_t minValue, uint16_t count);

// Change à chaque nouvel événement (la page locale recharge l'historique).
uint32_t historyVersion();

// Vrai une fois après chaque nouvel événement (publication MQTT).
bool historyTakeChanged();

// Du plus récent au plus ancien (t = secondes depuis 1970, UTC ; 0 = inconnue) :
// {"alarms":[[t,"rdc"],...],"drops":[[t,"etage",ms,min,n],...]}
String historyJson();
