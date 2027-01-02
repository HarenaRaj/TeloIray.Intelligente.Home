//////////////////////////////////////////
//                                      //
//          ARDUINO UNO CARD            //
//            MAIN PROGRAM              //
//                                      //
//////////////////////////////////////////

#include <VirtualWire.h>

/**
 * @brief
 *
 *  ARDUINO PINS
 *
 * */
#define DATA_PIN 2
#define LATCH_PIN 3
#define CLOCK_PIN 4
#define INSIDE_ALARME_PIN 5
#define RECEIVED_DATA_PIN 7

// Alarme intérieure = 2 fils, armés ensemble ("Intérieure") ou séparément.
// L'alarme extérieure n'a pas de capteur.
#define RDC_FIL_SENSOR_PIN A0   // fil du rez-de-chaussée
#define ETAGE_FIL_SENSOR_PIN A1 // fil de l'étage (même montage que A0)
#define FIL_CUT_THRESHOLD 300   // lecture < seuil = fil coupé
#define FIL_CUT_DELAY_MS 3000    // le fil doit rester coupé ce temps-là pour déclencher
                                // (les chutes plus courtes sont des parasites : ignorées)

// Affiche les valeurs de A0 et A1 dans le moniteur série (115200 bauds)
// toutes les SENSOR_DEBUG_INTERVAL ms. Mettre 0 pour ne plus les afficher.
#define SENSOR_DEBUG 1
#define SENSOR_DEBUG_INTERVAL 500

/**
 * @brief
 *
 * SHIFT OUT PINS
 *
 */
#define OUTSIDE_ALARME_ACTIVE_PIN 0
#define OUTSIDE_ALARME_ALIMENTATION_PIN 1
#define LED_INDICATOR_PIN 2
#define BUZZER_PIN 3

bool rdcAlarmActif = true;   // intérieure, rez-de-chaussée (A0)
bool etageAlarmActif = true; // intérieure, étage (A1)
bool outsideAlarmActif = false;

bool isAlarmActif = false;
bool rdcTriggered = false;   // le fil du RDC a déclenché l'alarme
bool etageTriggered = false; // le fil de l'étage a déclenché l'alarme

// Zones des fils (index pour les messages envoyés à l'ESP32)
#define ZONE_RDC 0
#define ZONE_ETAGE 1

// Surveillance d'un fil par le filtre anti-parasites
struct FilWatch
{
    byte zone;               // ZONE_RDC ou ZONE_ETAGE
    unsigned long cutSince;  // début de la coupure en cours (0 = fil intact)
    int minValue;            // valeur la plus basse lue pendant la coupure
};

void setup()
{
    /* Liaison ESP32 (RS485, port série logiciel pins 10/11) */
    initializeEspLink(9600);

#if SENSOR_DEBUG
    Serial.begin(115200);
#endif

    /* Pin initialize arduino */
    pinMode(INSIDE_ALARME_PIN, OUTPUT);

    pinMode(RDC_FIL_SENSOR_PIN, INPUT);
    pinMode(ETAGE_FIL_SENSOR_PIN, INPUT);

    /* Shift Out intitialize */
    intializePin(LATCH_PIN, CLOCK_PIN, DATA_PIN); // latch, clock, data

    /* VirtualWire initialize */
    initializeReception(2000, RECEIVED_DATA_PIN);

    /* Defaut state */
    digitalWriteShiftOut(OUTSIDE_ALARME_ALIMENTATION_PIN, HIGH);

    /* Annonce l'état à l'ESP32 dès le démarrage */
    sendState();
}
void loop()
{
    /* Commandes venant de l'ESP32 (interface Web) + envoi de l'état */
    handleEspLink();

    /* Commandes de la télécommande 433 MHz */
    char dataReceived = getReceivedData();
    if (dataReceived == '1')
    {
        // Bouton 1 : toute l'alarme intérieure (RDC + étage)
        setInsideAlarm(!isInsideFullyArmed());
    }
    if (dataReceived == '2')
    {
        setOutsideAlarm(!outsideAlarmActif);
    }

    int nAlarme = 0;
    if (rdcAlarmActif)
        nAlarme++;
    if (etageAlarmActif)
        nAlarme++;
    if (outsideAlarmActif)
        nAlarme++;

    blinkIndicator(nAlarme);

    /* Détection : chaque zone armée surveille son fil (coupé = alarme) */
    int rdcValue = analogRead(RDC_FIL_SENSOR_PIN);
    int etageValue = analogRead(ETAGE_FIL_SENSOR_PIN);
#if SENSOR_DEBUG
    printSensors(rdcValue, etageValue);
#endif
    static FilWatch rdcWatch = {ZONE_RDC, 0, 0};
    static FilWatch etageWatch = {ZONE_ETAGE, 0, 0};
    bool rdcCut = filCutConfirmed(rdcValue, rdcWatch) && rdcAlarmActif;
    bool etageCut = filCutConfirmed(etageValue, etageWatch) && etageAlarmActif;

    /* Chaque zone signale son déclenchement une fois (historique de l'ESP) */
    if (rdcCut && !rdcTriggered)
    {
        rdcTriggered = true;
        activateAlarme();
        sendAlarmEvent(ZONE_RDC);
    }
    if (etageCut && !etageTriggered)
    {
        etageTriggered = true;
        activateAlarme();
        sendAlarmEvent(ZONE_ETAGE);
    }

    /* Arrêt : quand chaque zone qui a déclenché l'alarme a été désarmée */
    if (isAlarmActif &&
        !(rdcTriggered && rdcAlarmActif) &&
        !(etageTriggered && etageAlarmActif))
    {
        analogWrite(INSIDE_ALARME_PIN, 0);
        digitalWriteShiftOut(BUZZER_PIN, LOW);
        resetOutside();
        isAlarmActif = false;
        rdcTriggered = false;
        etageTriggered = false;
        sendState();
    }

    /* La sirène intérieure sonne tant que l'alarme est déclenchée,
       même si le fil a été reconnecté, jusqu'au désarmement */
    if (isAlarmActif)
        alerteInside();
}

/**
 * @brief
 *
 *  FILTRE ANTI-PARASITES
 *
 */
// Renvoie true si le fil est coupé sans interruption depuis au moins
// FIL_CUT_DELAY_MS. Une chute plus courte est ignorée, mais signalée à
// l'ESP32 (durée + valeur la plus basse lue) pour l'historique du site web.
bool filCutConfirmed(int value, FilWatch &watch)
{
    if (value >= FIL_CUT_THRESHOLD)
    {
        unsigned long duration = millis() - watch.cutSince;
        if (watch.cutSince != 0 && duration < FIL_CUT_DELAY_MS)
        {
            recordDrop(watch.zone, (unsigned int)duration, watch.minValue);
#if SENSOR_DEBUG
            Serial.print(F("Chute ignorée sur "));
            Serial.print(watch.zone == ZONE_RDC ? F("A0 (RDC)") : F("A1 (étage)"));
            Serial.print(F(" : "));
            Serial.print(duration);
            Serial.print(F(" ms, valeur min "));
            Serial.println(watch.minValue);
#endif
        }
        watch.cutSince = 0;
        return false;
    }

    if (watch.cutSince == 0)
    {
        watch.cutSince = millis() | 1; // jamais 0 : 0 veut dire « fil intact »
        watch.minValue = value;
    }
    else if (value < watch.minValue)
        watch.minValue = value;
    return millis() - watch.cutSince >= FIL_CUT_DELAY_MS;
}

/**
 * @brief
 *
 *  ARMEMENT (télécommande ou interface Web)
 *
 */
bool isInsideFullyArmed()
{
    return rdcAlarmActif && etageAlarmActif;
}

// "Intérieure" : arme / désarme le RDC et l'étage ensemble.
void setInsideAlarm(bool active)
{
    if (rdcAlarmActif == active && etageAlarmActif == active)
        return;
    rdcAlarmActif = active;
    etageAlarmActif = active;
    buzzerIndicator(2);
    sendState();
}

void setRdcAlarm(bool active)
{
    if (rdcAlarmActif == active)
        return;
    rdcAlarmActif = active;
    buzzerIndicator(2);
    sendState();
}

void setEtageAlarm(bool active)
{
    if (etageAlarmActif == active)
        return;
    etageAlarmActif = active;
    buzzerIndicator(2);
    sendState();
}

void setOutsideAlarm(bool active)
{
    if (outsideAlarmActif == active)
        return;
    outsideAlarmActif = active;
    buzzerIndicator(3);
    sendState();
}

// Met en marche les sirènes (le déclenchement est signalé par l'appelant).
void activateAlarme()
{
    if (!isAlarmActif)
    {
        digitalWriteShiftOut(BUZZER_PIN, HIGH); // allumé en continu jusqu'à l'arrêt
        alerteOutside();
        isAlarmActif = true;
    }
}

// La sirène de la pin 5 ne sonne qu'avec un signal PWM (la pin vibre à ~980 Hz).
// Ne pas utiliser 255 : la pin resterait allumée en continu, sans aucun son.
// On alterne deux puissances toutes les 50 ms, sans delay() : 200 et 244
// (244 = la valeur 500 du code d'origine, que l'Uno tronquait à 8 bits).
void alerteInside()
{
    static unsigned long lastChange = 0;
    static bool high = false;
    if (millis() - lastChange >= 50)
    {
        lastChange = millis();
        high = !high;
        analogWrite(INSIDE_ALARME_PIN, high ? 244 : 200);
    }
}

void alerteOutside()
{
    digitalWriteShiftOut(OUTSIDE_ALARME_ACTIVE_PIN, HIGH);
    delay(200);
    digitalWriteShiftOut(OUTSIDE_ALARME_ACTIVE_PIN, LOW);
    delay(200);
}

void resetOutside()
{
    digitalWriteShiftOut(OUTSIDE_ALARME_ALIMENTATION_PIN, LOW);
    delay(200);
    digitalWriteShiftOut(OUTSIDE_ALARME_ALIMENTATION_PIN, HIGH);
    delay(200);
}

void buzzerIndicator(int once)
{
    for (int i = 0; i < once; i++)
    {
        digitalWriteShiftOut(BUZZER_PIN, HIGH);
        delay(50);
        digitalWriteShiftOut(BUZZER_PIN, LOW);
        delay(50);
    }
    // Armement pendant une alarme : le buzzer reste allumé
    if (isAlarmActif)
        digitalWriteShiftOut(BUZZER_PIN, HIGH);
}

#if SENSOR_DEBUG
// Ex. : "A0 (RDC) = 812 | A1 (étage) = 95 COUPÉ"
void printSensors(int rdcValue, int etageValue)
{
    static unsigned long lastPrint = 0;
    if (millis() - lastPrint < SENSOR_DEBUG_INTERVAL)
        return;
    lastPrint = millis();

    Serial.print(F("A0 (RDC) = "));
    Serial.print(rdcValue);
    if (rdcValue < FIL_CUT_THRESHOLD)
        Serial.print(F(" COUPÉ"));
    Serial.print(F(" | A1 (étage) = "));
    Serial.print(etageValue);
    if (etageValue < FIL_CUT_THRESHOLD)
        Serial.print(F(" COUPÉ"));
    Serial.println();
}
#endif

bool ledState = false;
unsigned long previousTime = 0;
void blinkIndicator(int speed)
{
    unsigned long currentTime = millis();

    if (speed != 0)
    {
        if ((currentTime - previousTime) > (unsigned long)(500 / speed))
        {
            previousTime = currentTime;
            ledState = !ledState;
            digitalWriteShiftOut(LED_INDICATOR_PIN, ledState);
        }
    }
}
