//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//            MAIN PROGRAM              //
//                                      //
//////////////////////////////////////////

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>

#include "config.h"
#include "page.h"
#include "lights.h"
#include "alarm_link.h"
#include "mqtt_cloud.h"
#include "history.h"

#include <time.h>

WebServer server(HTTP_PORT);

bool isAccessPoint = false;
unsigned long lastStatusPublish = 0;
bool historyPending = false; // historique à publier sur le cloud
unsigned long lastHistoryPublish = 0;
#define HISTORY_PUBLISH_MIN_MS 2000 // rafale de parasites : une publication max toutes les 2 s

void setup()
{
    Serial.begin(115200);
    delay(200);
    Serial.println();
    Serial.println("=== TeloIray - Serveur ESP32-S3 ===");

    /* Lampes : relais remis dans leur position d'avant la coupure */
    lightsBegin();

    /* Historique de l'alarme, relu depuis la mémoire flash */
    historyBegin();

    /* Alarme : Arduino Uno relié par RS485 */
    alarmBegin();

    /* Network */
    startWifi();

    /* Date et heure depuis Internet (UTC ; le navigateur affiche l'heure locale) */
    if (!isAccessPoint)
    {
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        Serial.println("Heure : synchronisation avec Internet (NTP)...");
    }

    if (MDNS.begin(HOSTNAME))
    {
        MDNS.addService("http", "tcp", HTTP_PORT);
        Serial.printf("mDNS : http://%s.local\n", HOSTNAME);
    }

    /* Web server routes (réseau local) */
    server.on("/", HTTP_GET, handleRoot);
    server.on("/api/status", HTTP_GET, handleStatus);
    server.on("/api/light", HTTP_POST, handleLight);
    server.on("/api/alarm", HTTP_POST, handleAlarm);
    server.on("/api/history", HTTP_GET, handleHistory);
    server.onNotFound(handleNotFound);
    server.begin();

    Serial.printf("Serveur web prêt : http://%s/\n", currentIp().c_str());

    /* Cloud (accès depuis Internet) : uniquement si connecté à la box */
    if (!isAccessPoint)
        mqttBegin();
}

void loop()
{
    server.handleClient();

    /* Commandes reçues depuis Internet */
    CloudRequest request;
    while (mqttTakeRequest(request))
    {
        if (request.target == RequestTarget::Light)
            runLightCommand(request.index, request.command, "Internet");
        else
            runAlarmCommand((AlarmZone)request.index, request.command, "Internet");
    }

    /* Capteurs 220 V : lampe allumée / éteinte à l'interrupteur mural */
    bool sensedChange = lightsLoop();

    /* Alarme : état et déclenchements envoyés par l'Uno */
    bool alarmTriggered;
    bool alarmChange = alarmLoop(alarmTriggered);
    if (alarmTriggered)
        mqttPublishAlarmEvent();

    /* État publié à chaque changement, à la connexion, puis régulièrement */
    bool cloudConnected = mqttTakeConnectedEvent();
    if (sensedChange || alarmChange || cloudConnected ||
        millis() - lastStatusPublish > MQTT_STATUS_INTERVAL_MS)
        publishStatus();

    /* Historique : sauvegarde différée + publication à chaque nouvel événement */
    historyLoop();
    if (historyTakeChanged() || cloudConnected)
        historyPending = true;
    if (historyPending && millis() - lastHistoryPublish > HISTORY_PUBLISH_MIN_MS)
    {
        lastHistoryPublish = millis();
        // Pas connecté : il sera publié à la prochaine connexion (cloudConnected).
        mqttPublishHistory(historyJson());
        historyPending = false;
    }

    updateStatusLed();
    delay(2);
}

/**
 * @brief
 *
 *  WIFI
 *
 *  Tente de se connecter à la box ; en cas d'échec (ou sans identifiants),
 *  ouvre un point d'accès pour rester joignable.
 */
void startWifi()
{
    WiFi.setHostname(HOSTNAME);

    if (strlen(WIFI_SSID) > 0)
    {
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        Serial.printf("Connexion au WiFi \"%s\"", WIFI_SSID);

        unsigned long start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_CONNECT_TIMEOUT_MS)
        {
            delay(500);
            Serial.print(".");
        }
        Serial.println();

        if (WiFi.status() == WL_CONNECTED)
        {
            isAccessPoint = false;
            Serial.printf("Connecté, IP : %s\n", WiFi.localIP().toString().c_str());
            return;
        }
        Serial.println("Échec de connexion WiFi.");
        WiFi.disconnect(true);
    }
    else
    {
        Serial.println("Aucun WiFi configuré (secrets.h absent).");
    }

    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASSWORD);
    isAccessPoint = true;
    Serial.printf("Point d'accès \"%s\" ouvert, IP : %s\n",
                  AP_SSID, WiFi.softAPIP().toString().c_str());
}

String currentIp()
{
    return isAccessPoint ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
}

/**
 * @brief
 *
 *  LED RGB : état de la connexion
 *  vert = cloud OK, bleu = WiFi sans cloud, rouge = point d'accès de secours
 */
void updateStatusLed()
{
#ifdef RGB_BUILTIN
    static int lastColor = -1;
    int color = isAccessPoint ? 0 : (mqttIsConnected() ? 1 : 2);
    if (color == lastColor)
        return;
    lastColor = color;

    if (color == 0)
        rgbLedWrite(RGB_BUILTIN, RGB_BRIGHTNESS, 0, 0);
    else if (color == 1)
        rgbLedWrite(RGB_BUILTIN, 0, RGB_BRIGHTNESS, 0);
    else
        rgbLedWrite(RGB_BUILTIN, 0, 0, RGB_BRIGHTNESS);
#endif
}

/**
 * @brief
 *
 *  LAMPES
 *
 */
// Applique une commande (page locale ou Internet) et diffuse le nouvel état.
void runLightCommand(int index, LightCommand command, const char *source)
{
    if (applyLightCommand(index, command))
        Serial.printf("Lampe %s : relais basculé (%s)\n", lightAt(index).id, source);

    publishStatus();
}

/**
 * @brief
 *
 *  ALARME
 *
 */
// Arme / désarme une zone de l'alarme de l'Uno. Renvoie false si l'Uno est injoignable.
bool runAlarmCommand(AlarmZone zone, LightCommand command, const char *source)
{
    const char *name = alarmZoneName(zone);
    if (!applyAlarmCommand(zone, command))
    {
        Serial.printf("Alarme %s : commande impossible, Uno injoignable (%s)\n", name, source);
        return false;
    }
    Serial.printf("Alarme %s : commande envoyée à l'Uno (%s)\n", name, source);
    return true;
}

String buildStatusJson()
{
    String json = "{";
    json += "\"mode\":\"" + String(isAccessPoint ? "ap" : "sta") + "\"";
    json += ",\"ip\":\"" + currentIp() + "\"";
    json += ",\"rssi\":" + String(isAccessPoint ? 0 : WiFi.RSSI());
    json += ",\"heap\":" + String(ESP.getFreeHeap());
    json += ",\"uptime\":" + String(millis() / 1000);
    json += ",\"cloud\":" + String(mqttIsConnected() ? "true" : "false");
    json += ",\"alarm\":" + alarmJson();
    json += ",\"hist\":" + String(historyVersion()); // change à chaque nouvel événement
    json += ",\"lights\":" + lightsJson();
    json += "}";
    return json;
}

void publishStatus()
{
    lastStatusPublish = millis();
    mqttPublishStatus(buildStatusJson());
}

/**
 * @brief
 *
 *  ROUTES HTTP (RÉSEAU LOCAL)
 *
 */
void handleRoot()
{
    server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

void handleStatus()
{
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", buildStatusJson());
}

// GET /api/history : déclenchements et chutes ignorées (voir history.h)
void handleHistory()
{
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", historyJson());
}

// POST /api/light avec id=<id de la lampe> et state=on | off | toggle
void handleLight()
{
    String id = server.arg("id");
    String state = server.arg("state");

    int index = findLight(id.c_str(), id.length());
    if (index < 0)
    {
        server.send(404, "application/json", "{\"error\":\"lampe inconnue\"}");
        return;
    }

    LightCommand command = parseLightCommand(state.c_str(), state.length());
    if (command == LightCommand::None)
    {
        server.send(400, "application/json", "{\"error\":\"state doit valoir on, off ou toggle\"}");
        return;
    }

    runLightCommand(index, command, "page locale");
    server.send(200, "application/json", "{\"ok\":true}");
}

// POST /api/alarm avec id=in | rdc | etage | out et state=on (armer) | off (désarmer) | toggle
// (in = RDC + étage ensemble)
void handleAlarm()
{
    String id = server.arg("id");
    String state = server.arg("state");

    int zone = findAlarmZone(id.c_str(), id.length());
    LightCommand command = parseLightCommand(state.c_str(), state.length());
    if (zone < 0 || command == LightCommand::None)
    {
        server.send(400, "application/json", "{\"error\":\"id doit valoir in, rdc, etage ou out, state on, off ou toggle\"}");
        return;
    }

    if (!runAlarmCommand((AlarmZone)zone, command, "page locale"))
    {
        server.send(503, "application/json", "{\"error\":\"Arduino Uno injoignable\"}");
        return;
    }
    server.send(200, "application/json", "{\"ok\":true}");
}

void handleNotFound()
{
    server.send(404, "text/plain; charset=utf-8", "404 - Page introuvable");
}
