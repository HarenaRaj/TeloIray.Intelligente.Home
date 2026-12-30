//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//          GESTION DES LAMPES          //
//                                      //
//////////////////////////////////////////
//
// Chaque lampe est commandée par un relais câblé en va-et-vient avec
// l'interrupteur mural : basculer le relais inverse toujours l'état de la
// lampe, quelle que soit la position de l'interrupteur.
// Sans capteur, l'état réel de la lampe est inconnu ; avec un capteur 220 V
// (sensePin), il est connu et "on" / "off" deviennent fiables.

#pragma once

#include <Arduino.h>

enum class LightCommand : uint8_t
{
    None,
    On,
    Off,
    Toggle
};

struct Light
{
    const char *id;
    const char *name;
    const char *floor;
    int8_t relayPin;
    int8_t sensePin;
};

// Convertit "on" / "off" / "toggle" en commande (None si inconnu).
LightCommand parseLightCommand(const char *text, size_t length);

// Initialise les relais (position restaurée depuis la mémoire) et les capteurs.
void lightsBegin();

// À appeler souvent dans loop() : lit les capteurs.
// Renvoie true si l'état réel d'une lampe a changé (ex. interrupteur mural).
bool lightsLoop();

size_t lightCount();
const Light &lightAt(size_t index);

// Index de la lampe dont l'id vaut [id, id + length), ou -1.
int findLight(const char *id, size_t length);

// Applique une commande. Renvoie true si le relais a basculé.
bool applyLightCommand(int index, LightCommand command);

// Tableau JSON : [{"id","name","floor","relay","on"}...]  ("on" = null si inconnu)
String lightsJson();
