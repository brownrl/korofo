#pragma once

// Write a sidecar beside the saved GPX. A verified upload can also have an
// error, for example if its requested privacy setting could not be applied.
bool activity_write_upload_status(const char *gpx_path, bool uploaded, bool success,
                                  const char *message, const char *detail);
