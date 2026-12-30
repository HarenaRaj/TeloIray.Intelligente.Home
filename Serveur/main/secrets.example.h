// Copier ce fichier en secrets.h puis remplir les identifiants.
// secrets.h est ignoré par git.

#pragma once

/* WiFi de la box */
#define WIFI_SSID "NomDeMaBox"
#define WIFI_PASSWORD "MotDePasseWifi"

/* Broker MQTT (accès depuis Internet) - laisser MQTT_HOST vide pour désactiver */
#define MQTT_HOST "xxxxxxxx.ala.eu-central-1.emqxsl.com"
#define MQTT_USER "esp32-maison"
#define MQTT_PASSWORD "MotDePasseMqttEsp"
