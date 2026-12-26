#include "../main/gps_course.h"
#include <cassert>

int main()
{
    double course = -1;
    assert(gps_course_from_rmc(true, "5.4", "90.0", course) && course == 90);
    assert(gps_course_from_rmc(true, "3.0", "360", course) && course == 0);
    assert(!gps_course_from_rmc(false, "5.4", "90", course));
    assert(!gps_course_from_rmc(true, "2.9", "90", course));
    assert(!gps_course_from_rmc(true, "5.4", "", course));
    assert(!gps_course_from_rmc(true, "5.4", "361", course));
    assert(!gps_course_from_rmc(true, "nan", "90", course));
    assert(!gps_course_from_rmc(true, "5.4", "90junk", course));
}
