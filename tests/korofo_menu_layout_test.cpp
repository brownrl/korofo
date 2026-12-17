#include "../main/menu_layout.h"
#include <cassert>

int main()
{
    using namespace KoRoFoMenu;
    assert(save.contains(24, 106) && save.contains(515, 205));
    assert(!save.contains(516, 205) && !save.contains(24, 206));
    assert(reset.contains(270, 276) && !save.contains(270, 276));
    assert(komoot.contains(270, 416) && !reset.contains(270, 416));
    assert(back.contains(80, 890) && previous.contains(270, 890) && next.contains(450, 890));
    assert(!back.contains(160, 890) && !previous.contains(160, 890));
    assert(retry.contains(270, 630) && !next.contains(270, 630));
}
