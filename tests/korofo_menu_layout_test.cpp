#include "../main/menu_layout.h"
#include <cassert>

int main()
{
    using namespace KoRoFoMenu;
    static_assert(!power_off_locked(false, false));
    static_assert(power_off_locked(true, false));
    static_assert(power_off_locked(false, true));
    static_assert(power_off_locked(true, true));
    assert(save.contains(24, 136) && save.contains(263, 235));
    assert(!save.contains(264, 205) && !save.contains(24, 236));
    assert(reset.contains(276, 136) && reset.contains(515, 235));
    assert(!reset.contains(270, 180) && !save.contains(270, 180));
    assert(save.y == reset.y && save.w == reset.w && menu_divider_y > save.y + save.h);
    assert(komoot.contains(270, 350) && menu_divider_y < komoot.y);
    assert(komoot.y + komoot.h < route_top_y && route_top_y < route_bottom_y);
    assert(back.contains(80, 840) && previous.contains(270, 840) && next.contains(450, 840));
    assert(back.y + back.h <= 960 - bar && previous.y + previous.h <= 960 - bar && next.y + next.h <= 960 - bar);
    assert(!back.contains(160, 840) && !previous.contains(160, 840));
    assert(flip.contains(24, 590) && flip.contains(263, 679));
    assert(KoRoFoMenu::remove.contains(276, 590) && KoRoFoMenu::remove.contains(515, 679));
    assert(flip.y == KoRoFoMenu::remove.y && flip.w == KoRoFoMenu::remove.w &&
           !flip.contains(270, 620) && !KoRoFoMenu::remove.contains(270, 620));
    assert(power_off.contains(24, 750) && power_off.contains(515, 829));
    assert(!power_off.contains(24, 830) && power_off.y > flip.y + flip.h && power_off.y + power_off.h < 960 - bar);
    for (unsigned i = 0; i < 5; ++i) {
        auto arrow = route_arrow(i);
        assert(arrow.contains(480, 150 + i * 140));
        assert(!arrow.contains(440, 150 + i * 140));
        assert(!arrow.contains(480, 210 + i * 140));
        assert(!back.contains(480, 150 + i * 140) && !next.contains(480, 150 + i * 140));
    }
    assert(retry.contains(270, 630) && !next.contains(270, 630));
}
