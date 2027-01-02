#include "mqtt_cloud.h"
#include "config.h"

#include <WiFi.h>
#include <mqtt_client.h>
#include <esp_crt_bundle.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

static esp_mqtt_client_handle_t client = nullptr;
static volatile bool connected = false;
static volatile bool connectedEvent = false;
static QueueHandle_t requestQueue = nullptr;

static String clientId;
static String topicStatus;
static String topicOnline;
static String topicLightPrefix; // "<base>/light/"
static String topicLightFilter; // "<base>/light/+/set"
static String topicAlarmPrefix; // "<base>/alarm/"
static String topicAlarmFilter; // "<base>/alarm/+/set"
static String topicAlarmEvent;  // "<base>/alarm/event"
static String topicHistory;     // "<base>/history"

static const char SET_SUFFIX[] = "/set";
static const size_t SET_SUFFIX_LEN = sizeof(SET_SUFFIX) - 1;

// Si topic = "<prefix><id>/set", renvoie true et l'id (non terminé par \0).
static bool matchSetTopic(const char *topic, int topicLen, const String &prefix,
                          const char *&id, size_t &idLen)
{
    size_t prefixLen = prefix.length();
    if ((size_t)topicLen <= prefixLen + SET_SUFFIX_LEN ||
        strncmp(topic, prefix.c_str(), prefixLen) != 0 ||
        strncmp(topic + topicLen - SET_SUFFIX_LEN, SET_SUFFIX, SET_SUFFIX_LEN) != 0)
        return false;

    id = topic + prefixLen;
    idLen = topicLen - prefixLen - SET_SUFFIX_LEN;
    return true;
}

// Reçoit une commande (lampe ou alarme) et la met en file pour loop().
static void handleIncoming(const char *topic, int topicLen, const char *data, int dataLen)
{
    const char *id;
    size_t idLen;
    CloudRequest request;
    request.command = parseLightCommand(data, dataLen);

    if (matchSetTopic(topic, topicLen, topicLightPrefix, id, idLen))
    {
        request.target = RequestTarget::Light;
        request.index = findLight(id, idLen);
    }
    else if (matchSetTopic(topic, topicLen, topicAlarmPrefix, id, idLen))
    {
        request.target = RequestTarget::Alarm;
        request.index = findAlarmZone(id, idLen);
    }
    else
        return;

    if (request.index < 0 || request.command == LightCommand::None)
    {
        Serial.println("MQTT : commande ignorée (cible ou action inconnue).");
        return;
    }
    xQueueSend(requestQueue, &request, 0);
}

// Appelé dans la tâche du client MQTT, pas dans loop() :
// on ne touche pas au matériel ici, on transmet via une file / des drapeaux.
static void onMqttEvent(void *, esp_event_base_t, int32_t eventId, void *eventData)
{
    esp_mqtt_event_handle_t event = static_cast<esp_mqtt_event_handle_t>(eventData);

    switch (static_cast<esp_mqtt_event_id_t>(eventId))
    {
    case MQTT_EVENT_CONNECTED:
        connected = true;
        connectedEvent = true;
        esp_mqtt_client_subscribe(client, topicLightFilter.c_str(), 1);
        esp_mqtt_client_subscribe(client, topicAlarmFilter.c_str(), 1);
        esp_mqtt_client_enqueue(client, topicOnline.c_str(), "online", 0, 1, 1, true);
        Serial.println("MQTT : connecté au broker.");
        break;

    case MQTT_EVENT_DISCONNECTED:
        if (connected)
            Serial.println("MQTT : déconnecté, nouvelle tentative automatique...");
        connected = false;
        break;

    case MQTT_EVENT_DATA:
        handleIncoming(event->topic, event->topic_len, event->data, event->data_len);
        break;

    case MQTT_EVENT_ERROR:
        Serial.println("MQTT : erreur (vérifier hôte, identifiants, accès Internet).");
        break;

    default:
        break;
    }
}

void mqttBegin()
{
    if (!mqttIsEnabled())
    {
        Serial.println("MQTT : désactivé (MQTT_HOST vide dans secrets.h).");
        return;
    }

    String base = MQTT_BASE_TOPIC;
    topicStatus = base + "/status";
    topicOnline = base + "/online";
    topicLightPrefix = base + "/light/";
    topicLightFilter = topicLightPrefix + "+/set";
    topicAlarmPrefix = base + "/alarm/";
    topicAlarmFilter = topicAlarmPrefix + "+/set";
    topicAlarmEvent = topicAlarmPrefix + "event";
    topicHistory = base + "/history";

    // Identifiant unique : hostname + fin de l'adresse MAC
    uint64_t mac = ESP.getEfuseMac();
    char suffix[7];
    snprintf(suffix, sizeof(suffix), "%06llx", (unsigned long long)(mac >> 24) & 0xFFFFFF);
    clientId = String(HOSTNAME) + "-" + suffix;

    requestQueue = xQueueCreate(16, sizeof(CloudRequest));

    esp_mqtt_client_config_t config = {};
    config.broker.address.hostname = MQTT_HOST;
    config.broker.address.port = MQTT_PORT;
    config.broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
    config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    config.credentials.client_id = clientId.c_str();
    config.credentials.username = MQTT_USER;
    config.credentials.authentication.password = MQTT_PASSWORD;
    config.session.keepalive = 30;
    config.session.last_will.topic = topicOnline.c_str();
    config.session.last_will.msg = "offline";
    config.session.last_will.qos = 1;
    config.session.last_will.retain = 1;
    config.buffer.size = 4096; // l'état des 12 lampes dépasse le tampon par défaut (1 Ko)

    client = esp_mqtt_client_init(&config);
    if (client == nullptr)
    {
        Serial.println("MQTT : initialisation impossible.");
        return;
    }
    esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, onMqttEvent, nullptr);
    esp_mqtt_client_start(client);
    Serial.printf("MQTT : connexion à %s:%d (topic %s)...\n", MQTT_HOST, MQTT_PORT, MQTT_BASE_TOPIC);
}

bool mqttIsEnabled()
{
    return strlen(MQTT_HOST) > 0;
}

bool mqttIsConnected()
{
    return connected;
}

bool mqttTakeConnectedEvent()
{
    if (!connectedEvent)
        return false;
    connectedEvent = false;
    return true;
}

bool mqttTakeRequest(CloudRequest &request)
{
    return requestQueue != nullptr && xQueueReceive(requestQueue, &request, 0) == pdTRUE;
}

void mqttPublishStatus(const String &json)
{
    if (client == nullptr || !connected)
        return;
    // enqueue : non bloquant pour loop(), envoyé par la tâche MQTT
    esp_mqtt_client_enqueue(client, topicStatus.c_str(), json.c_str(), json.length(), 1, 1, true);
}

bool mqttPublishHistory(const String &json)
{
    if (client == nullptr || !connected)
        return false;
    return esp_mqtt_client_enqueue(client, topicHistory.c_str(), json.c_str(), json.length(), 1, 1, true) >= 0;
}

void mqttPublishAlarmEvent()
{
    if (client == nullptr || !connected)
        return;
    esp_mqtt_client_enqueue(client, topicAlarmEvent.c_str(), "alarm", 0, 1, 0, true);
}
