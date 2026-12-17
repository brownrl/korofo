#include "activity_service.h"
#include "komoot_service.h"
#include "komoot_profile.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace {
enum class Kind { Fix, Save, Reset };
struct Command { Kind kind; ActivityFix fix; };
QueueHandle_t commands = nullptr;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
ActivityStatus state = {};
char activity_sport[32] = "mtb";
char activity_name[KOMOOT_ACTIVITY_NAME_SIZE] = "MTB Ride";

void publish(const ActivityStore &store, bool done = false)
{
    portENTER_CRITICAL(&lock);
    state.distance_metres = store.distance_metres();
    state.can_save = state.ready && !state.busy && store.can_save();
    if (done) { state.busy = false; state.can_save = state.ready && store.can_save(); }
    portEXIT_CRITICAL(&lock);
}

void worker(void *)
{
    ActivityStore store("/sdcard/ACTIVITIES", activity_sport, activity_name);
    bool ready = store.open();
    portENTER_CRITICAL(&lock);
    state.ready = ready;
    portEXIT_CRITICAL(&lock);
    if (!ready) puts("KoRoFo activity storage unavailable.");
    publish(store);
    Command command;
    while (xQueueReceive(commands, &command, portMAX_DELAY) == pdTRUE) {
        if (!ready) continue;
        if (command.kind == Kind::Fix) {
            if (!store.record(command.fix)) {
                ready = false;
                portENTER_CRITICAL(&lock);
                state.ready = false; state.can_save = false; state.busy = false;
                portEXIT_CRITICAL(&lock);
                puts("KoRoFo activity recording failed. Check the TF card.");
            } else publish(store);
        } else if (command.kind == Kind::Reset) {
            bool ok = store.reset();
            if (!ok) puts("KoRoFo could not reset activity.");
            publish(store, true);
        } else {
            std::string path;
            if (!store.save(path)) { puts("KoRoFo could not save activity."); publish(store, true); continue; }
            // The GPX is safe on the card before the active journal is cleared.
            bool cleared = store.reset();
            bool queued = komoot_request_upload(path.c_str());
            if (!cleared) puts("KoRoFo saved activity but could not reset recording.");
            if (!queued) puts("KoRoFo saved activity but could not queue Komoot upload.");
            publish(store, true);
        }
    }
}

bool request(Kind kind)
{
    portENTER_CRITICAL(&lock);
    bool allowed = state.ready && !state.busy && (kind != Kind::Save || state.can_save);
    if (allowed) { state.busy = true; state.can_save = false; }
    portEXIT_CRITICAL(&lock);
    if (!allowed) return false;
    Command command = {}; command.kind = kind;
    if (commands && xQueueSend(commands, &command, 0) == pdTRUE) return true;
    portENTER_CRITICAL(&lock);
    state.busy = false;
    state.can_save = state.ready && state.distance_metres > 1000;
    portEXIT_CRITICAL(&lock);
    return false;
}
}

bool activity_start(const char *sport, const char *name)
{
    snprintf(activity_sport, sizeof(activity_sport), "%s", komoot_sport_valid(sport) ? sport : "mtb");
    snprintf(activity_name, sizeof(activity_name), "%s", komoot_activity_name_valid(name) ? name : "MTB Ride");
    commands = xQueueCreate(128, sizeof(Command));
    if (!commands || xTaskCreate(worker, "korofo_activity", 8192, nullptr, 3, nullptr) != pdPASS) {
        if (commands) vQueueDelete(commands);
        commands = nullptr;
        return false;
    }
    return true;
}
bool activity_submit_fix(const ActivityFix &fix)
{
    Command command = {}; command.kind = Kind::Fix; command.fix = fix;
    return commands && xQueueSend(commands, &command, 0) == pdTRUE;
}
bool activity_request_save() { return request(Kind::Save); }
bool activity_request_reset() { return request(Kind::Reset); }
ActivityStatus activity_status()
{
    portENTER_CRITICAL(&lock);
    ActivityStatus result = state;
    portEXIT_CRITICAL(&lock);
    return result;
}
void activity_upload_result(bool success, const char *message)
{
    printf("KoRoFo Komoot upload %s: %s\n", success ? "completed" : "not confirmed", message);
}
