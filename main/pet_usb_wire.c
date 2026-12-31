#include "pet_usb_wire.h"

#include <string.h>

/* All multibyte fields are little-endian, including the payload CRC. */
uint32_t usb_u32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

uint32_t usb_crc(const uint8_t *data, size_t length)
{
    uint32_t crc = ~0u;
    while (length--) {
        crc ^= *data++;
        for (int i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1u));
        }
    }
    return ~crc;
}

void usb_wire_header(uint8_t *header, const char magic[4], const uint8_t *data, size_t length)
{
    memcpy(header, magic, 4);
    header[4] = length & 255;
    header[5] = (length >> 8) & 255;
    uint32_t crc = usb_crc(data, length);
    for (int i = 0; i < 4; i++) {
        header[6 + i] = (crc >> (8 * i)) & 255;
    }
}

void usb_wire_reset(usb_wire_t *frame)
{
    frame->head = 0;
    frame->used = 0;
    frame->length = 0;
}

bool usb_wire_byte(usb_wire_t *frame, uint8_t byte)
{
    static const char magic[] = "MD8!";
    if (frame->head < sizeof(magic) - 1) {
        if (byte == (uint8_t)magic[frame->head]) {
            frame->header[frame->head++] = byte;
        } else {
            /* A mismatch can still start a new frame. */
            frame->head = (byte == 'M');
            if (frame->head) {
                frame->header[0] = byte;
            }
        }
        return false;
    }

    if (frame->head < USB_WIRE_HEADER) {
        frame->header[frame->head++] = byte;
        if (frame->head == USB_WIRE_HEADER) {
            frame->length = (size_t)frame->header[4] | (size_t)frame->header[5] << 8;
            if (frame->length < 38 || frame->length > USB_WIRE_MAX) {
                usb_wire_reset(frame);
            }
        }
        return false;
    }

    frame->data[frame->used++] = byte;
    if (frame->used < frame->length) {
        return false;
    }
    if (usb_crc(frame->data, frame->length) != usb_u32(frame->header + 6)) {
        usb_wire_reset(frame);
        return false;
    }
    return true;
}
