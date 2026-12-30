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

#define FIL_SENSOR_PIN A0         // fil de l'alarme intérieure
#define OUTSIDE_FIL_SENSOR_PIN A1 // fil de l'alarme extérieure (même montage que A0)
#define FIL_CUT_THRESHOLD 300     // lecture < seuil = fil coupé
#define OUTSIDE_FIL_ENABLED 1     // 0 = A1 ne déclenche pas l'alarme (valeur toujours affichée)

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

bool insideAlarmActif = true;
bool outsideAlarmActif = false;

bool isAlarmActif = false;
bool insideTriggered = false;  // la zone intérieure a déclenché l'alarme
bool outsideTriggered = false; // la zone extérieure a déclenché l'alarme

void setup()
{
    /* Liaison ESP32 (RS485, port série logiciel pins 10/11) */
    initializeEspLink(9600);

#if SENSOR_DEBUG
    Serial.begin(115200);
#endif

    /* Pin initialize arduino */
    pinMode(INSIDE_ALARME_PIN, OUTPUT);

    pinMode(FIL_SENSOR_PIN, INPUT);
    pinMode(OUTSIDE_FIL_SENSOR_PIN, INPUT);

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
        setInsideAlarm(!insideAlarmActif);
    }
    if (dataReceived == '2')
    {
        setOutsideAlarm(!outsideAlarmActif);
    }

    int nAlarme = 0;
    if (insideAlarmActif)
        nAlarme++;
    if (outsideAlarmActif)
        nAlarme++;

    blinkIndicator(nAlarme);

    /* Détection : chaque zone armée surveille son fil (coupé = alarme) */
    int insideValue = analogRead(FIL_SENSOR_PIN);
    int outsideValue = analogRead(OUTSIDE_FIL_SENSOR_PIN);
#if SENSOR_DEBUG
    printSensors(insideValue, outsideValue);
#endif
    bool insideCut = insideAlarmActif && insideValue < FIL_CUT_THRESHOLD;
    bool outsideCut = OUTSIDE_FIL_ENABLED && outsideAlarmActif && outsideValue < FIL_CUT_THRESHOLD;
    if (insideCut)
        insideTriggered = true;
    if (outsideCut)
        outsideTriggered = true;
    if (insideCut || outsideCut)
    {
        activateAlarme();
    }

    /* Arrêt : quand chaque zone qui a déclenché l'alarme a été désarmée */
    if (isAlarmActif &&
        !(insideTriggered && insideAlarmActif) &&
        !(outsideTriggered && outsideAlarmActif))
    {
        analogWrite(INSIDE_ALARME_PIN, 0);
        digitalWriteShiftOut(BUZZER_PIN, LOW);
        resetOutside();
        isAlarmActif = false;
        insideTriggered = false;
        outsideTriggered = false;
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
 *  ARMEMENT (télécommande ou interface Web)
 *
 */
void setInsideAlarm(bool active)
{
    if (insideAlarmActif == active)
        return;
    insideAlarmActif = active;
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

void activateAlarme()
{
    if (!isAlarmActif)
    {
        digitalWriteShiftOut(BUZZER_PIN, HIGH); // allumé en continu jusqu'à l'arrêt
        alerteOutside();
        isAlarmActif = true;
        sendAlarmEvent();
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
// Ex. : "A0 (intérieure) = 812 | A1 (extérieure) = 95 COUPÉ"
void printSensors(int insideValue, int outsideValue)
{
    static unsigned long lastPrint = 0;
    if (millis() - lastPrint < SENSOR_DEBUG_INTERVAL)
        return;
    lastPrint = millis();

    Serial.print(F("A0 (intérieure) = "));
    Serial.print(insideValue);
    if (insideValue < FIL_CUT_THRESHOLD)
        Serial.print(F(" COUPÉ"));
    Serial.print(F(" | A1 (extérieure) = "));
    Serial.print(outsideValue);
    if (outsideValue < FIL_CUT_THRESHOLD)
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