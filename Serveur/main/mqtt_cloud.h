//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//         CONNEXION MQTT (CLOUD)       //
//                                      //
//////////////////////////////////////////
//
// L'ESP se connecte lui-même au broker (MQTT sur TLS), ce qui permet de
// le piloter depuis Internet sans ouvrir de port sur la box (Starlink = CGNAT).
//
// Topics (MQTT_BASE_TOPIC = "teloiray/maison" par défaut) :
//   <base>/status          JSON d'état (système + alarme + lampes), retenu
//   <base>/online          "online" / "offline", retenu (offline = testament)
//   <base>/light/<id>/set  commande pour une lampe : "on", "off" ou "toggle"
//   <base>/alarm/<in|rdc|etage|out>/set  armer ("on") / désarmer ("off") l'alarme
//                              (in = RDC + étage ensemble)
//   <base>/alarm/event     "alarm" à chaque déclenchement (non retenu)
//   <base>/history         JSON de l'historique de l'alarme (voir history.h), retenu

#pragma once

#include <Arduino.h>
#include "lights.h"
#include "alarm_link.h"

enum class RequestTarget : uint8_t
{
    Light, // index = numéro de lampe
    Alarm  // index = zone d'alarme (AlarmZone)
};

struct CloudRequest
{
    RequestTarget target;
    int index;
    LightCommand command;
};

// Démarre le client MQTT (sans effet si MQTT_HOST est vide).
void mqttBegin();

bool mqttIsEnabled();
bool mqttIsConnected();

// Vrai une seule fois après chaque (re)connexion au broker.
bool mqttTakeConnectedEvent();

// Prochaine commande reçue du broker ; false s'il n'y en a pas.
bool mqttTakeRequest(CloudRequest &request);

// Publie l'état (retenu) sur <base>/status.
void mqttPublishStatus(const String &json);

// Publie l'historique de l'alarme (retenu) sur <base>/history.
// Renvoie false s'il n'a pas pu être envoyé (pas connecté).
bool mqttPublishHistory(const String &json);

// Publie un déclenchement d'alarme sur <base>/alarm/event.
void mqttPublishAlarmEvent();
