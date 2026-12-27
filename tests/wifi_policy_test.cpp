#include "../main/wifi_policy.h"

static_assert(KoRoFoWifi::initial_retry_ms == 5000);
static_assert(KoRoFoWifi::next_retry_ms(5000) == 10000);
static_assert(KoRoFoWifi::next_retry_ms(40000) == 80000);
static_assert(KoRoFoWifi::next_retry_ms(80000) == 120000);
static_assert(KoRoFoWifi::next_retry_ms(120000) == 120000);

int main() {}
