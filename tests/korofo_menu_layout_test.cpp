#include "../main/menu_layout.h"
#include <cassert>

int main()
{
    using namespace KoRoFoMenu;
    assert(save.contains(24, 136) && save.contains(263, 235));
    assert(!save.contains(264, 205) && !save.contains(24, 236));
    assert(reset.contains(276, 136) && reset.contains(515, 235));
    assert(!reset.contains(270, 180) && !save.contains(270, 180));
    assert(save.y == reset.y && save.w == reset.w && menu_divider_y > save.y + save.h);
    assert(komoot.contains(270, 350) && menu_divider_y < komoot.y);
    assert(komoot.y + komoot.h < route_top_y && route_top_y < route_bottom_y);
    assert(back.contains(80, 890) && previous.contains(270, 890) && next.contains(450, 890));
    assert(back.y + back.h <= 960 - bar && previous.y + previous.h <= 960 - bar && next.y + next.h <= 960 - bar);
    assert(!back.contains(160, 890) && !previous.contains(160, 890));
    assert(flip.contains(24, 590) && flip.contains(263, 679));
    assert(remove.contains(276, 590) && remove.contains(515, 679));
    assert(flip.y == remove.y && flip.w == remove.w && !flip.contains(270, 620) && !remove.contains(270, 620));
    for (unsigned i = 0; i < 5; ++i) {
        auto arrow = route_arrow(i);
        assert(arrow.contains(480, 150 + i * 140));
        assert(!arrow.contains(440, 150 + i * 140));
        assert(!arrow.contains(480, 210 + i * 140));
        assert(!back.contains(480, 150 + i * 140) && !next.contains(480, 150 + i * 140));
    }
    assert(retry.contains(270, 630) && !next.contains(270, 630));
}
