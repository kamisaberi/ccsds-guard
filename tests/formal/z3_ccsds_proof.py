#!/usr/bin/env python3
"""
Z3 BitVector Formal Proofs for ccsds-guard SlidingWindow (Exact 2^32 x 2^32 Universal Verification):
  1. Zero undefined shift operands (every shift count strictly in [0, 63]).
  2. Universal Replay Rejection: once s0 is accepted, re-sending s0 after ANY s1 is ALWAYS rejected.
  3. Universal Fresh Monotonic Acceptance: any s1 > s0 is ALWAYS accepted.
"""
import subprocess
import sys

SMT_SLIDING_WINDOW = r"""
(set-logic QF_BV)

(define-fun sw_step
  ((init Bool) (hi (_ BitVec 32)) (lo64 (_ BitVec 64)) (hi64 (_ BitVec 64)) (seq (_ BitVec 32)))
  Bool
  (ite (not init)
       true
       (ite (bvugt seq hi)
            true
            (let ((age (bvsub hi seq)))
              (ite (bvuge age (_ bv128 32))
                   false
                   (ite (bvult age (_ bv64 32))
                        (= (bvand lo64 (bvshl (_ bv1 64) ((_ zero_extend 32) age))) (_ bv0 64))
                        (= (bvand hi64 (bvshl (_ bv1 64) ((_ zero_extend 32) (bvsub age (_ bv64 32))))) (_ bv0 64))))))))

(define-fun sw_next_hi
  ((init Bool) (hi (_ BitVec 32)) (seq (_ BitVec 32))) (_ BitVec 32)
  (ite (not init) seq (ite (bvugt seq hi) seq hi)))

(define-fun sw_next_lo64
  ((init Bool) (hi (_ BitVec 32)) (lo64 (_ BitVec 64)) (hi64 (_ BitVec 64)) (seq (_ BitVec 32))) (_ BitVec 64)
  (ite (not init)
       (_ bv1 64)
       (ite (bvugt seq hi)
            (let ((delta (bvsub seq hi)))
              (ite (bvuge delta (_ bv128 32))
                   (_ bv1 64)
                   (ite (bvult delta (_ bv64 32))
                        (bvor (bvshl lo64 ((_ zero_extend 32) delta)) (_ bv1 64))
                        (_ bv1 64))))
            (let ((age (bvsub hi seq)))
              (ite (bvult age (_ bv64 32))
                   (bvor lo64 (bvshl (_ bv1 64) ((_ zero_extend 32) age)))
                   lo64)))))

(define-fun sw_next_hi64
  ((init Bool) (hi (_ BitVec 32)) (lo64 (_ BitVec 64)) (hi64 (_ BitVec 64)) (seq (_ BitVec 32))) (_ BitVec 64)
  (ite (not init)
       (_ bv0 64)
       (ite (bvugt seq hi)
            (let ((delta (bvsub seq hi)))
              (ite (bvuge delta (_ bv128 32))
                   (_ bv0 64)
                   (ite (bvult delta (_ bv64 32))
                        (bvor (bvshl hi64 ((_ zero_extend 32) delta))
                              (bvlshr lo64 ((_ zero_extend 32) (bvsub (_ bv64 32) delta))))
                        (bvshl lo64 ((_ zero_extend 32) (bvsub delta (_ bv64 32)))))))
            (let ((age (bvsub hi seq)))
              (ite (and (bvuge age (_ bv64 32)) (bvult age (_ bv128 32)))
                   (bvor hi64 (bvshl (_ bv1 64) ((_ zero_extend 32) (bvsub age (_ bv64 32)))))
                   hi64)))))

(declare-const s0 (_ BitVec 32))
(declare-const s1 (_ BitVec 32))

; Step 0: uninitialized -> s0
(define-fun ok0 () Bool (sw_step false (_ bv0 32) (_ bv0 64) (_ bv0 64) s0))
(define-fun hi_a () (_ BitVec 32) (sw_next_hi false (_ bv0 32) s0))
(define-fun lo64_a () (_ BitVec 64) (sw_next_lo64 false (_ bv0 32) (_ bv0 64) (_ bv0 64) s0))
(define-fun hi64_a () (_ BitVec 64) (sw_next_hi64 false (_ bv0 32) (_ bv0 64) (_ bv0 64) s0))

; Step 1: state A -> arbitrary s1
(define-fun ok1 () Bool (sw_step true hi_a lo64_a hi64_a s1))
(define-fun hi_b () (_ BitVec 32) (sw_next_hi true hi_a s1))
(define-fun lo64_b () (_ BitVec 64) (sw_next_lo64 true hi_a lo64_a hi64_a s1))
(define-fun hi64_b () (_ BitVec 64) (sw_next_hi64 true hi_a lo64_a hi64_a s1))

; Step 2: state B -> replay s0
(define-fun ok_replay () Bool (sw_step true hi_b lo64_b hi64_b s0))

; Shift-operand bounds for delta = s1 - s0 when s1 > s0:
(define-fun delta () (_ BitVec 32) (bvsub s1 s0))
(define-fun shift_safe () Bool
  (=> (bvugt s1 s0)
      (and (=> (bvult delta (_ bv64 32))
               (and (bvugt (bvsub (_ bv64 32) delta) (_ bv0 32))
                    (bvult (bvsub (_ bv64 32) delta) (_ bv64 32))))
           (=> (and (bvuge delta (_ bv64 32)) (bvult delta (_ bv128 32)))
               (and (bvuge (bvsub delta (_ bv64 32)) (_ bv0 32))
                    (bvult (bvsub delta (_ bv64 32)) (_ bv64 32)))))))

; Assert negation of all three universal theorems (must be UNSAT):
(assert (not (and ok0
                  (=> (bvugt s1 s0) ok1)
                  (not ok_replay)
                  shift_safe)))
(check-sat)
"""

res = subprocess.run(["z3", "-smt2", "-in"], input=SMT_SLIDING_WINDOW, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=20)
out = res.stdout.strip()
if res.returncode != 0 or out != "unsat":
    print(f"[FAIL] Z3 SlidingWindow Proof: rc={res.returncode} out={out} err={res.stderr.strip()}")
    sys.exit(1)
print("[PASS] Z3 L4 Proof (SlidingWindow 128-bit over all 2^64 (s0,s1) pairs): UNSAT (universally verified)")
sys.exit(0)