#include "itf.h"

measurement_msg_t measurement_msg = {
    .header = {
        .src    = 0x01A4,
        .dst    = 0x02F8,
        .seq    = 42,
        .ttl    = 5,
        .msg_id = MEASUREMENTS
    },
    .payload = {
        .battery  = 3780,
        .temp     = 245,
        .humidity = 512,
        .fire     = 0,
        .smoke    = 14,
        .sound    = 75,
        .shots    = 1,
        .saw      = 0
    }
};

localization_msg_t localization_msg = {
    .header = {
        .src    = 0x03B1,
        .dst    = 0xFFFF,
        .seq    = 109,
        .ttl    = 3,
        .msg_id = LOCALIZATION
    },
    .payload = {
        .lat  = 522297000,
        .lon  = 210122000,
        .alt  = 100,
        .sats = 9,
        .hdop = 12
    }
};