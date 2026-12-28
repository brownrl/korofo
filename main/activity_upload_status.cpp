#include "activity_upload_status.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace {
bool sidecar_path(const char *gpx, const char *extension, char *out, size_t capacity)
{
    if (!gpx) return false;
    const char *dot = strrchr(gpx, '.');
    const char *slash = strrchr(gpx, '/');
    if (!dot || (slash && dot < slash) || strcmp(dot, ".gpx")) return false;
    size_t stem = static_cast<size_t>(dot - gpx);
    if (stem + strlen(extension) + 1 > capacity) return false;
    memcpy(out, gpx, stem);
    strcpy(out + stem, extension);
    return true;
}

bool write_sidecar(const char *path, const char *message, const char *detail)
{
    char temporary[272];
    int n = snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    if (n < 0 || static_cast<size_t>(n) >= sizeof(temporary)) return false;
    FILE *file = fopen(temporary, "wb");
    if (!file) return false;
    bool ok = fprintf(file, "%s\n", message ? message : "") >= 0;
    if (ok && detail && *detail) ok = fprintf(file, "%s\n", detail) >= 0;
    if (fflush(file) != 0) ok = false;
    if (fclose(file) != 0) ok = false;
    if (ok && rename(temporary, path) != 0) {
        // FatFs may refuse to replace an existing destination.
        if (errno == EEXIST && remove(path) == 0) ok = rename(temporary, path) == 0;
        else ok = false;
    }
    if (!ok) remove(temporary);
    return ok;
}
}

bool activity_write_upload_status(const char *gpx_path, bool uploaded, bool success,
                                  const char *message, const char *detail)
{
    char uploaded_path[256], error_path[256];
    if (!sidecar_path(gpx_path, ".uploaded", uploaded_path, sizeof(uploaded_path)) ||
        !sidecar_path(gpx_path, ".error", error_path, sizeof(error_path))) return false;
    bool ok = true;
    if (uploaded) ok = write_sidecar(uploaded_path, message, detail);
    if (!success) {
        if (!write_sidecar(error_path, message, detail)) ok = false;
    } else if (ok) {
        // A later successful attempt supersedes an earlier failure.
        remove(error_path);
    }
    return ok;
}
