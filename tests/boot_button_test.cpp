#include "../main/boot_button.h"

#include <cassert>

int main()
{
    BootButton button;
    // A held BOOT at application startup must not request a clean.
    for (int i = 0; i < 10; ++i) assert(!button.sample(true));
    for (int i = 0; i < 3; ++i) assert(!button.sample(false));
    // Ignore bounce and short pulses.
    assert(!button.sample(true));
    assert(!button.sample(false));
    assert(!button.sample(true));
    assert(!button.sample(true));
    assert(button.sample(true));
    for (int i = 0; i < 10; ++i) assert(!button.sample(true));
    for (int i = 0; i < 3; ++i) assert(!button.sample(false));
    assert(!button.sample(true));
    assert(!button.sample(true));
    assert(button.sample(true));
}
