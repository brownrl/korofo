#include "../main/map_projection.h"

#include <cassert>
#include <cmath>

int main()
{
    const MapPoint east = project_map_position(0, 0.001, 0, 0);
    assert(std::fabs(east.x - 111.195) < 0.1);
    assert(std::fabs(east.y) < 0.01);

    const MapPoint center = project_map_position(50.95, 4.83, 50.95, 4.83);
    assert(std::fabs(center.x) < 0.01 && std::fabs(center.y) < 0.01);

    const MapPoint dateline = project_map_position(0, -179.999, 0, 179.999);
    assert(std::fabs(dateline.x - 222.39) < 0.1);
    assert(std::fabs(dateline.y) < 0.01);
}
