// File: /home/kami/ccsds-guard/src/ccsds/tc_frame.cpp

#include "ccsds_guard/ccsds/tc_frame.hpp"

namespace ccsds_guard::ccsds {

bool TcFrameParser::parse(std::span<const uint8_t> frame,
                          TcPrimaryHeader& out_hdr,
                          uint16_t& out_scid,
                          uint8_t& out_vcid,
                          uint16_t& out_len) noexcept {
    if (frame.size() < MIN_TC_FRAME_LEN) {
        return false;
    }

    out_hdr.flags_scid = read_be<uint16_t>(frame.data());
    out_hdr.vcid_frame_len = read_be<uint16_t>(frame.data() + 2);
    out_hdr.frame_seq_num = frame[4];

    // CCSDS 232.0-B-4 Transfer Frame Version Number (top 2 bits) must be 0
    const uint8_t tfvn = static_cast<uint8_t>((out_hdr.flags_scid >> 14U) & 0x03U);
    if (tfvn != 0U) {
        return false;
    }

    out_scid = static_cast<uint16_t>(out_hdr.flags_scid & 0x03FFU);
    out_vcid = static_cast<uint8_t>((out_hdr.vcid_frame_len >> 10U) & 0x3FU);
    out_len = static_cast<uint16_t>((out_hdr.vcid_frame_len & 0x03FFU) + 1U);

    if (out_len < MIN_TC_FRAME_LEN) {
        return false;
    }

    return (frame.size() >= out_len);
}

uint16_t TcFrameParser::compute_crc16_ccitt(std::span<const uint8_t> data) noexcept {
    uint16_t crc = 0xFFFFU;
    for (uint8_t byte : data) {
        crc ^= static_cast<uint16_t>(static_cast<uint16_t>(byte) << 8U);
        for (int i = 0; i < 8; ++i) {
            if (crc & 0x8000U) {
                crc = static_cast<uint16_t>((crc << 1U) ^ 0x1021U);
            } else {
                crc = static_cast<uint16_t>(crc << 1U);
            }
        }
    }
    return crc;
}

bool TcFrameParser::verify_crc16_fecf(std::span<const uint8_t> frame, uint16_t frame_len) noexcept {
    if (frame_len < MIN_TC_FRAME_LEN || frame.size() < frame_len) {
        return false;
    }
    const size_t body_len = static_cast<size_t>(frame_len) - 2U;
    const uint16_t expected_crc = read_be<uint16_t>(frame.data() + body_len);
    const uint16_t computed_crc = compute_crc16_ccitt(frame.subspan(0, body_len));
    return (expected_crc == computed_crc);
}

bool TcFrameParser::parse_space_packet_133(
    std::span<const uint8_t> packet,
    SpacePacket133Header& out_pkt) noexcept
{
    out_pkt = SpacePacket133Header{};
    if (packet.size() < SPACE_PACKET_HDR_LEN + 1U) {
        return false;
    }

    const uint16_t w0 = read_be<uint16_t>(packet.data());
    const uint16_t w1 = read_be<uint16_t>(packet.data() + 2);
    const uint16_t w2 = read_be<uint16_t>(packet.data() + 4);

    const uint8_t version = static_cast<uint8_t>((w0 >> 13U) & 0x07U);
    if (version != 0U) {
        return false;
    }

    const uint16_t data_len = static_cast<uint16_t>(w2 + 1U);
    if (data_len == 0U || packet.size() < (SPACE_PACKET_HDR_LEN + static_cast<size_t>(data_len))) {
        return false;
    }

    out_pkt.version = version;
    out_pkt.packet_type = static_cast<uint8_t>((w0 >> 12U) & 0x01U);
    out_pkt.sec_hdr_flag = ((w0 >> 11U) & 0x01U) != 0U;
    out_pkt.apid = static_cast<uint16_t>(w0 & 0x07FFU);
    out_pkt.seq_flags = static_cast<uint8_t>((w1 >> 14U) & 0x03U);
    out_pkt.seq_count = static_cast<uint16_t>(w1 & 0x3FFFU);
    out_pkt.data_length = data_len;
    return true;
}

} // namespace ccsds_guard::ccsds