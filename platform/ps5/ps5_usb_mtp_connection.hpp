#pragma once

#include "mtp_explorer/mtp_wire_session.hpp"
#include "ps5_usb_mtp_device.h"

#include <stdint.h>

struct Ps5UsbMtpConnection {
    Ps5UsbMtpDevice device;
    mtp_explorer::MtpWireSession session;
    uint8_t connected;
};

// Caller must zero-initialize Ps5UsbMtpConnection before its first use.
// Opens the first compatible device, prepares bulk endpoints, then opens the
// MTP protocol session. bus_count/max_unit bound the /dev/ugen scan.
int ps5_usb_mtp_connection_open(Ps5UsbMtpConnection* connection,
                                uint8_t bus_count, uint8_t max_unit,
                                uint32_t bulk_buffer_capacity,
                                uint32_t max_container_size);

// Attempts CloseSession when safe, then always releases USB resources.
// Returns an errno-style error if the protocol close failed.
int ps5_usb_mtp_connection_close(Ps5UsbMtpConnection* connection);

// Permanently invalidates the MTP session and releases USB resources after detach.
void ps5_usb_mtp_connection_lost(Ps5UsbMtpConnection* connection);
