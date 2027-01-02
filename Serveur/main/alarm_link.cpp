#include "alarm_link.h"
#include "config.h"
#include "history.h"

static char lineBuffer[48];
static size_t lineLength = 0;
static bool lineOverflow = false;

static AlarmState state = {false, false, false, false, false};
static bool everSeen = false;
static unsigned long lastSeen = 0;

// Diagnostic : octets reçus, demandes d'état tant que l'Uno ne répond pas
static unsigned long bytesReceived = 0;
static unsigned long lastPoll = 0;

// Dernière commande envoyée, en attente de confirmation par l'Uno
static bool pending = false;
static AlarmZone pendingZone;
static bool pendingArmed;
static unsigned long pendingSince = 0;
static uint8_t pendingRetries = 0;

// Affiche un texte reçu en rendant visibles les caractères parasites (\xNN).
static void printEscaped(const char *text, size_t length)
{
    Serial.print('"');
    for (size_t i = 0; i < length; i++)
    {
        uint8_t c = (uint8_t)text[i];
        if (c >= 32 && c < 127)
            Serial.print((char)c);
        else
            Serial.printf("\\x%02X", c);
    }
    Serial.print('"');
}

static void sendLine(const char *line)
{
    Serial1.print(line);
    Serial1.print('\n');
    if (ALARM_DEBUG)
        Serial.printf("Alarme -> Uno : %s\n", line);
}

// Identifiant d'une zone dans le protocole ("SET <id> 1|0").
const char *alarmZoneId(AlarmZone zone)
{
    switch (zone)
    {
    case AlarmZone::Inside:
        return "in";
    case AlarmZone::Rdc:
        return "rdc";
    case AlarmZone::Etage:
        return "etage";
    default:
        return "out";
    }
}

const char *alarmZoneName(AlarmZone zone)
{
    switch (zone)
    {
    case AlarmZone::Inside:
        return "intérieure (RDC + étage)";
    case AlarmZone::Rdc:
        return "intérieure RDC";
    case AlarmZone::Etage:
        return "intérieure étage";
    default:
        return "extérieure";
    }
}

// La zone est-elle dans l'état demandé ? ("in" : RDC et étage tous les deux)
static bool zoneIs(AlarmZone zone, bool armed)
{
    switch (zone)
    {
    case AlarmZone::Inside:
        return state.rdc == armed && state.etage == armed;
    case AlarmZone::Rdc:
        return state.rdc == armed;
    case AlarmZone::Etage:
        return state.etage == armed;
    default:
        return state.outside == armed;
    }
}

static void sendSet(AlarmZone zone, bool armed)
{
    char line[20];
    snprintf(line, sizeof(line), "SET %s %d", alarmZoneId(zone), armed ? 1 : 0);
    sendLine(line);
    pendingSince = millis();
}

void alarmBegin()
{
    Serial1.begin(ALARM_BAUD, SERIAL_8N1, ALARM_RX_PIN, ALARM_TX_PIN);
    // MAX485 : la pin RTS pilote DE/RE, l'UART bascule seul en émission.
    Serial1.setPins(-1, -1, -1, ALARM_DE_PIN);
    Serial1.setMode(UART_MODE_RS485_HALF_DUPLEX);
    Serial.printf("Alarme : liaison RS485 sur RX=%d / TX=%d / DE-RE=%d, %d bauds.\n",
                  ALARM_RX_PIN, ALARM_TX_PIN, ALARM_DE_PIN, ALARM_BAUD);
    sendLine("GET"); // demande l'état dès le démarrage
    lastPoll = millis();
}

// Interprète une ligne reçue de l'Uno. Renvoie true si l'état a changé.
static bool parseLine(const char *line, bool &triggeredEvent)
{
    // "EVENT alarm <zone>" : déclenchement (zone = fil coupé : rdc / etage)
    if (strncmp(line, "EVENT alarm", 11) == 0 && (line[11] == '\0' || line[11] == ' '))
    {
        const char *zone = line[11] == ' ' ? line + 12 : "";
        int index = findAlarmZone(zone, strlen(zone));
        triggeredEvent = true;
        historyAddAlarm(index);
        Serial.printf("Alarme : DÉCLENCHEMENT signalé par l'Uno (%s) !\n",
                      index < 0 ? "zone inconnue" : alarmZoneName((AlarmZone)index));
        return false;
    }

    // "EVENT drop <zone> <ms> <min> <n>" : chute(s) ignorée(s) par le filtre
    char zone[8];
    unsigned int durationMs, minValue, count;
    if (sscanf(line, "EVENT drop %7s %u %u %u", zone, &durationMs, &minValue, &count) == 4)
    {
        int index = findAlarmZone(zone, strlen(zone));
        historyAddDrop(index, durationMs, minValue, count);
        Serial.printf("Alarme : chute ignorée sur %s, %u ms, valeur min %u (%u chute(s)).\n",
                      index < 0 ? "zone inconnue" : alarmZoneName((AlarmZone)index),
                      durationMs, minValue, count);
        return false;
    }

    int rdc, etage, out, alarm;
    if (sscanf(line, "STATE rdc=%d etage=%d out=%d alarm=%d", &rdc, &etage, &out, &alarm) != 4)
        return false; // ligne inconnue ou parasite : ignorée

    if (!state.link)
        Serial.println("Alarme : liaison avec l'Uno établie.");
    everSeen = true;
    lastSeen = millis();

    AlarmState next = {true, rdc != 0, etage != 0, out != 0, alarm != 0};
    bool changed = next.link != state.link || next.rdc != state.rdc ||
                   next.etage != state.etage || next.outside != state.outside ||
                   next.triggered != state.triggered;
    state = next;
    return changed;
}

bool alarmLoop(bool &triggeredEvent)
{
    triggeredEvent = false;
    bool changed = false;

    while (Serial1.available() > 0)
    {
        char c = Serial1.read();
        bytesReceived++;
        if (c == '\r')
            continue;

        if (c == '\n')
        {
            if (ALARM_DEBUG)
            {
                Serial.print("Alarme <- Uno : ");
                printEscaped(lineBuffer, lineLength);
                Serial.println(lineOverflow ? " (trop longue, ignorée)" : "");
            }
            lineBuffer[lineLength] = '\0';
            if (!lineOverflow)
                changed |= parseLine(lineBuffer, triggeredEvent);
            lineLength = 0;
            lineOverflow = false;
        }
        else if (lineLength < sizeof(lineBuffer) - 1)
        {
            lineBuffer[lineLength++] = c;
        }
        else
        {
            lineOverflow = true; // ligne trop longue : ignorée
        }
    }

    // Commande non confirmée (collision en half-duplex ?) : on la renvoie.
    if (pending)
    {
        if (zoneIs(pendingZone, pendingArmed))
            pending = false;
        else if (millis() - pendingSince > ALARM_RETRY_MS)
        {
            if (pendingRetries < ALARM_MAX_RETRIES)
            {
                pendingRetries++;
                Serial.println("Alarme : pas de confirmation de l'Uno, commande renvoyée.");
                sendSet(pendingZone, pendingArmed);
            }
            else
            {
                pending = false;
                Serial.println("Alarme : commande non confirmée par l'Uno, abandon.");
            }
        }
    }

    // L'Uno envoie son état toutes les 30 s : sans nouvelles, la liaison est perdue.
    bool link = everSeen && millis() - lastSeen < ALARM_LINK_TIMEOUT_MS;
    if (link != state.link)
    {
        state.link = link;
        changed = true;
        if (!link)
            Serial.println("Alarme : liaison avec l'Uno PERDUE.");
    }

    // Tant que l'Uno ne répond pas, on lui redemande son état régulièrement.
    if (!state.link && millis() - lastPoll > ALARM_POLL_MS)
    {
        lastPoll = millis();
        if (ALARM_DEBUG)
            Serial.printf("Alarme [diag] : pas de réponse de l'Uno, %lu octets reçus depuis le démarrage.\n",
                          bytesReceived);
        sendLine("GET");
    }

    return changed || triggeredEvent;
}

AlarmState alarmState()
{
    return state;
}

int findAlarmZone(const char *id, size_t length)
{
    if (length == 2 && strncmp(id, "in", 2) == 0)
        return (int)AlarmZone::Inside;
    if (length == 3 && strncmp(id, "out", 3) == 0)
        return (int)AlarmZone::Outside;
    if (length == 3 && strncmp(id, "rdc", 3) == 0)
        return (int)AlarmZone::Rdc;
    if (length == 5 && strncmp(id, "etage", 5) == 0)
        return (int)AlarmZone::Etage;
    return -1;
}

bool applyAlarmCommand(AlarmZone zone, LightCommand command)
{
    if (!state.link || command == LightCommand::None)
        return false;

    // Basculer "in" : tout armer, sauf si RDC et étage sont déjà armés tous les deux.
    bool current = zoneIs(zone, true);
    bool armed = command == LightCommand::On    ? true
                 : command == LightCommand::Off ? false
                                                : !current;

    // L'Uno répond par une ligne STATE : l'interface se met à jour à ce moment-là.
    pending = true;
    pendingZone = zone;
    pendingArmed = armed;
    pendingRetries = 0;
    sendSet(zone, armed);
    return true;
}

String alarmJson()
{
    String json = "{\"link\":";
    json += state.link ? "true" : "false";
    json += ",\"in\":";
    json += state.rdc && state.etage ? "true" : "false";
    json += ",\"rdc\":";
    json += state.rdc ? "true" : "false";
    json += ",\"etage\":";
    json += state.etage ? "true" : "false";
    json += ",\"out\":";
    json += state.outside ? "true" : "false";
    json += ",\"triggered\":";
    json += state.triggered ? "true" : "false";
    json += "}";
    return json;
}
