#include "../main/frontlight_levels.h"

#include <cassert>

int main()
{
    FrontlightLevels levels;
    assert(levels.percent() == 0);
    // Bounce and a short tap do not advance the level.
    assert(!levels.sample(true));
    assert(!levels.sample(false));
    assert(!levels.sample(true));
    assert(!levels.sample(true));
    assert(levels.sample(true) && levels.percent() == 33);
    // Holding the button does not repeat.
    for (int i = 0; i < 10; ++i) assert(!levels.sample(true));
    const unsigned expected[] = {66, 100, 0, 33};
    for (unsigned percent : expected) {
        for (int i = 0; i < 3; ++i) assert(!levels.sample(false));
        assert(!levels.sample(true));
        assert(!levels.sample(true));
        assert(levels.sample(true) && levels.percent() == percent);
    }
}
