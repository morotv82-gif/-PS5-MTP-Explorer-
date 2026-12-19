#include "ps5_usb_mtp_connection.hpp"

#include <errno.h>

namespace {

constexpr uint16_t kMtpBulkTimeoutMs = 5000;

int wire_bulk_read(void* context, uint8_t* buffer, uint32_t capacity,
                   uint32_t* transferred) {
    return ps5_usb_mtp_bulk_read(context, buffer, capacity,
                                 kMtpBulkTimeoutMs, transferred);
}

int wire_bulk_write(void* context, const uint8_t* buffer, uint32_t size,
                    uint32_t* transferred) {
    return ps5_usb_mtp_bulk_write(context, buffer, size,
                                  kMtpBulkTimeoutMs, transferred);
}

int to_errno(const mtp_explorer::MtpWireStatus& status) {
    if (status.system_error) return status.system_error;
    switch (status.error) {
    case mtp_explorer::MtpWireError::None: return 0;
    case mtp_explorer::MtpWireError::InvalidArgument: return EINVAL;
    case mtp_explorer::MtpWireError::NotConnected: return ENODEV;
    case mtp_explorer::MtpWireError::Cancelled: return EINTR;
    case mtp_explorer::MtpWireError::IoError:
    case mtp_explorer::MtpWireError::ProtocolError:
    case mtp_explorer::MtpWireError::SinkError:
    case mtp_explorer::MtpWireError::SourceError:
    default: return EIO;
    }
}

void reset_connection(Ps5UsbMtpConnection* connection) {
    *connection = {};
    connection->device.fd = -1;
    connection->device.bulk.fd = -1;
}

} // namespace

int ps5_usb_mtp_connection_open(Ps5UsbMtpConnection* connection,
                                uint8_t bus_count, uint8_t max_unit,
                                uint32_t bulk_buffer_capacity,
                                uint32_t max_container_size) {
    if (!connection) return EINVAL;
    if (connection->connected) {
        // A failed bulk transaction poisons the MTP channel. Tear down the
        // stale USB ownership before scanning for a fresh device instance;
        // never attempt to reuse the old endpoint pipes or session state.
        if (!connection->session.poisoned && !connection->device.bulk.poisoned)
            return EBUSY;
        ps5_usb_mtp_connection_lost(connection);
    }
    reset_connection(connection);

    const int device_error = ps5_usb_mtp_open_first(
        &connection->device, bus_count, max_unit, bulk_buffer_capacity);
    if (device_error) return device_error;

    const mtp_explorer::MtpWireTransport transport{
        &connection->device, wire_bulk_write, wire_bulk_read
    };
    mtp_explorer::mtp_wire_session_init(
        &connection->session, transport, max_container_size);
    const mtp_explorer::MtpWireStatus status =
        mtp_explorer::mtp_wire_session_open(&connection->session);
    if (!status.ok()) {
        const int error = to_errno(status);
        ps5_usb_mtp_close(&connection->device);
        connection->session.is_open = 0;
        connection->session.poisoned = 1;
        return error;
    }
    connection->connected = 1;
    return 0;
}

int ps5_usb_mtp_connection_close(Ps5UsbMtpConnection* connection) {
    if (!connection) return EINVAL;
    int error = 0;
    if (connection->connected && connection->session.is_open &&
        !connection->session.poisoned) {
        const mtp_explorer::MtpWireStatus status =
            mtp_explorer::mtp_wire_session_close(&connection->session);
        if (!status.ok()) error = to_errno(status);
    }
    if (error) mtp_explorer::mtp_wire_session_transport_lost(&connection->session);
    if (connection->connected) ps5_usb_mtp_close(&connection->device);
    reset_connection(connection);
    return error;
}

void ps5_usb_mtp_connection_lost(Ps5UsbMtpConnection* connection) {
    if (!connection) return;
    if (connection->connected) {
        mtp_explorer::mtp_wire_session_transport_lost(&connection->session);
        ps5_usb_mtp_close(&connection->device);
    }
    reset_connection(connection);
}
