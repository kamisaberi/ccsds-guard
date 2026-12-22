// File: /home/kami/ccsds-guard/tests/test_ccsds133_compliance.cpp

#include "ccsds_guard/ccsds/tc_frame.hpp"
#include "ccsds_guard/defense/gps_spoof_detector.hpp"
#include "ccsds_guard/defense/rover_slip_cbf.hpp"
#include "ccsds_guard/defense/telemetry_desync.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

#define REQUIRE(cond)                                                              \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::cerr << "[FAIL] Line " << __LINE__ << ": " #cond << std::endl;   \
            return 1;                                                              \
        }                                                                          \
    } while (0)

int main() {
    using ccsds_guard::ccsds::SpacePacket133Header;
    using ccsds_guard::ccsds::TcFrameParser;
    using ccsds_guard::ccsds::TcPrimaryHeader;
    using ccsds_guard::defense::GpsSpoofDetector;
    using ccsds_guard::defense::RoverSafetyLimits;
    using ccsds_guard::defense::RoverSlipDetector;
    using ccsds_guard::defense::RoverSlipStatus;
    using ccsds_guard::defense::RoverTerrainState;
    using ccsds_guard::defense::TelemetryDesyncDetector;

    std::cout << "========================================================\n"
              << "  CCSDS-GUARD PACKAGE A2 & A4 COMPLIANCE TEST SUITE\n"
              << "========================================================\n";

    // 1. Package A2: Valid CCSDS TC Frame + CRC-16 FECF verification
    std::vector<uint8_t> tc(12, 0);
    tc[0] = 0x01; tc[1] = 0x2A; // TFVN=0, SCID=0x12A
    tc[2] = 0x08; tc[3] = 0x0B; // VCID=2, frame_len_field=11 -> len=12
    tc[4] = 0x07;               // seq=7
    tc[5] = 0xAA; tc[6] = 0x55; tc[7] = 0x11; tc[8] = 0x22; tc[9] = 0x33;
    const uint16_t crc = TcFrameParser::compute_crc16_ccitt(std::span<const uint8_t>(tc.data(), 10));
    tc[10] = static_cast<uint8_t>((crc >> 8U) & 0xFFU);
    tc[11] = static_cast<uint8_t>(crc & 0xFFU);

    TcPrimaryHeader hdr{};
    uint16_t scid = 0, len = 0;
    uint8_t vcid = 0;
    REQUIRE(TcFrameParser::parse(tc, hdr, scid, vcid, len) == true);
    REQUIRE(scid == 0x12AU && vcid == 2U && len == 12U);
    REQUIRE(TcFrameParser::verify_crc16_fecf(tc, len) == true);

    // 1-bit FECF flip rejected
    tc[11] ^= 0x01U;
    REQUIRE(TcFrameParser::verify_crc16_fecf(tc, len) == false);

    // Invalid TFVN (!= 0) rejected
    std::vector<uint8_t> bad_tfvn = tc;
    bad_tfvn[0] |= 0x40U;
    REQUIRE(TcFrameParser::parse(bad_tfvn, hdr, scid, vcid, len) == false);

    // Undersized declared frame length (< 7) rejected
    std::vector<uint8_t> bad_len = tc;
    bad_len[2] = 0x00; bad_len[3] = 0x02; // len=3 < 7
    REQUIRE(TcFrameParser::parse(bad_len, hdr, scid, vcid, len) == false);

    // Valid CCSDS 133.0-B-2 Space Packet (TC, sec_hdr=1, APID=0x123, seq_flags=3, seq=42, data_len=4)
    const std::array<uint8_t, 10> sp = {0x19, 0x23, 0xC0, 0x2A, 0x00, 0x03, 0xDE, 0xAD, 0xBE, 0xEF};
    SpacePacket133Header sph{};
    REQUIRE(TcFrameParser::parse_space_packet_133(sp, sph) == true);
    REQUIRE(sph.version == 0 && sph.packet_type == 1 && sph.sec_hdr_flag == true);
    REQUIRE(sph.apid == 0x123U && sph.seq_flags == 3U && sph.seq_count == 42U && sph.data_length == 4U);

    // Bad version rejected
    auto bad_sp = sp;
    bad_sp[0] |= 0x20U;
    REQUIRE(TcFrameParser::parse_space_packet_133(bad_sp, sph) == false);
    std::cout << "[PASS] Package A2: TFVN, min-len, CRC-16 FECF & CCSDS 133.0-B-2 Space Packet verified.\n";

    // 2. Package A4: Rover NaN-limits safety & wheel-velocity slip clamp
    RoverTerrainState nom{0.25, 0.30, 5.0, 2.0, 0.0, 0.0};
    RoverSafetyLimits nan_lim{};
    nan_lim.critical_tip_deg = std::numeric_limits<double>::quiet_NaN();
    REQUIRE(RoverSlipDetector::evaluate(nom, nan_lim) == RoverSlipStatus::REJECT_INVALID_TELEMETRY);

    const double clamped_vw = RoverSlipDetector::clamp_safe_wheel_velocity(1.50, 0.25);
    REQUIRE(std::abs(RoverSlipDetector::compute_slip_ratio(clamped_vw, 0.25)) <= 0.65 + 1e-9);
    std::cout << "[PASS] Package A4: Rover NaN-limit rejection & safe wheel-velocity clamp verified.\n";

    // 3. GPS NaN & backward timestamp rejection
    GpsSpoofDetector gps;
    REQUIRE(gps.validate_kinematics({0.0, 0.0, 100.0}, 10.0) == true);
    REQUIRE(gps.validate_kinematics({std::numeric_limits<double>::quiet_NaN(), 0.0, 100.0}, 11.0) == false);
    REQUIRE(gps.validate_kinematics({1.0, 0.0, 100.0}, 9.0) == false);

    // 4. Telemetry desync signed-overflow safety
    REQUIRE(TelemetryDesyncDetector::is_synchronized(std::numeric_limits<int64_t>::min(), 1000) == false);
    REQUIRE(TelemetryDesyncDetector::is_synchronized(10'000'000, 10'250'000) == true);
    std::cout << "[PASS] Safety hardening: GPS NaN/monotonicity & desync overflow safety verified.\n";

    return 0;
}