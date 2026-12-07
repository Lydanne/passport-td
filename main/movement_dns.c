#include "movement_dns.h"

#include <stdbool.h>
#include <string.h>

size_t movement_dns_reply(uint8_t *packet, size_t size, size_t capacity, uint32_t address)
{
    enum { header_size = 12, max_name_size = 255, question_tail_size = 4 };
    if (size < header_size || size > capacity || size > MOVEMENT_DNS_MAX_SIZE ||
        (packet[2] & 0xf8) || packet[4] != 0 || packet[5] != 1) {
        return 0;
    }

    size_t end = header_size;
    bool terminated = false;
    while (end < size && end - header_size < max_name_size) {
        uint8_t label_size = packet[end++];
        if (label_size == 0) {
            terminated = true;
            break;
        }
        if (label_size > 63 || label_size > size - end) {
            return 0;
        }
        end += label_size;
    }
    if (!terminated || size - end < question_tail_size) {
        return 0;
    }

    bool ipv4 = packet[end] == 0 && packet[end + 1] == 1 &&
                packet[end + 2] == 0 && packet[end + 3] == 1;
    end += question_tail_size;
    packet[2] = 0x84 | (packet[2] & 1); // Response, authoritative, preserve recursion desired.
    packet[3] = 0;
    memset(packet + 6, 0, 6); // Drop any incoming additional records, including EDNS.
    if (!ipv4) {
        return end; // The portal has no IPv6 address or HTTPS service.
    }

    static const uint8_t answer[] = {
        0xc0, 0x0c, // The name at the start of the question.
        0, 1, 0, 1, // A, IN.
        0, 0, 0, 0, // TTL zero keeps the answer local to this connection.
        0, 4,       // IPv4 address length.
    };
    if (capacity - end < sizeof(answer) + sizeof(address)) {
        return 0;
    }
    packet[7] = 1;
    memcpy(packet + end, answer, sizeof(answer));
    memcpy(packet + end + sizeof(answer), &address, sizeof(address));
    return end + sizeof(answer) + sizeof(address);
}
