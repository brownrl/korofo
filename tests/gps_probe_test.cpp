#include "../main/gps_probe.h"
#include <cassert>

int main()
{
    const char *valid = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";
    assert(gps_nmea_checksum_valid(valid));
    assert(!gps_nmea_checksum_valid("$GPGGA,123519*47"));
    assert(!gps_nmea_checksum_valid("$GPGGA,123519*ZZ"));
    assert(!gps_nmea_checksum_valid("$GPGGA,123519*"));
    assert(!gps_nmea_checksum_valid(nullptr));

    GpsBaudProbe probe(100);
    assert(probe.baud == 38400);
    assert(!probe.advance(5000099));
    assert(probe.advance(5000100) && probe.baud == 9600);
    assert(probe.advance(10000100) && probe.baud == 38400);
    assert(probe.advance(15000100) && probe.baud == 9600);
    probe.locked = true;
    assert(!probe.advance(100000000) && probe.baud == 9600);
}
