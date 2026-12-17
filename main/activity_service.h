#pragma once

#include "activity_store.h"

struct ActivityStatus {
    double distance_metres;
    bool can_save, busy, ready;
    char message[80];
};

bool activity_start(const char *sport);
bool activity_submit_fix(const ActivityFix &fix);
bool activity_request_save();
bool activity_request_reset();
ActivityStatus activity_status();
void activity_upload_result(bool success, const char *message);
