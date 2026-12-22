// File: /home/kami/ccsds-guard/include/ccsds_guard/defense/rover_slip_cbf.hpp

#pragma once

#include <cstdint>
#include <string_view>

namespace ccsds_guard::defense {

enum class RoverSlipStatus : uint8_t {
    PASS = 0,
    REJECT_INVALID_TELEMETRY,
    REJECT_EXCESSIVE_WHEEL_SLIP,
    REJECT_TRACTION_LOSS,
    REJECT_CRITICAL_TIP_ANGLE
};

[[nodiscard]] constexpr std::string_view rover_status_to_string(RoverSlipStatus st) noexcept {
    switch (st) {
        case RoverSlipStatus::PASS:                        return "PASS";
        case RoverSlipStatus::REJECT_INVALID_TELEMETRY:    return "REJECT_INVALID_TELEMETRY";
        case RoverSlipStatus::REJECT_EXCESSIVE_WHEEL_SLIP: return "REJECT_EXCESSIVE_WHEEL_SLIP";
        case RoverSlipStatus::REJECT_TRACTION_LOSS:        return "REJECT_TRACTION_LOSS";
        case RoverSlipStatus::REJECT_CRITICAL_TIP_ANGLE:   return "REJECT_CRITICAL_TIP_ANGLE";
    }
    return "UNKNOWN";
}

struct SoilBurckhardtParams {
    double c1{0.52};
    double c2{12.0};
    double c3{0.18};
    double gravity_mps2{3.721};
};

struct RoverTerrainState {
    double vx_mps{0.25};
    double wheel_v_mps{0.28};
    double pitch_deg{5.0};
    double roll_deg{2.0};
    double pitch_rate_dps{0.0};
    double roll_rate_dps{0.0};
};

struct RoverSafetyLimits {
    double max_slip_ratio{0.65};
    double min_traction_mu{0.12};
    double critical_tip_deg{32.0};
    double nagumo_alpha{2.0};
};

class RoverSlipDetector {
public:
    [[nodiscard]] static double compute_burckhardt_mu(
        double slip_ratio,
        const SoilBurckhardtParams& soil = {}) noexcept;

    [[nodiscard]] static double compute_slip_ratio(double wheel_v_mps, double vx_mps) noexcept;

    static void step_rk4(
        RoverTerrainState& state,
        double dt_sec,
        const SoilBurckhardtParams& soil = {}) noexcept;

    [[nodiscard]] static RoverSlipStatus evaluate(
        const RoverTerrainState& state,
        const RoverSafetyLimits& limits = {},
        const SoilBurckhardtParams& soil = {}) noexcept;

    // Purely additive analytical wheel-velocity clamp enforcing |slip| <= max_slip_ratio
    [[nodiscard]] static double clamp_safe_wheel_velocity(
        double commanded_wheel_v_mps,
        double vx_mps,
        const RoverSafetyLimits& limits = {}) noexcept;
};

} // namespace ccsds_guard::defense