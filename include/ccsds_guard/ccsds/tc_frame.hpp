// File: /home/kami/ccsds-guard/include/ccsds_guard/ccsds/tc_frame.hpp

#pragma once

#include "ccsds_guard/core/types.hpp"
#include <cstdint>
#include <span>

namespace ccsds_guard::ccsds {

#pragma pack(push, 1)
struct TcPrimaryHeader {
    uint16_t flags_scid;
    uint16_t vcid_frame_len;
    uint8_t  frame_seq_num;
};
#pragma pack(pop)

// CCSDS 133.0-B-2 Space Packet Primary Header (6 bytes)
struct SpacePacket133Header {
    uint8_t  version{0};          // Must be 0 (3 bits)
    uint8_t  packet_type{0};      // 0 = Telemetry (TM), 1 = Telecommand (TC)
    bool     sec_hdr_flag{false}; // Secondary header present
    uint16_t apid{0};             // 11-bit Application Process Identifier
    uint8_t  seq_flags{0};        // 2-bit grouping flags (3 = unsegmented)
    uint16_t seq_count{0};        // 14-bit packet sequence count
    uint16_t data_length{0};      // Exact byte count = raw field + 1
};

class TcFrameParser {
public:
    static constexpr size_t MIN_TC_FRAME_LEN = 5 + 2;
    static constexpr size_t SPACE_PACKET_HDR_LEN = 6;

    [[nodiscard]] static bool parse(std::span<const uint8_t> frame,
                                   TcPrimaryHeader& out_hdr,
                                   uint16_t& out_scid,
                                   uint8_t& out_vcid,
                                   uint16_t& out_len) noexcept;

    [[nodiscard]] static uint16_t compute_crc16_ccitt(std::span<const uint8_t> data) noexcept;

    // Purely additive CCSDS 232.0-B-4 FECF CRC-16 verifier & 133.0-B-2 Space Packet parser
    [[nodiscard]] static bool verify_crc16_fecf(std::span<const uint8_t> frame, uint16_t frame_len) noexcept;

    [[nodiscard]] static bool parse_space_packet_133(
        std::span<const uint8_t> packet,
        SpacePacket133Header& out_pkt) noexcept;
};

} // namespace ccsds_guard::ccsds