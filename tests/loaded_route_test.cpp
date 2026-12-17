#include "../main/loaded_route.cpp"
#include <cassert>
#include <cstdlib>
#include <cstring>

static KomootDownload make_download(const char *id)
{
    KomootDownload d = {};
    std::strcpy(d.route.id, id);
    d.size = 6;
    d.gpx = static_cast<char *>(std::malloc(d.size + 1));
    assert(d.gpx);
    std::strcpy(d.gpx, "<gpx/>");
    return d;
}

int main()
{
    assert(!loaded_route() && !loaded_route_toggle_flip());
    KomootDownload first = make_download("123");
    assert(loaded_route_set(first));
    assert(!first.gpx && loaded_route() && !std::strcmp(loaded_route()->route.id, "123"));
    assert(!loaded_route()->flipped);
    assert(loaded_route_toggle_flip() && loaded_route()->flipped);
    KomootDownload failed = {};
    std::strcpy(failed.error, "Download failed");
    assert(!loaded_route_set(failed));
    assert(!std::strcmp(loaded_route()->route.id, "123"));
    assert(loaded_route()->flipped);
    assert(loaded_route_toggle_flip() && !loaded_route()->flipped);
    assert(loaded_route_toggle_flip() && loaded_route()->flipped);
    KomootDownload second = make_download("456");
    assert(loaded_route_set(second));
    assert(!second.gpx && !std::strcmp(loaded_route()->route.id, "456"));
    assert(!loaded_route()->flipped);
    loaded_route_clear();
    loaded_route_clear();
    assert(!loaded_route());
}
