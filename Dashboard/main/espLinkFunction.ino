//////////////////////////////////////////
//                                      //
//      LIAISON AVEC L'ESP32 (RS485)    //
//                                      //
//////////////////////////////////////////
//
// Module RS485 branché sur un port série logiciel (SoftwareSerial), à 9600 bauds :
//   pin 10 (RX) <- RO du MAX485, pin 11 (TX) -> DI du MAX485.
// Les pins 0/1 (port USB) restent libres : rien à débrancher pour téléverser.
//   - MAX485 : DE et RE reliés ensemble sur ESP_LINK_DE_PIN (pin 8)
//              (état haut = émission, état bas = réception).
//   - Module à direction automatique : ne rien brancher sur la pin 8.
//
// SoftwareSerial bloque les interruptions pendant chaque caractère, ce qui peut
// gêner VirtualWire (télécommande) : l'état n'est donc envoyé qu'à chaque
// changement et toutes les 30 s, pour limiter le trafic.
//
// Protocole texte, une ligne par message :
//   Uno -> ESP32 : "STATE rdc=1 etage=1 out=0 alarm=0"
//                                              (à chaque changement + toutes les 30 s)
//                  "EVENT alarm rdc|etage"     (déclenchement, zone du fil coupé)
//                  "EVENT drop rdc|etage <ms> <min> <n>"
//                                              (n chutes ignorées par le filtre,
//                                               la plus longue en ms, valeur min)
//   ESP32 -> Uno : "SET in 1|0"                (armer / désarmer RDC + étage ensemble)
//                  "SET rdc 1|0"               (intérieure, rez-de-chaussée seul)
//                  "SET etage 1|0"             (intérieure, étage seul)
//                  "SET out 1|0"               (alarme extérieure)
//                  "GET"                       (demande l'état)
//
// DIAGNOSTIC (ESP_LINK_DEBUG = 1) : chaque message envoyé / reçu est affiché
// dans le moniteur série USB de l'Uno, à 115200 bauds. Mettre 0 une fois la
// liaison validée.

#include <SoftwareSerial.h>

#define ESP_LINK_STATE_INTERVAL 30000
#define ESP_LINK_RX_PIN 10
#define ESP_LINK_TX_PIN 11
#define ESP_LINK_DE_PIN 8
#define ESP_LINK_DEBUG 0
#define ESP_LINK_DROP_INTERVAL 1000 // chutes ignorées : un message max par zone et par seconde

SoftwareSerial espSerial(ESP_LINK_RX_PIN, ESP_LINK_TX_PIN);

char espLineBuffer[24];
byte espLineLength = 0;
bool espLineOverflow = false;
unsigned long lastStateSent = 0;

void initializeEspLink(long baud)
{
    pinMode(ESP_LINK_DE_PIN, OUTPUT);
    digitalWrite(ESP_LINK_DE_PIN, LOW); // réception par défaut
    espSerial.begin(baud);

#if ESP_LINK_DEBUG
    Serial.begin(115200);
    Serial.println(F("=== Uno : liaison ESP32 (RS485) ==="));
    Serial.println(F("RX=10 (RO), TX=11 (DI), DE/RE=8, 9600 bauds"));
#endif
}

#if ESP_LINK_DEBUG
// Affiche un texte reçu en rendant visibles les caractères parasites (\xNN).
void debugPrintEscaped(const char *text, byte length)
{
    Serial.print('"');
    for (byte i = 0; i < length; i++)
    {
        byte c = (byte)text[i];
        if (c >= 32 && c < 127)
        {
            Serial.print((char)c);
        }
        else
        {
            Serial.print(F("\\x"));
            if (c < 16)
                Serial.print('0');
            Serial.print(c, HEX);
        }
    }
    Serial.print('"');
}
#endif

// MAX485 : passe en émission le temps d'envoyer un message.
void espLinkBeginTx()
{
    digitalWrite(ESP_LINK_DE_PIN, HIGH);
}

void espLinkEndTx()
{
    // SoftwareSerial envoie de façon bloquante : quand print() rend la main,
    // le message est entièrement parti, on peut rendre la ligne.
    digitalWrite(ESP_LINK_DE_PIN, LOW);
}

void espLinkSendLine(const char *line)
{
    espLinkBeginTx();
    espSerial.println(line);
    espLinkEndTx();

#if ESP_LINK_DEBUG
    Serial.print(F("-> ESP32 : "));
    Serial.println(line);
#endif
}

void sendState()
{
    char line[48];
    snprintf(line, sizeof(line), "STATE rdc=%d etage=%d out=%d alarm=%d",
             rdcAlarmActif ? 1 : 0, etageAlarmActif ? 1 : 0,
             outsideAlarmActif ? 1 : 0, isAlarmActif ? 1 : 0);
    espLinkSendLine(line);
    lastStateSent = millis();
}

const char *espZoneId(byte zone)
{
    return zone == ZONE_RDC ? "rdc" : "etage";
}

// Déclenchement par le fil d'une zone (ZONE_RDC / ZONE_ETAGE).
void sendAlarmEvent(byte zone)
{
    char line[24];
    snprintf(line, sizeof(line), "EVENT alarm %s", espZoneId(zone));
    espLinkSendLine(line);
    sendState();
}

// Chutes ignorées par le filtre : regroupées si elles arrivent en rafale
// (au plus un message par zone et par ESP_LINK_DROP_INTERVAL ms), pour ne
// pas saturer la liaison ni gêner la télécommande.
struct DropReport
{
    unsigned int count;    // nombre de chutes regroupées
    unsigned int maxMs;    // durée de la plus longue
    int minValue;          // valeur la plus basse lue
    unsigned long lastSent;
};
DropReport dropReports[2];

void recordDrop(byte zone, unsigned int durationMs, int minValue)
{
    DropReport &report = dropReports[zone];
    if (report.count == 0 || minValue < report.minValue)
        report.minValue = minValue;
    if (durationMs > report.maxMs)
        report.maxMs = durationMs;
    if (report.count < 60000)
        report.count++;
}

void flushDrops()
{
    for (byte zone = 0; zone < 2; zone++)
    {
        DropReport &report = dropReports[zone];
        if (report.count == 0 || millis() - report.lastSent < ESP_LINK_DROP_INTERVAL)
            continue;

        char line[40];
        snprintf(line, sizeof(line), "EVENT drop %s %u %d %u",
                 espZoneId(zone), report.maxMs, report.minValue, report.count);
        espLinkSendLine(line);
        report.count = 0;
        report.maxMs = 0;
        report.lastSent = millis();
    }
}

void executeEspCommand(const char *line)
{
    bool rdcBefore = rdcAlarmActif;
    bool etageBefore = etageAlarmActif;
    bool outBefore = outsideAlarmActif;

    // "SET <zone> <0|1>" : la zone est le texte entre les deux espaces.
    const char *value = strrchr(line, ' ');
    bool isSet = strncmp(line, "SET ", 4) == 0 && value != NULL && value > line + 4 &&
                 (strcmp(value, " 0") == 0 || strcmp(value, " 1") == 0);
    bool active = isSet && value[1] == '1';
    size_t zoneLength = isSet ? (size_t)(value - (line + 4)) : 0;
    const char *zone = line + 4;

    if (isSet && zoneLength == 2 && strncmp(zone, "in", 2) == 0)
        setInsideAlarm(active);
    else if (isSet && zoneLength == 3 && strncmp(zone, "rdc", 3) == 0)
        setRdcAlarm(active);
    else if (isSet && zoneLength == 5 && strncmp(zone, "etage", 5) == 0)
        setEtageAlarm(active);
    else if (isSet && zoneLength == 3 && strncmp(zone, "out", 3) == 0)
        setOutsideAlarm(active);
    else if (strcmp(line, "GET") != 0)
    {
#if ESP_LINK_DEBUG
        Serial.println(F("   (commande inconnue, ignorée)"));
#endif
        return;
    }

    // Toujours répondre (GET, ou SET sans changement) : l'ESP32 attend
    // une confirmation et renvoie sa commande sinon.
    if (rdcAlarmActif == rdcBefore && etageAlarmActif == etageBefore &&
        outsideAlarmActif == outBefore)
        sendState();
}

// Lit les commandes reçues (sans bloquer) et envoie l'état régulièrement.
void handleEspLink()
{
    while (espSerial.available() > 0)
    {
        char c = espSerial.read();
        if (c == '\r')
            continue;

        if (c == '\n')
        {
#if ESP_LINK_DEBUG
            Serial.print(F("<- ESP32 : "));
            debugPrintEscaped(espLineBuffer, espLineLength);
            if (espLineOverflow)
                Serial.print(F(" (trop longue, ignorée)"));
            Serial.println();
#endif
            espLineBuffer[espLineLength] = '\0';
            if (!espLineOverflow)
                executeEspCommand(espLineBuffer);
            espLineLength = 0;
            espLineOverflow = false;
        }
        else if (espLineLength < sizeof(espLineBuffer) - 1)
        {
            espLineBuffer[espLineLength++] = c;
        }
        else
        {
            espLineOverflow = true; // ligne trop longue : ignorée
        }
    }

    flushDrops();

    if (millis() - lastStateSent > ESP_LINK_STATE_INTERVAL)
        sendState();
}
