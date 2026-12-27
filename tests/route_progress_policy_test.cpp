#include "../main/route_progress_policy.h"

using namespace KoRoFoRouteProgress;
static_assert(!check_due(9999999, 0, false, true, true, true));
static_assert(check_due(10000000, 0, false, true, true, true));
static_assert(!check_due(20000000, 0, false, true, true, false));
static_assert(check_due(100, 0, true, true, true, true));
static_assert(check_due(100, 0, false, false, true, false));
static_assert(check_due(100, 0, false, true, false, true));
static_assert(!check_due(20000000, 0, false, false, false, false));

int main() {}
