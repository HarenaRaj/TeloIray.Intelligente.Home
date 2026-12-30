#include "lights.h"
#include "config.h"
#include "maison.h"

#include <Preferences.h>

static const size_t COUNT = sizeof(LIGHTS) / sizeof(LIGHTS[0]);

static bool relayState[COUNT];
static int8_t sensedState[COUNT];          // -1 inconnu, 0 éteinte, 1 allumée
static unsigned long lastSenseActive[COUNT];
static Preferences prefs;

LightCommand parseLightCommand(const char *text, size_t length)
{
    if (length == 2 && strncmp(text, "on", 2) == 0)
        return LightCommand::On;
    if (length == 3 && strncmp(text, "off", 3) == 0)
        return LightCommand::Off;
    if (length == 6 && strncmp(text, "toggle", 6) == 0)
        return LightCommand::Toggle;
    return LightCommand::None;
}

static void writeRelay(size_t i, bool active)
{
    relayState[i] = active;
    // Modules relais courants : actifs à l'état bas (RELAY_ACTIVE_LOW)
    digitalWrite(LIGHTS[i].relayPin, (active != RELAY_ACTIVE_LOW) ? HIGH : LOW);
}

void lightsBegin()
{
    prefs.begin("lights", false);

    for (size_t i = 0; i < COUNT; i++)
    {
        const Light &light = LIGHTS[i];

        // Position du relais avant la coupure : sinon, avec le va-et-vient,
        // les lampes changeraient d'état à chaque redémarrage.
        bool saved = prefs.getBool(light.id, false);
        pinMode(light.relayPin, OUTPUT);
        writeRelay(i, saved);

        sensedState[i] = -1;
        if (light.sensePin >= 0)
        {
            pinMode(light.sensePin, SENSE_ACTIVE_LOW ? INPUT_PULLUP : INPUT_PULLDOWN);
            lastSenseActive[i] = millis() - 10 * SENSE_HOLD_MS;
            sensedState[i] = 0;
        }
    }
    Serial.printf("%u lampes configurées.\n", (unsigned)COUNT);
}

bool lightsLoop()
{
    bool changed = false;
    unsigned long now = millis();

    for (size_t i = 0; i < COUNT; i++)
    {
        int8_t pin = LIGHTS[i].sensePin;
        if (pin < 0)
            continue;

        // Les modules de détection 220 V sortent des impulsions à 50 Hz :
        // la lampe est allumée si une impulsion a été vue récemment.
        if (digitalRead(pin) == (SENSE_ACTIVE_LOW ? LOW : HIGH))
            lastSenseActive[i] = now;

        int8_t state = (now - lastSenseActive[i] < SENSE_HOLD_MS) ? 1 : 0;
        if (state != sensedState[i])
        {
            sensedState[i] = state;
            changed = true;
            Serial.printf("Lampe %s : %s (détectée)\n", LIGHTS[i].id, state ? "allumée" : "éteinte");
        }
    }
    return changed;
}

size_t lightCount()
{
    return COUNT;
}

const Light &lightAt(size_t index)
{
    return LIGHTS[index];
}

int findLight(const char *id, size_t length)
{
    for (size_t i = 0; i < COUNT; i++)
    {
        if (strlen(LIGHTS[i].id) == length && strncmp(LIGHTS[i].id, id, length) == 0)
            return (int)i;
    }
    return -1;
}

bool applyLightCommand(int index, LightCommand command)
{
    if (index < 0 || index >= (int)COUNT || command == LightCommand::None)
        return false;

    bool toggle;
    if (command == LightCommand::Toggle)
        toggle = true;
    else
    {
        bool wantOn = command == LightCommand::On;
        if (sensedState[index] >= 0)
            toggle = (sensedState[index] == 1) != wantOn; // état réel connu
        else
            toggle = relayState[index] != wantOn;         // sans capteur : position du relais
    }

    if (!toggle)
        return false;

    writeRelay(index, !relayState[index]);
    prefs.putBool(LIGHTS[index].id, relayState[index]);
    return true;
}

String lightsJson()
{
    String json = "[";
    for (size_t i = 0; i < COUNT; i++)
    {
        const Light &light = LIGHTS[i];
        if (i > 0)
            json += ",";
        json += "{\"id\":\"";
        json += light.id;
        json += "\",\"name\":\"";
        json += light.name;
        json += "\",\"floor\":\"";
        json += light.floor;
        json += "\",\"relay\":";
        json += relayState[i] ? "true" : "false";
        json += ",\"on\":";
        json += sensedState[i] < 0 ? "null" : (sensedState[i] ? "true" : "false");
        json += "}";
    }
    json += "]";
    return json;
}
