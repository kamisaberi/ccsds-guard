// File: /home/kami/ccsds-guard/benchmarks/bench_apples_to_apples.cpp

#include "ccsds_guard/ccsds_guard.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>
#include <vector>

namespace {

inline void escape_u64(uint64_t val) noexcept {
    asm volatile("" : : "r"(val) : "memory");
}

// Minimal syntax/bounds STANAG 4586 decoder (no 128-bit replay window or kinematic spoof check)
__attribute__((noinline)) uint8_t minimal_stanag_syntax_parse(
    std::span<const uint8_t> pkt,
    uint32_t& out_seq) noexcept
{
    if (pkt.size() < 32U) return 1U;
    const uint16_t msg_type = ccsds_guard::read_be<uint16_t>(pkt.data());
    const uint16_t payload_len = ccsds_guard::read_be<uint16_t>(pkt.data() + 18U);
    if (msg_type != 0x1001U || payload_len != 12U || (20U + static_cast<size_t>(payload_len)) > pkt.size()) {
        return 1U;
    }
    out_seq = ccsds_guard::read_be<uint32_t>(pkt.data() + 6U);
    return 0U;
}

void write_be32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    p[3] = static_cast<uint8_t>(v & 0xFFU);
}

void write_be64(uint8_t* p, uint64_t v) noexcept {
    for (int b = 0; b < 8; ++b) {
        p[b] = static_cast<uint8_t>((v >> (56 - 8 * b)) & 0xFFU);
    }
}

struct BenchStats {
    double wall_ms{0.0};
    double mean_ns{0.0};
    double mpps{0.0};
    double p50_ns{0.0};
    double p95_ns{0.0};
    double p99_ns{0.0};
    uint64_t rejects{0};
};

void print_row(const char* name, const BenchStats& st) {
    std::cout << "  " << std::left << std::setw(42) << name
              << std::right << std::fixed
              << std::setw(8) << std::setprecision(3) << st.wall_ms << " ms | "
              << std::setw(6) << std::setprecision(2) << st.mean_ns << " ns | "
              << std::setw(7) << std::setprecision(2) << st.mpps << " Mpps | "
              << std::setw(5) << std::setprecision(1) << st.p50_ns << " / "
              << std::setw(5) << std::setprecision(1) << st.p95_ns << " / "
              << std::setw(5) << std::setprecision(1) << st.p99_ns << " ns | "
              << "rej=" << st.rejects << "\n";
}

} // namespace

int main() {
    using ccsds_guard::GuardStatus;
    using ccsds_guard::Vector3D;
    using ccsds_guard::pipeline::GuardEngine;

    ccsds_guard::core::TscClock::calibrate();
    constexpr size_t WARMUP = 10'000;
    constexpr size_t WALL_ITERS = 1'000'000;
    constexpr size_t PCT_ITERS = 100'000;

    std::vector<uint8_t> valid_pkt(32U, 0U);
    valid_pkt[0] = 0x10U; valid_pkt[1] = 0x01U;
    valid_pkt[5] = 0x01U;
    valid_pkt[19] = 12U;
    std::vector<uint8_t> short_pkt(12U, 0U);

    // 1. Minimal syntax-only baseline
    BenchStats min_st{};
    for (size_t i = 1; i <= WARMUP; ++i) {
        write_be32(&valid_pkt[6], static_cast<uint32_t>(i));
        uint32_t seq = 0U;
        const bool is_short = ((i & 15U) == 15U);
        const uint8_t r = minimal_stanag_syntax_parse(is_short ? short_pkt : valid_pkt, seq);
        escape_u64(static_cast<uint64_t>(seq) ^ r);
    }
    {
        uint64_t rej = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t i = 1; i <= WALL_ITERS; ++i) {
            const bool is_short = ((i & 15U) == 15U);
            if (!is_short) write_be32(&valid_pkt[6], static_cast<uint32_t>(i));
            uint32_t seq = 0U;
            const uint8_t r = minimal_stanag_syntax_parse(is_short ? short_pkt : valid_pkt, seq);
            if (r != 0U) ++rej;
            escape_u64(static_cast<uint64_t>(seq) ^ r);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        min_st.wall_ms = ns / 1e6;
        min_st.mean_ns = ns / static_cast<double>(WALL_ITERS);
        min_st.mpps = (static_cast<double>(WALL_ITERS) / (ns / 1e9)) / 1e6;
        min_st.rejects = rej;

        std::vector<double> samples;
        samples.reserve(PCT_ITERS);
        for (size_t i = 1; i <= PCT_ITERS; ++i) {
            const bool is_short = ((i & 15U) == 15U);
            if (!is_short) write_be32(&valid_pkt[6], static_cast<uint32_t>(i));
            uint32_t seq = 0U;
            const uint64_t c0 = ccsds_guard::core::TscClock::rdtsc();
            const uint8_t r = minimal_stanag_syntax_parse(is_short ? short_pkt : valid_pkt, seq);
            const uint64_t c1 = ccsds_guard::core::TscClock::rdtsc();
            escape_u64(static_cast<uint64_t>(seq) ^ r);
            samples.push_back(ccsds_guard::core::TscClock::cycles_to_nanoseconds(c1 - c0));
        }
        std::sort(samples.begin(), samples.end());
        min_st.p50_ns = samples[(samples.size() * 50U) / 100U];
        min_st.p95_ns = samples[(samples.size() * 95U) / 100U];
        min_st.p99_ns = samples[(samples.size() * 99U) / 100U];
    }

    // 2. Full ccsds-guard GuardEngine::process_stanag_command (same mixed stream + replay/short rejects)
    BenchStats eng_st{};
    {
        GuardEngine engine;
        Vector3D wp{0.0, 0.0, 100.0};
        int64_t time_us = 10'000'000;
        double time_sec = 10.0;
        uint32_t last_good_seq = 1U;

        for (size_t i = 1; i <= WARMUP; ++i) {
            write_be32(&valid_pkt[6], static_cast<uint32_t>(i));
            time_us += 1000; time_sec += 0.001; wp.x += 0.01;
            write_be64(&valid_pkt[10], static_cast<uint64_t>(time_us));
            const auto st = engine.process_stanag_command(valid_pkt, wp, time_sec, time_us);
            if (st != GuardStatus::PASS) engine.reset_tripwire();
            escape_u64(static_cast<uint64_t>(st));
        }

        engine.reset_tripwire();
        wp = {0.0, 0.0, 100.0};
        time_us = 10'000'000;
        time_sec = 10.0;

        uint64_t rej = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t i = 1; i <= WALL_ITERS; ++i) {
            const bool is_short = ((i & 15U) == 15U);
            const bool is_replay = ((i & 15U) == 7U);
            time_us += 1000; time_sec += 0.001; wp.x += 0.01;
            if (!is_short) {
                const uint32_t seq = is_replay ? last_good_seq : static_cast<uint32_t>(i);
                write_be32(&valid_pkt[6], seq);
                write_be64(&valid_pkt[10], static_cast<uint64_t>(time_us));
                if (!is_replay) last_good_seq = seq;
            }
            const GuardStatus st = engine.process_stanag_command(is_short ? short_pkt : valid_pkt, wp, time_sec, time_us);
            if (st != GuardStatus::PASS) {
                ++rej;
                engine.reset_tripwire();
            }
            escape_u64(static_cast<uint64_t>(st));
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        eng_st.wall_ms = ns / 1e6;
        eng_st.mean_ns = ns / static_cast<double>(WALL_ITERS);
        eng_st.mpps = (static_cast<double>(WALL_ITERS) / (ns / 1e9)) / 1e6;
        eng_st.rejects = rej;

        engine.reset_tripwire();
        std::vector<double> samples;
        samples.reserve(PCT_ITERS);
        for (size_t i = 1; i <= PCT_ITERS; ++i) {
            const bool is_short = ((i & 15U) == 15U);
            const bool is_replay = ((i & 15U) == 7U);
            time_us += 1000; time_sec += 0.001; wp.x += 0.01;
            if (!is_short) {
                const uint32_t seq = is_replay ? last_good_seq : static_cast<uint32_t>(WALL_ITERS + i);
                write_be32(&valid_pkt[6], seq);
                write_be64(&valid_pkt[10], static_cast<uint64_t>(time_us));
                if (!is_replay) last_good_seq = seq;
            }
            const uint64_t c0 = ccsds_guard::core::TscClock::rdtsc();
            const GuardStatus st = engine.process_stanag_command(is_short ? short_pkt : valid_pkt, wp, time_sec, time_us);
            const uint64_t c1 = ccsds_guard::core::TscClock::rdtsc();
            if (st != GuardStatus::PASS) engine.reset_tripwire();
            escape_u64(static_cast<uint64_t>(st));
            samples.push_back(ccsds_guard::core::TscClock::cycles_to_nanoseconds(c1 - c0));
        }
        std::sort(samples.begin(), samples.end());
        eng_st.p50_ns = samples[(samples.size() * 50U) / 100U];
        eng_st.p95_ns = samples[(samples.size() * 95U) / 100U];
        eng_st.p99_ns = samples[(samples.size() * 99U) / 100U];
    }

    const double ns_per_1k = ccsds_guard::core::TscClock::cycles_to_nanoseconds(1000ULL);
    const double approx_ghz = (ns_per_1k > 0.0) ? (1000.0 / ns_per_1k) : 0.0;

    std::cout << "======================================================================================================\n";
    std::cout << "  CCSDS-GUARD APPLES-TO-APPLES IN-MEMORY MICROBENCHMARK (1,000,000 MIXED CALLS @ -O3 -march=native)\n";
    std::cout << "  TSC Frequency: " << std::fixed << std::setprecision(3) << approx_ghz << " GHz (derived via cycles_to_nanoseconds)\n";
    std::cout << "  Note: Minimal baseline checks 32B 0x1001 header syntax only (no replay/kinematic checks);\n";
    std::cout << "        ccsds-guard enforces full 128-bit replay window, kinematics & tripwire across libccsds_guard.so.\n";
    std::cout << "======================================================================================================\n";
    print_row("STANAG 4586 Minimal Syntax-Only (noinline)", min_st);
    print_row("ccsds-guard GuardEngine::process_stanag", eng_st);
    std::cout << "======================================================================================================\n";
    return 0;
}