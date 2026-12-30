//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//   LIAISON ALARME (ARDUINO UNO, RS485)//
//                                      //
//////////////////////////////////////////
//
// L'Arduino Uno du dossier Dashboard gère l'alarme (capteurs, sirènes,
// télécommande 433 MHz). L'ESP32 dialogue avec lui par RS485 (Serial1) :
//   Uno -> ESP32 : "STATE in=1 out=0 alarm=0"  (à chaque changement + toutes les 30 s)
//                  "EVENT alarm"               (déclenchement)
//   ESP32 -> Uno : "SET in 1|0", "SET out 1|0", "GET"

#pragma once

#include <Arduino.h>
#include "lights.h"

enum class AlarmZone : uint8_t
{
    Inside,  // "in"  : alarme intérieure (capteur à fil)
    Outside  // "out" : alarme extérieure
};

struct AlarmState
{
    bool link;      // l'Uno a donné des nouvelles récemment
    bool inside;    // alarme intérieure armée
    bool outside;   // alarme extérieure armée
    bool triggered; // alarme en cours de déclenchement
};

void alarmBegin();

// À appeler dans loop(). Renvoie true si l'état a changé.
// triggeredEvent passe à true quand l'Uno signale un déclenchement.
bool alarmLoop(bool &triggeredEvent);

AlarmState alarmState();

// "in" / "out" -> index de zone (0 / 1), -1 si inconnu.
int findAlarmZone(const char *id, size_t length);

// Applique une commande (on = armer, off = désarmer, toggle).
// Renvoie false si l'Uno est injoignable.
bool applyAlarmCommand(AlarmZone zone, LightCommand command);

// {"link":true,"in":true,"out":false,"triggered":false}
String alarmJson();
