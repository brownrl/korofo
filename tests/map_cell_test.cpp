#include "../main/map_cell.h"

#include <cassert>
#include <cstring>
#include <limits>

int main()
{
    struct Example {
        double latitude;
        double longitude;
        const char *cell;
    };
    const Example examples[] = {
        {50.8503, 4.3517, "871fa4418ffffff"},
        {51.2367, 4.4183, "871fa4c5dffffff"},
        {0, 180, "877eb5722ffffff"},
        {0, -180, "877eb5722ffffff"},
        {90, 0, "870326233ffffff"},
        {-90, 0, "87f29380effffff"},
        {-33.86, 151.2, "87be0e35cffffff"},
    };
    char cell[20];
    for (const Example &example : examples) {
        assert(map_cell_at(example.latitude, example.longitude, cell, sizeof(cell)));
        assert(std::strcmp(cell, example.cell) == 0);
    }
    assert(!map_cell_at(91, 0, cell, sizeof(cell)));
    assert(!map_cell_at(0, -181, cell, sizeof(cell)));
    assert(!map_cell_at(std::numeric_limits<double>::quiet_NaN(), 0, cell, sizeof(cell)));
    assert(!map_cell_at(0, 0, cell, 8));
}
