// File: /home/kami/ccsds-guard/src/defense/rover_slip_cbf.cpp

#include "ccsds_guard/defense/rover_slip_cbf.hpp"
#include <algorithm>
#include <cmath>

namespace ccsds_guard::defense {

static constexpr double kDegToRad = 3.14159265358979323846 / 180.0;

static bool soil_params_valid(const SoilBurckhardtParams& soil) noexcept {
    return std::isfinite(soil.c1) && std::isfinite(soil.c2) &&
           std::isfinite(soil.c3) && std::isfinite(soil.gravity_mps2) &&
           soil.gravity_mps2 >= 0.0;
}

static bool state_is_finite(const RoverTerrainState& state) noexcept {
    return std::isfinite(state.vx_mps) && std::isfinite(state.wheel_v_mps) &&
           std::isfinite(state.pitch_deg) && std::isfinite(state.roll_deg) &&
           std::isfinite(state.pitch_rate_dps) && std::isfinite(state.roll_rate_dps);
}

static bool limits_are_valid(const RoverSafetyLimits& limits) noexcept {
    return std::isfinite(limits.max_slip_ratio) && limits.max_slip_ratio > 0.0 && limits.max_slip_ratio < 1.0 &&
           std::isfinite(limits.min_traction_mu) && limits.min_traction_mu >= 0.0 &&
           std::isfinite(limits.critical_tip_deg) && limits.critical_tip_deg > 0.0 &&
           std::isfinite(limits.nagumo_alpha) && limits.nagumo_alpha >= 0.0;
}

double RoverSlipDetector::compute_slip_ratio(double wheel_v_mps, double vx_mps) noexcept {
    if (!std::isfinite(wheel_v_mps) || !std::isfinite(vx_mps)) return 1.0;
    const double denom = std::max({std::abs(wheel_v_mps), std::abs(vx_mps), 1e-3});
    return (wheel_v_mps - vx_mps) / denom;
}

double RoverSlipDetector::compute_burckhardt_mu(double slip_ratio, const SoilBurckhardtParams& soil) noexcept {
    if (!std::isfinite(slip_ratio) || !soil_params_valid(soil)) return 0.0;
    const double s = std::clamp(std::abs(slip_ratio), 0.0, 1.0);
    const double mu = soil.c1 * (1.0 - std::exp(-soil.c2 * s)) - soil.c3 * s;
    return std::max(0.0, mu);
}

static double accel_x_dynamics(double vx, double wheel_v, double pitch_deg, const SoilBurckhardtParams& soil) noexcept {
    const double slip = RoverSlipDetector::compute_slip_ratio(wheel_v, vx);
    const double mu = RoverSlipDetector::compute_burckhardt_mu(slip, soil);
    const double rad = pitch_deg * kDegToRad;
    const double dir = (slip >= 0.0) ? 1.0 : -1.0;
    return soil.gravity_mps2 * (dir * mu * std::cos(rad) - std::sin(rad));
}

void RoverSlipDetector::step_rk4(
    RoverTerrainState& state,
    double dt_sec,
    const SoilBurckhardtParams& soil) noexcept
{
    if (!std::isfinite(dt_sec) || dt_sec <= 0.0 || !state_is_finite(state) || !soil_params_valid(soil)) {
        return;
    }

    const double k1 = accel_x_dynamics(state.vx_mps, state.wheel_v_mps, state.pitch_deg, soil);
    const double k2 = accel_x_dynamics(state.vx_mps + 0.5 * dt_sec * k1, state.wheel_v_mps, state.pitch_deg, soil);
    const double k3 = accel_x_dynamics(state.vx_mps + 0.5 * dt_sec * k2, state.wheel_v_mps, state.pitch_deg, soil);
    const double k4 = accel_x_dynamics(state.vx_mps + dt_sec * k3, state.wheel_v_mps, state.pitch_deg, soil);

    state.vx_mps += (dt_sec / 6.0) * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
    state.pitch_deg += state.pitch_rate_dps * dt_sec;
    state.roll_deg  += state.roll_rate_dps * dt_sec;
}

RoverSlipStatus RoverSlipDetector::evaluate(
    const RoverTerrainState& state,
    const RoverSafetyLimits& limits,
    const SoilBurckhardtParams& soil) noexcept
{
    if (!state_is_finite(state) || !limits_are_valid(limits) || !soil_params_valid(soil)) {
        return RoverSlipStatus::REJECT_INVALID_TELEMETRY;
    }

    const double tilt_deg = std::hypot(state.pitch_deg, state.roll_deg);
    const double h_tip = limits.critical_tip_deg - tilt_deg;
    const double tilt_dot = (tilt_deg > 1e-6)
                                ? ((state.pitch_deg * state.pitch_rate_dps + state.roll_deg * state.roll_rate_dps) / tilt_deg)
                                : std::hypot(state.pitch_rate_dps, state.roll_rate_dps);
    const double h_tip_dot = -tilt_dot;

    if (h_tip < 0.0 || (h_tip_dot + limits.nagumo_alpha * h_tip) < 0.0) {
        return RoverSlipStatus::REJECT_CRITICAL_TIP_ANGLE;
    }

    const double slip = compute_slip_ratio(state.wheel_v_mps, state.vx_mps);
    if (std::abs(slip) > limits.max_slip_ratio) {
        return RoverSlipStatus::REJECT_EXCESSIVE_WHEEL_SLIP;
    }

    const double mu = compute_burckhardt_mu(slip, soil);
    if (std::abs(state.pitch_deg) > 10.0 && mu < limits.min_traction_mu) {
        return RoverSlipStatus::REJECT_TRACTION_LOSS;
    }

    return RoverSlipStatus::PASS;
}

double RoverSlipDetector::clamp_safe_wheel_velocity(
    double commanded_wheel_v_mps,
    double vx_mps,
    const RoverSafetyLimits& limits) noexcept
{
    if (!std::isfinite(commanded_wheel_v_mps) || !std::isfinite(vx_mps) || !limits_are_valid(limits)) {
        return std::isfinite(vx_mps) ? vx_mps : 0.0;
    }
    const double slip = compute_slip_ratio(commanded_wheel_v_mps, vx_mps);
    if (std::abs(slip) <= limits.max_slip_ratio) {
        return commanded_wheel_v_mps;
    }

    // Solve forward driving/braking limits keeping |v_w - v_x| / max(|v_w|, |v_x|, 1e-3) <= s_max
    const double s = limits.max_slip_ratio;
    const double base_v = std::max(std::abs(vx_mps), 1e-3);
    if (vx_mps >= 0.0) {
        const double max_w = (s < 1.0) ? (base_v / (1.0 - s)) : base_v;
        const double min_w = base_v * (1.0 - s);
        return std::clamp(commanded_wheel_v_mps, min_w, max_w);
    }
    const double min_w = (s < 1.0) ? (-base_v / (1.0 - s)) : -base_v;
    const double max_w = -base_v * (1.0 - s);
    return std::clamp(commanded_wheel_v_mps, min_w, max_w);
}

} // namespace ccsds_guard::defense