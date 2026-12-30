//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//            CONFIGURATION             //
//                                      //
//////////////////////////////////////////

#pragma once

/**
 * @brief
 *
 *  IDENTIFIANTS WIFI
 *
 *  Copier secrets.example.h en secrets.h et y mettre le SSID / mot de passe
 *  de la box et les identifiants MQTT. secrets.h n'est pas versionné (.gitignore).
 *  Sans WiFi configuré, l'ESP démarre directement en point d'accès.
 *  Sans MQTT_HOST, l'accès depuis Internet est désactivé.
 */
#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

/**
 * @brief
 *
 *  BROKER MQTT (ACCÈS DEPUIS INTERNET)
 *
 *  MQTT_HOST / MQTT_USER / MQTT_PASSWORD : dans secrets.h
 *  (ex. déploiement EMQX Cloud Serverless : xxxxxxxx.ala.eu-central-1.emqxsl.com).
 */
#ifndef MQTT_HOST
#define MQTT_HOST ""
#endif
#ifndef MQTT_USER
#define MQTT_USER ""
#endif
#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ""
#endif
#ifndef MQTT_PORT
#define MQTT_PORT 8883
#endif
#define MQTT_BASE_TOPIC "teloiray/maison"
#define MQTT_STATUS_INTERVAL_MS 60000

/**
 * @brief
 *
 *  POINT D'ACCÈS DE SECOURS
 *
 *  Utilisé si le WiFi n'est pas configuré ou si la connexion échoue.
 *  Le mot de passe doit faire au moins 8 caractères.
 */
#define AP_SSID "TeloIray-Setup"
#define AP_PASSWORD "teloiray123"

/**
 * @brief
 *
 *  RÉSEAU
 *
 *  HOSTNAME : la page est accessible via http://teloiray.local
 */
#define HOSTNAME "teloiray"
#define HTTP_PORT 80
#define WIFI_CONNECT_TIMEOUT_MS 15000

/**
 * @brief
 *
 *  LAMPES (RELAIS)
 *
 *  La liste des pièces et des GPIO est dans maison.h.
 *
 *  RELAY_ACTIVE_LOW : true pour les modules relais courants (relais collé
 *  quand l'entrée est à 0 V). Mettre false pour tester avec de simples LED.
 *
 *  SENSE_ACTIVE_LOW / SENSE_HOLD_MS : capteurs de présence 220 V optionnels
 *  (modules optocoupleur, sortie à 0 V quand la lampe est sous tension).
 *
 *  La LED RGB intégrée indique l'état de la connexion :
 *  vert = cloud OK, bleu = WiFi sans cloud, rouge = point d'accès de secours.
 */
#define RELAY_ACTIVE_LOW true
#define SENSE_ACTIVE_LOW true
#define SENSE_HOLD_MS 100

/**
 * @brief
 *
 *  ALARME (ARDUINO UNO DU DOSSIER Dashboard, VIA RS485)
 *
 *  ALARM_RX_PIN <- sortie RO (MAX485) / TXD (module automatique)
 *  ALARM_TX_PIN -> entrée DI (MAX485) / RXD (module automatique)
 *  ALARM_DE_PIN -> DE et RE reliés ensemble (MAX485 uniquement), piloté
 *                  automatiquement par l'UART en mode RS485 half-duplex.
 *                  Module à direction automatique : ne rien y brancher.
 *  /!\ MAX485 alimenté en 5 V : pont diviseur (1 kΩ / 2 kΩ) obligatoire
 *       entre RO et ALARM_RX_PIN. Ou utiliser un MAX3485 alimenté en 3,3 V.
 *
 *  Sans nouvelles de l'Uno pendant ALARM_LINK_TIMEOUT_MS, la liaison est
 *  considérée comme perdue. Une commande non confirmée par l'Uno au bout de
 *  ALARM_RETRY_MS est renvoyée (collision possible en half-duplex).
 */
#define ALARM_RX_PIN 12
#define ALARM_TX_PIN 13
#define ALARM_DE_PIN 14
#define ALARM_BAUD 9600
#define ALARM_LINK_TIMEOUT_MS 75000 // l'Uno envoie son état toutes les 30 s
#define ALARM_RETRY_MS 1500
#define ALARM_POLL_MS 10000 // redemande l'état à l'Uno tant qu'il ne répond pas

// DIAGNOSTIC : affiche dans le moniteur série chaque message échangé avec
// l'Uno (caractères parasites compris). Mettre false une fois la liaison validée.
#define ALARM_DEBUG false
#define ALARM_MAX_RETRIES 2
