#include "mtp_explorer/mtp_usb_descriptor.hpp"
#include "mtp_explorer/mtp_usb_descriptor_raw.h"

namespace mtp_explorer {

Status find_mtp_usb_interface(const std::uint8_t* data, std::size_t size,
                              MtpUsbInterface& output) {
    output = {};
    MtpUsbInterfaceRaw raw{};
    const int result = mtp_usb_find_interface_raw(data, size, &raw);
    if (result == MTP_USB_DESCRIPTOR_INVALID_ARGUMENT)
        return Status::failure(ErrorCode::InvalidArgument,
                               "USB configuration descriptor is missing or truncated");
    if (result == MTP_USB_DESCRIPTOR_MALFORMED)
        return Status::failure(ErrorCode::ProtocolError,
                               "USB configuration descriptor is malformed");
    if (result != MTP_USB_DESCRIPTOR_OK)
        return Status::failure(ErrorCode::NotConnected,
                               "No complete PTP/MTP bulk interface found");

    output.configuration_value = raw.configuration_value;
    output.interface_number = raw.interface_number;
    output.interface_index = raw.interface_index;
    output.alternate_setting = raw.alternate_setting;
    output.bulk_in_endpoint = raw.bulk_in_endpoint;
    output.bulk_out_endpoint = raw.bulk_out_endpoint;
    output.bulk_in_max_packet_size = raw.bulk_in_max_packet_size;
    output.bulk_out_max_packet_size = raw.bulk_out_max_packet_size;
    return Status::success();
}

} // namespace mtp_explorer
