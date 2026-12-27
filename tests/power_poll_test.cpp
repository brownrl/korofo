#include "../main/power_poll.h"

using namespace KoRoFoPower;
static_assert(poll_due(0, -1, battery_interval_us));
static_assert(!poll_due(59999999, 0, battery_interval_us));
static_assert(poll_due(60000000, 0, battery_interval_us));
static_assert(!poll_due(1999999, 0, usb_interval_us));
static_assert(poll_due(2000000, 0, usb_interval_us));

int main() {}
