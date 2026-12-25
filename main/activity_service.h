#pragma once

#include "activity_store.h"

struct ActivityStatus {
    double distance_metres;
    bool can_save, busy, ready;
};

bool activity_start(const char *sport, const char *name);
bool activity_submit_fix(const ActivityFix &fix);
bool activity_request_save();
bool activity_request_reset();
ActivityStatus activity_status();
void activity_upload_result(bool success, const char *message);
// Drain pending records, preserve the final display values, and clear the active journal.
bool activity_stop_and_reset(ActivityStatus &final_status);
