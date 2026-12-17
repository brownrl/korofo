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

void publish(const ActivityStore &store, const char *message = nullptr, bool done = false)
{
    portENTER_CRITICAL(&lock);
    state.distance_metres = store.distance_metres();
    state.can_save = state.ready && !state.busy && store.can_save();
    if (message) snprintf(state.message, sizeof(state.message), "%s", message);
    if (done) { state.busy = false; state.can_save = state.ready && store.can_save(); }
    portEXIT_CRITICAL(&lock);
}

void worker(void *)
{
    ActivityStore store("/sdcard/ACTIVITIES", activity_sport);
    bool ready = store.open();
    portENTER_CRITICAL(&lock);
    state.ready = ready;
    snprintf(state.message, sizeof(state.message), "%s", ready ? "" : "Activity storage unavailable.");
    portEXIT_CRITICAL(&lock);
    publish(store);
    Command command;
    while (xQueueReceive(commands, &command, portMAX_DELAY) == pdTRUE) {
        if (!ready) continue;
        if (command.kind == Kind::Fix) {
            if (!store.record(command.fix)) {
                ready = false;
                portENTER_CRITICAL(&lock);
                state.ready = false; state.can_save = false; state.busy = false;
                snprintf(state.message, sizeof(state.message), "Recording failed. Check the TF card.");
                portEXIT_CRITICAL(&lock);
            } else publish(store);
        } else if (command.kind == Kind::Reset) {
            bool ok = store.reset();
            publish(store, ok ? "Activity reset." : "Could not reset activity.", true);
        } else {
            std::string path;
            if (!store.save(path)) { publish(store, "Could not save activity.", true); continue; }
            // The GPX is safe on the card before the active journal is cleared.
            bool cleared = store.reset();
            bool queued = komoot_request_upload(path.c_str());
            const char *message = !cleared ? "Saved; could not reset recording." :
                queued ? "Saved on TF card. Uploading to Komoot..." : "Saved on TF card. Komoot unavailable.";
            publish(store, message, true);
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
    snprintf(state.message, sizeof(state.message), "Activity queue is busy.");
    portEXIT_CRITICAL(&lock);
    return false;
}
}

bool activity_start(const char *sport)
{
    snprintf(activity_sport, sizeof(activity_sport), "%s", komoot_sport_valid(sport) ? sport : "mtb");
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
void activity_upload_result(bool, const char *message)
{
    portENTER_CRITICAL(&lock);
    if (!state.busy) snprintf(state.message, sizeof(state.message), "%s", message);
    portEXIT_CRITICAL(&lock);
}
