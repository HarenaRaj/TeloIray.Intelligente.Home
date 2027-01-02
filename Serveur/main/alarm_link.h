//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//   LIAISON ALARME (ARDUINO UNO, RS485)//
//                                      //
//////////////////////////////////////////
//
// L'Arduino Uno du dossier Dashboard gère l'alarme (capteurs, sirènes,
// télécommande 433 MHz). L'ESP32 dialogue avec lui par RS485 (Serial1) :
//   Uno -> ESP32 : "STATE rdc=1 etage=1 out=0 alarm=0"
//                                              (à chaque changement + toutes les 30 s)
//                  "EVENT alarm rdc|etage"     (déclenchement, zone du fil coupé)
//                  "EVENT drop rdc|etage <ms> <min> <n>"
//                                              (chutes ignorées par le filtre)
//   ESP32 -> Uno : "SET in|rdc|etage|out 1|0", "GET"
//
// L'alarme intérieure a deux fils : RDC (A0) et étage (A1). "in" arme ou
// désarme les deux ensemble, "rdc" et "etage" chacun séparément.

#pragma once

#include <Arduino.h>
#include "lights.h"

enum class AlarmZone : uint8_t
{
    Inside,  // "in"    : intérieure complète (RDC + étage ensemble)
    Outside, // "out"   : alarme extérieure (sans capteur)
    Rdc,     // "rdc"   : intérieure, rez-de-chaussée seul
    Etage    // "etage" : intérieure, étage seul
};

struct AlarmState
{
    bool link;      // l'Uno a donné des nouvelles récemment
    bool rdc;       // intérieure RDC armée
    bool etage;     // intérieure étage armée
    bool outside;   // alarme extérieure armée
    bool triggered; // alarme en cours de déclenchement
};

// Nom lisible d'une zone, pour le moniteur série.
const char *alarmZoneName(AlarmZone zone);

// Identifiant d'une zone : "in", "out", "rdc", "etage".
const char *alarmZoneId(AlarmZone zone);

void alarmBegin();

// À appeler dans loop(). Renvoie true si l'état a changé.
// triggeredEvent passe à true quand l'Uno signale un déclenchement.
bool alarmLoop(bool &triggeredEvent);

AlarmState alarmState();

// "in" / "out" / "rdc" / "etage" -> index de zone (AlarmZone), -1 si inconnu.
int findAlarmZone(const char *id, size_t length);

// Applique une commande (on = armer, off = désarmer, toggle).
// Renvoie false si l'Uno est injoignable.
bool applyAlarmCommand(AlarmZone zone, LightCommand command);

// {"link":true,"in":true,"rdc":true,"etage":true,"out":false,"triggered":false}
// ("in" = RDC et étage tous les deux armés)
String alarmJson();
