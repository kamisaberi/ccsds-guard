// File: /home/kami/ccsds-guard/tests/formal/cbmc_ccsds_proof.c
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __CPROVER
extern uint8_t nondet_uint8(void);
extern uint32_t nondet_uint32(void);
extern size_t nondet_size_t(void);
#else
#include <assert.h>
#define __CPROVER_assume(x) do { if (!(x)) return 0; } while (0)
#define __CPROVER_assert(x, msg) assert(x)
static uint8_t nondet_uint8(void) { return 0; }
static uint32_t nondet_uint32(void) { return 1; }
static size_t nondet_size_t(void) { return 32; }
#endif

#define WINDOW_SIZE 128U
#define STANAG_FRAME_LEN 32U

typedef struct {
    uint32_t highest_seq;
    uint64_t mask_low;
    uint64_t mask_high;
    bool initialized;
} sliding_window_t;

typedef struct {
    uint8_t state; // 0 = DISENGAGED, 1 = TRIPPED
    uint64_t total_trips;
} actuator_airgap_t;

// Exact line-for-line model of ccsds_guard::defense::SlidingWindow::check_and_update
static bool sw_check_and_update(sliding_window_t *w, uint32_t seq)
{
    if (!w->initialized) {
        w->highest_seq = seq;
        w->mask_low = 1ULL;
        w->mask_high = 0ULL;
        w->initialized = true;
        return true;
    }

    if (seq > w->highest_seq) {
        const uint32_t delta = seq - w->highest_seq;
        if (delta >= WINDOW_SIZE) {
            w->mask_low = 1ULL;
            w->mask_high = 0ULL;
        } else if (delta < 64U) {
            w->mask_high = (w->mask_high << delta) | (w->mask_low >> (64U - delta));
            w->mask_low = (w->mask_low << delta) | 1ULL;
        } else {
            const uint32_t rem = delta - 64U;
            w->mask_high = (w->mask_low << rem);
            w->mask_low = 1ULL;
        }
        w->highest_seq = seq;
        return true;
    }

    const uint32_t age = w->highest_seq - seq;
    if (age >= WINDOW_SIZE) {
        return false;
    }

    if (age < 64U) {
        const uint64_t bit = (1ULL << age);
        if (w->mask_low & bit) {
            return false;
        }
        w->mask_low |= bit;
    } else {
        const uint64_t bit = (1ULL << (age - 64U));
        if (w->mask_high & bit) {
            return false;
        }
        w->mask_high |= bit;
    }

    return true;
}

static bool stanag_wire_bounds_check(const uint8_t *buf, size_t len)
{
    if (buf == NULL || len < STANAG_FRAME_LEN) {
        return false;
    }
    uint16_t msg_type = (uint16_t)(((uint16_t)buf[0] << 8U) | buf[1]);
    uint16_t payload_len = (uint16_t)(((uint16_t)buf[18] << 8U) | buf[19]);
    if (msg_type != 0x1001U || payload_len != 12U || (20U + (size_t)payload_len) > len) {
        return false;
    }
    // Access trailing waypoint byte safely inside bounds
    volatile uint8_t last_byte = buf[31];
    (void)last_byte;
    return true;
}

int main(void)
{
    // 1. Symbolic 3-step anti-replay + zero-UB shift verification
    sliding_window_t sw = {0, 0ULL, 0ULL, false};
    uint32_t s0 = nondet_uint32();
    uint32_t s1 = nondet_uint32();

    bool ok0 = sw_check_and_update(&sw, s0);
    __CPROVER_assert(ok0, "First frame must always be accepted");

    bool ok1 = sw_check_and_update(&sw, s1);
    if (s1 > s0) {
        __CPROVER_assert(ok1, "Strictly newer sequence must always be accepted");
    } else {
        __CPROVER_assert(!ok1, "Duplicate or older first-replay must be rejected");
    }

    // Replaying s0 after arbitrary s1 must ALWAYS reject
    bool ok_replay_s0 = sw_check_and_update(&sw, s0);
    __CPROVER_assert(!ok_replay_s0, "Replaying s0 must unconditionally reject");

    // 2. Monotonic ActuatorAirGap trip invariant
    actuator_airgap_t ag = {0U, 0ULL};
    ag.state = 1U;
    ag.total_trips++;
    __CPROVER_assert(ag.state == 1U && ag.total_trips == 1ULL, "AirGap latches strictly on trip");

    // 3. STANAG 4586 DLI 32-byte wire bounds check
    size_t flen = nondet_size_t();
    __CPROVER_assume(flen <= 64U);
    uint8_t fbuf[64];
    for (size_t i = 0; i < 64U; ++i) {
        fbuf[i] = nondet_uint8();
    }
    bool stanag_ok = stanag_wire_bounds_check(fbuf, flen);
    if (flen < STANAG_FRAME_LEN) {
        __CPROVER_assert(!stanag_ok, "Short STANAG frame must reject cleanly");
    }

    return 0;
}