#include "movement_dns.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t query[] = {
    0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0,
    5, 'p', 'r', 'o', 'b', 'e', 7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 0,
    0, 1, 0, 1,
};

int main(void)
{
    const uint8_t ip[] = {192, 168, 4, 1};
    uint32_t address;
    memcpy(&address, ip, sizeof(address));

    uint8_t packet[MOVEMENT_DNS_MAX_SIZE + 1] = {0};
    memcpy(packet, query, sizeof(query));
    packet[11] = 1; // EDNS OPT record after the question.
    const uint8_t opt[] = {0, 0, 41, 4, 208, 0, 0, 0, 0, 0, 0};
    memcpy(packet + sizeof(query), opt, sizeof(opt));
    size_t size = movement_dns_reply(packet, sizeof(query) + sizeof(opt), sizeof(packet), address);
    const uint8_t reply_header[] = {0x12, 0x34, 0x85, 0, 0, 1, 0, 1, 0, 0, 0, 0};
    const uint8_t answer[] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4, 192, 168, 4, 1};
    assert(size == sizeof(query) + sizeof(answer));
    assert(memcmp(packet, reply_header, sizeof(reply_header)) == 0);
    assert(memcmp(packet + sizeof(reply_header), query + sizeof(reply_header),
                  sizeof(query) - sizeof(reply_header)) == 0);
    assert(memcmp(packet + sizeof(query), answer, sizeof(answer)) == 0);

    const uint8_t other_types[] = {28, 65}; // AAAA and HTTPS probes.
    for (size_t i = 0; i < sizeof(other_types); ++i) {
        memcpy(packet, query, sizeof(query));
        packet[sizeof(query) - 3] = other_types[i];
        assert(movement_dns_reply(packet, sizeof(query), sizeof(packet), address) == sizeof(query));
        assert(packet[7] == 0);
    }

    memcpy(packet, query, sizeof(query));
    for (size_t i = 0; i < sizeof(query); ++i) {
        assert(movement_dns_reply(packet, i, sizeof(packet), address) == 0);
    }
    assert(movement_dns_reply(packet, sizeof(packet), sizeof(packet), address) == 0);
    assert(movement_dns_reply(packet, sizeof(query), sizeof(query), address) == 0);
    memcpy(packet, query, sizeof(query));
    packet[12] = 0xc0; // Reject compressed questions.
    assert(movement_dns_reply(packet, sizeof(query), sizeof(packet), address) == 0);
    packet[12] = 5;
    packet[5] = 2;
    assert(movement_dns_reply(packet, sizeof(query), sizeof(packet), address) == 0);

    puts("Movement captive DNS: PASS");
    return 0;
}
