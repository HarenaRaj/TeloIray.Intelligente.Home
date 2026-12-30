//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//        CONFIGURATION DE LA MAISON    //
//                                      //
//////////////////////////////////////////
//
// Une ligne = une lampe (un relais). Pour ajouter / renommer une lampe,
// il suffit de modifier ce tableau : l'interface Web suit automatiquement.
//
//   id        : identifiant technique (topic MQTT), minuscules, sans espace,
//               15 caractères max (clé de sauvegarde)
//   name      : nom affiché dans l'interface
//   floor     : "rdc" (rez-de-chaussée) ou "etage" (1er étage)
//   relayPin  : GPIO qui commande le relais de la lampe
//   sensePin  : GPIO du capteur de présence 220 V (module optocoupleur),
//               -1 s'il n'y en a pas -> état réel inconnu (va-et-vient)
//
// GPIO à éviter sur l'ESP32-S3 WROOM : 0, 3, 45, 46 (démarrage), 19, 20 (USB),
// 26 à 37 (mémoire flash / PSRAM), 43, 44 (port série), 48 (LED RGB),
// 12, 13, 14 (liaison RS485 avec l'alarme, voir config.h).
// GPIO encore libres pour les capteurs : 1, 2, 21, 38, 39, 40, 41, 42, 47.

#pragma once

#include "lights.h"

static const Light LIGHTS[] = {
    // id               name             floor    relayPin  sensePin
    /* ---------- Rez-de-chaussée ---------- */
    {"salon",          "Grand salon",    "rdc",   4,        -1},
    {"cuisine1",       "Cuisine 1",      "rdc",   5,        -1},
    {"cuisine2",       "Cuisine 2",      "rdc",   6,        -1},
    {"douche",         "Douche",         "rdc",   7,        -1},
    {"wc",             "WC",             "rdc",   15,       -1},
    {"couloir-rdc",    "Couloir",        "rdc",   16,       -1},

    /* ------------- 1er étage ------------- */
    {"chambre1",       "Chambre 1",      "etage", 17,       -1},
    {"chambre2",       "Chambre 2",      "etage", 18,       -1},
    {"chambre3",       "Chambre 3",      "etage", 8,        -1},
    {"chambre4",       "Chambre 4",      "etage", 9,        -1},
    {"debarras",       "Débarras",       "etage", 10,       -1},
    {"couloir-etage",  "Couloir",        "etage", 11,       -1},
};
