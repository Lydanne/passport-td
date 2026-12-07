#pragma once

#include <stddef.h>
#include <stdint.h>

enum { MOVEMENT_DNS_MAX_SIZE = 512 };

// Reply in place to a single-question IPv4 captive-portal lookup. The address
// is in network byte order. Return zero for an unsupported or malformed packet.
size_t movement_dns_reply(uint8_t *packet, size_t size, size_t capacity, uint32_t address);
