#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define USB_WIRE_MAX 11300
#define USB_WIRE_HEADER 10

typedef struct {
    uint8_t header[USB_WIRE_HEADER];
    uint8_t data[USB_WIRE_MAX];
    size_t head;
    size_t used;
    size_t length;
} usb_wire_t;

uint32_t usb_crc(const uint8_t *data, size_t length);
void usb_wire_reset(usb_wire_t *frame);
/* On success consume the payload, then reset before feeding the next frame. */
bool usb_wire_byte(usb_wire_t *frame, uint8_t byte);
void usb_wire_header(uint8_t *header, const char magic[4], const uint8_t *data, size_t length);
uint32_t usb_u32(const uint8_t *bytes);
