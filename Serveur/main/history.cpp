#include "history.h"
#include "alarm_link.h"

#include <Preferences.h>
#include <time.h>

// Les chutes peuvent arriver en rafale : on regroupe leurs sauvegardes
// (la mémoire flash s'use à force d'écritures). Les déclenchements sont
// sauvegardés tout de suite.
#define HISTORY_SAVE_DELAY_MS 60000
#define HISTORY_MAGIC 0x48495301 // "HIS" + version du format

struct AlarmEntry
{
    uint32_t time;
    int8_t zone;
};

struct DropEntry
{
    uint32_t time;
    int8_t zone;
    uint16_t durationMs;
    uint16_t minValue;
    uint16_t count;
};

// Listes du plus récent (indice 0) au plus ancien.
struct HistoryStore
{
    uint32_t magic;
    uint8_t alarmCount;
    uint8_t dropCount;
    AlarmEntry alarms[HISTORY_MAX_ALARMS];
    DropEntry drops[HISTORY_MAX_DROPS];
};

static HistoryStore store;
static uint32_t version = 0;
static bool changed = false;
static bool dirty = false;
static unsigned long dirtySince = 0;

static void save()
{
    Preferences prefs;
    if (prefs.begin("history", false))
    {
        prefs.putBytes("data", &store, sizeof(store));
        prefs.end();
    }
    dirty = false;
}

// Heure actuelle, ou 0 si elle n'a pas encore été reçue d'Internet.
static uint32_t nowOrZero()
{
    time_t now = time(nullptr);
    return now > 1700000000 ? (uint32_t)now : 0; // 1700000000 = novembre 2023
}

static void touched()
{
    version++;
    changed = true;
}

void historyBegin()
{
    memset(&store, 0, sizeof(store));
    Preferences prefs;
    if (prefs.begin("history", true))
    {
        HistoryStore saved;
        if (prefs.getBytes("data", &saved, sizeof(saved)) == sizeof(saved) &&
            saved.magic == HISTORY_MAGIC &&
            saved.alarmCount <= HISTORY_MAX_ALARMS && saved.dropCount <= HISTORY_MAX_DROPS)
            store = saved;
        prefs.end();
    }
    store.magic = HISTORY_MAGIC;
    Serial.printf("Historique : %u déclenchement(s), %u chute(s) enregistrés.\n",
                  store.alarmCount, store.dropCount);
}

void historyLoop()
{
    if (dirty && millis() - dirtySince > HISTORY_SAVE_DELAY_MS)
        save();
}

void historyAddAlarm(int zone)
{
    memmove(&store.alarms[1], &store.alarms[0], sizeof(AlarmEntry) * (HISTORY_MAX_ALARMS - 1));
    store.alarms[0] = {nowOrZero(), (int8_t)zone};
    if (store.alarmCount < HISTORY_MAX_ALARMS)
        store.alarmCount++;
    touched();
    save(); // un déclenchement ne doit jamais être perdu
}

void historyAddDrop(int zone, uint16_t durationMs, uint16_t minValue, uint16_t count)
{
    memmove(&store.drops[1], &store.drops[0], sizeof(DropEntry) * (HISTORY_MAX_DROPS - 1));
    store.drops[0] = {nowOrZero(), (int8_t)zone, durationMs, minValue, count};
    if (store.dropCount < HISTORY_MAX_DROPS)
        store.dropCount++;
    touched();
    if (!dirty)
    {
        dirty = true;
        dirtySince = millis();
    }
}

uint32_t historyVersion()
{
    return version;
}

bool historyTakeChanged()
{
    if (!changed)
        return false;
    changed = false;
    return true;
}

static const char *zoneIdOrUnknown(int8_t zone)
{
    return zone < 0 ? "?" : alarmZoneId((AlarmZone)zone);
}

String historyJson()
{
    String json;
    json.reserve(64 + store.alarmCount * 24 + store.dropCount * 40);
    json = "{\"alarms\":[";
    for (uint8_t i = 0; i < store.alarmCount; i++)
    {
        const AlarmEntry &e = store.alarms[i];
        if (i)
            json += ',';
        json += '[';
        json += e.time;
        json += ",\"";
        json += zoneIdOrUnknown(e.zone);
        json += "\"]";
    }
    json += "],\"drops\":[";
    for (uint8_t i = 0; i < store.dropCount; i++)
    {
        const DropEntry &e = store.drops[i];
        if (i)
            json += ',';
        json += '[';
        json += e.time;
        json += ",\"";
        json += zoneIdOrUnknown(e.zone);
        json += "\",";
        json += e.durationMs;
        json += ',';
        json += e.minValue;
        json += ',';
        json += e.count;
        json += ']';
    }
    json += "]}";
    return json;
}
