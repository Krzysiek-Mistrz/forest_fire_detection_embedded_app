#include "itf.h"

measurement_msg_t measurement_msg = {
    .header = {
        .src    = 0x01A4,
        .dst    = 0x02F8,
        .seq    = 42,
        .TTL    = 5,
        .msg_id = MEASUREMENTS
    },
    .payload = {
        .battery  = 3780,
        .temp     = 245,
        .humidity = 512,
        .fire     = 0,
        .smoke    = 14
    }
};

localization_msg_t localization_msg = {
    .header = {
        .src    = 0x03B1,
        .dst    = 0xFFFF,
        .seq    = 109,
        .TTL    = 3,
        .msg_id = LOCALIZATION
    },
    .payload = {
        .battery  = 4050,
        .temp     = 310,
        .humidity = 385,
        .fire     = 1,
        .smoke    = 188
    }
};