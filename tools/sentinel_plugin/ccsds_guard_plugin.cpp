// File: /home/kami/ccsds-guard/tools/sentinel_plugin/ccsds_guard_plugin.cpp

#include "sentinel/sdk/abi.hpp"
#include "ccsds_guard/ccsds_guard.hpp"
#if defined(SENTINEL_HAS_CENTURY_PILLARS)
#include <century/cartridge_dispatch.hpp>
#endif
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <memory>
#include <span>
#include <string>

static const SentinelHostInterface *g_host = nullptr;
static std::unique_ptr<ccsds_guard::pipeline::GuardEngine> g_guard_engine;

#if defined(SENTINEL_HAS_CENTURY_PILLARS)
namespace {
constexpr uint32_t kRuleMalformedCart = 0xCA02U;
constexpr uint32_t kMagicHvdc = 0x48564443U; // "HVDC" LE (owned by ics-guard)
constexpr uint32_t kMagicSync = 0x53594E43U; // "SYNC" LE (owned by ics-guard)

inline void set_century_drop(SentinelDissectorResult &res,
                             uint32_t rule_id,
                             uint32_t score,
                             const char *name) noexcept
{
    res.verdict = SENTINEL_VERDICT_KERNEL_DROP;
    res.rule_id = rule_id;
    res.threat_score = score;
    std::strncpy(res.threat_name, name, sizeof(res.threat_name) - 1U);
    res.threat_name[sizeof(res.threat_name) - 1U] = '\0';
}
} // namespace
#endif

[[nodiscard]] static inline float read_be_float32(const uint8_t *ptr) noexcept
{
    const uint32_t bits = (static_cast<uint32_t>(ptr[0]) << 24) |
                          (static_cast<uint32_t>(ptr[1]) << 16) |
                          (static_cast<uint32_t>(ptr[2]) << 8) |
                          static_cast<uint32_t>(ptr[3]);
    return std::bit_cast<float>(bits);
}

static int plugin_init(const SentinelHostInterface *host_iface)
{
    g_host = host_iface;
    g_guard_engine = std::make_unique<ccsds_guard::pipeline::GuardEngine>();
    ccsds_guard::core::TscClock::calibrate();

    if (g_host && g_host->log_message)
    {
        g_host->log_message(1, "CCSDSGuard",
                            "Autonomous UAV Swarm, Satcom & Century Aerospace Plugin Initialized (< 120 ns SLA).");
    }
    return 0;
}

static void plugin_shutdown()
{
    g_guard_engine.reset();
    g_host = nullptr;
}

static SentinelDissectorResult plugin_dissect(const SentinelRawPacket *packet)
{
    SentinelDissectorResult res{};
    res.verdict = SENTINEL_VERDICT_PASS;
    res.threat_score = 0;
    res.rule_id = 0;
    res.semantic_tags = 0;
    res.threat_name[0] = '\0';

    if (!packet || !packet->data || !g_guard_engine)
    {
        return res;
    }

#if defined(SENTINEL_HAS_CENTURY_PILLARS)
    namespace cd = sentinel::century::dispatch;
    if (packet->length >= 4U)
    {
        const uint32_t magic = cd::read_u32_le(packet->data);
        if (magic == cd::kCartMagic)
        {
            cd::DecodedFrame frame{};
            const auto ds = cd::decode_cart_frame(packet->data, packet->length, frame);
            if (ds == cd::DecodeStatus::MALFORMED)
            {
                set_century_drop(res, kRuleMalformedCart, 950U, "AERO_MALFORMED_CART_FRAME");
                return res;
            }
            bool safe = false;
            if (cd::dispatch_aerospace_pillars(frame, safe))
            {
                if (!safe)
                {
                    set_century_drop(res, frame.pillar_id, 990U, "AERO_PILLAR_INVARIANT_BREACH");
                    if (g_host && g_host->emit_metric_counter)
                    {
                        g_host->emit_metric_counter("aerospace_century_pillar_trips", 1ULL);
                    }
                }
            }
            return res;
        }
        // Cooperative pass-through for legacy ics-guard wire frames ("HVDC" P31 / "SYNC" P41)
        if (magic == kMagicHvdc || magic == kMagicSync)
        {
            return res;
        }
    }
#endif

    if (packet->length < 16)
    {
        return res;
    }

    // Only run Tier-1 Aerospace STANAG/CCSDS decoding on UDP datagrams (or raw test frames)
    if (packet->transport_proto != 17 && packet->transport_proto != 0)
    {
        return res;
    }

    const uint8_t *payload_ptr = packet->data;
    size_t payload_len = packet->length;
    uint16_t dst_port = 0;

    if (packet->length >= 42 &&
        packet->data[12] == 0x08 && packet->data[13] == 0x00 && packet->data[23] == 17)
    {
        const size_t ihl = static_cast<size_t>(packet->data[14] & 0x0F) * 4U;
        const size_t udp_off = 14U + ihl;
        if (ihl >= 20 && udp_off + 8U <= packet->length)
        {
            dst_port = static_cast<uint16_t>(
                (static_cast<uint16_t>(packet->data[udp_off + 2U]) << 8U) |
                static_cast<uint16_t>(packet->data[udp_off + 3U]));
            payload_ptr = packet->data + udp_off + 8U;
            payload_len = packet->length - (udp_off + 8U);
        }
    }

    std::span<const uint8_t> frame(payload_ptr, payload_len);

    // 1. NATO STANAG 4586 Telecommand + 12-Byte IEEE-754 3D Waypoint Payload
    ccsds_guard::stanag::Stanag4586Header stanag_hdr{};
    if (payload_len >= ccsds_guard::stanag::Stanag4586Parser::HEADER_LEN &&
        ccsds_guard::stanag::Stanag4586Parser::parse(frame, stanag_hdr))
    {
        ccsds_guard::Vector3D waypoint{0.0, 0.0, 100.0};

        if (payload_len >= (ccsds_guard::stanag::Stanag4586Parser::HEADER_LEN + 12))
        {
            const float wx = read_be_float32(payload_ptr + 20);
            const float wy = read_be_float32(payload_ptr + 24);
            const float wz = read_be_float32(payload_ptr + 28);
            if (std::isfinite(wx) && std::isfinite(wy) && std::isfinite(wz))
            {
                waypoint = {static_cast<double>(wx), static_cast<double>(wy), static_cast<double>(wz)};
            }
        }

        const double now_sec = static_cast<double>(packet->timestamp_ns) / 1e9;
        const int64_t now_us = static_cast<int64_t>(packet->timestamp_ns / 1000);

        const ccsds_guard::GuardStatus st = g_guard_engine->process_stanag_command(
            frame, waypoint, now_sec, now_us);

        if (st != ccsds_guard::GuardStatus::PASS)
        {
            res.verdict = SENTINEL_VERDICT_KERNEL_DROP;
            res.threat_score = 990;
            res.rule_id = 0x4586;
            std::strncpy(res.threat_name, ccsds_guard::status_to_string(st).data(), sizeof(res.threat_name) - 1);

            if (g_host)
            {
                if (g_host->log_message)
                {
                    std::string msg = "TACTICAL DEFENSE TRIPWIRE: Dropped telecommand (" +
                                      std::string(res.threat_name) + ")";
                    g_host->log_message(3, "CCSDSGuard", msg.c_str());
                }
                if (g_host->emit_metric_counter)
                {
                    g_host->emit_metric_counter("telecommand_airgap_trips", 1);
                }
            }
            return res;
        }

        // Compute normalized kinematic envelope score (0..1000) for Stage 2/3 ModelRouter ONNX chain
        const double radial_dist = std::sqrt(waypoint.x * waypoint.x + waypoint.y * waypoint.y);
        const double norm_envelope = std::clamp(radial_dist / 1200.0, 0.0, 1.0);
        res.threat_score = static_cast<uint32_t>(norm_envelope * 1000.0);

        // Return immediately: do NOT re-parse a valid STANAG 4586 frame as CCSDS TC
        return res;
    }

    // 2. CCSDS 132/133 Space Data Link Security Frame (scoped to CCSDS port 50050 or raw test frames)
    const bool ccsds_port_match = (packet->transport_proto == 0) || (dst_port == 0U) || (dst_port == 50050U);
    if (ccsds_port_match && payload_len >= ccsds_guard::ccsds::TcFrameParser::MIN_TC_FRAME_LEN)
    {
        const ccsds_guard::GuardStatus st = g_guard_engine->process_ccsds_frame(frame);
        if (st != ccsds_guard::GuardStatus::PASS)
        {
            res.verdict = SENTINEL_VERDICT_KERNEL_DROP;
            res.threat_score = 980;
            res.rule_id = 0x0133;
            std::strncpy(res.threat_name, ccsds_guard::status_to_string(st).data(), sizeof(res.threat_name) - 1);
            return res;
        }
    }

    return res;
}

static const SentinelPluginDescriptor g_descriptor = {
    .magic = SENTINEL_SDK_MAGIC,
    .sdk_version_major = SENTINEL_SDK_VERSION_MAJOR,
    .sdk_version_minor = SENTINEL_SDK_VERSION_MINOR,
    .tier = SENTINEL_TIER_NATIVE_CPP,
    .plugin_id = "org.aryorithm.plugin.ccsds_guard",
    .plugin_name = "Autonomous UAV Swarm Tactical Defense & Aerospace Telecommand Engine",
    .plugin_version = "1.0.0",
    .target_protocol = "STANAG4586_CCSDS133",
    .default_port = 50050,
    .reserved = 0,
    .init_fn = plugin_init,
    .shutdown_fn = plugin_shutdown,
    .dissect_fn = plugin_dissect};

extern "C" ARY_SDK_API const SentinelPluginDescriptor *sentinel_plugin_get_descriptor(void)
{
    return &g_descriptor;
}
