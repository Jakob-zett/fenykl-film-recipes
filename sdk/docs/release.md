# Shutter release (`sdk/lib/release_em10ii.c`)

One still, taken as the shutter button takes it: a CPU0 task injects the half press, then the full
press once TAKE waits for it, and releases both as soon as the exposure has begun. Built for targets
with the `release` capability (`include/release.h`); a plugin that does not call `fenykl_release_*`
gets no byte of it (`--gc-sections`). `projects/main` uses it for trap focus's `Shoot`.

Status: **not run on the camera.** Simulator-tested (`tests/test_sim.py`, `release_em10ii`) against a
mock of `ui_key_inject_level` and a model of UI_IN and TAKE; the firmware facts below are static
analysis of the v1.4 image (`arch/em10ii/firmware.toml`), except the full-press path, which
pre-capture proved on the camera.

## 1. The sequence

| step | what | done when |
|---|---|---|
| half | `ui_key_inject_level(0x100, 0)`: kind 0, key_state0 bit 1 (Trg1) | queued |
| ready | wait | the ring is empty, key_state0 holds the half press, TAKE state is RdyTrig2Wait (5) |
| full | `ui_key_inject_level(0x101, 0)`: kind 1, key_state1 bit 0 (Trg2) | queued |
| take | wait | TAKE's history (`take_hist`) has a state 14..31 (StlTake .. PixShiftSrEnd): the exposure began |
| up full | `ui_key_inject_level(0x101, 1)` | queued, or the snapshot already shows it up |
| up half | `ui_key_inject_level(0x100, 1)` | queued, or the snapshot already shows it up |
| sync | wait | key_state0 == key_shadow0, key_state1 == key_shadow1, the ring empty |

The full press is held until StlTake, as a quick press of the button is, not just until the take
starts. The full press is released before the half press: `ui_key_post` holds a half release back
while the full press is active anyway (`data.trg_half_rel_held`), and posts it with the full release.

Timeouts: a press that stays impossible for 200 ms (ring busy, keys moving), no RdyTrig2Wait within
1000 ms of the half press, no take state within 1500 ms of the full press: the sequence ends through
the release steps without a still (a WARN line `no still: <why>`).

## 2. Key rules

As pre-capture's (`precap_inject`), for both kinds:

- A level is written only while the UI_IN key ring is empty, so the snapshot the firmware copies is
  current and the ring cannot be full (`key_ring_push` loses every pending record when it is).
- The kind's snapshot must agree with its producer shadow (`key_shadow0`, `key_shadow1`) on every
  other bit.
- A press needs the key up in the shadow (real) and the snapshot; a release needs it up in the
  shadow and down in the snapshot: never while the real button holds that stage.
- A request is refused, without any write, unless both stages are up (real and snapshot), the keys
  are settled, `trg_half` is 0 and TAKE is Idle.

## 3. The real button and other key users

- A real press during a wait ends the sequence. Our presses are released once the real button is up
  again; until then the real release ends the take itself.
- The kind-0 producer pushes the whole real byte only when one of its five lines changes (shutter
  half press, power, card, the line 0x121C, USB; `data.key_shadow0`). Such a change while our half
  press is held replaces it in the snapshot: the library sees the half press gone and writes no half
  release.
- Pre-capture reads key_state0 for the user's half press and would take ours for one: the caller
  must not ask for a still while pre-capture is armed or busy (`projects/main` checks
  `fenykl_precap_state() == FENYKL_PRECAP_OFF`).
- The own contrast client (`lib/afc.c`) detaches at the half press, as at any half press.

## 4. Failure

A release that stays impossible for 2000 ms with the real button up, or keys that do not settle
within 300 ms of the last release, latch `FENYKL_RELEASE_FAILED` (an ERR line; `release not
possible: press the shutter fully once`): every later request returns `FENYKL_RELEASE_EFAILED` until
`fenykl_release_clear()`. A full press and release of the real button resyncs the snapshots with the
shadows.

## 5. Log

Module `release`: `still #n: RdyTrig2Wait <ms>, keys up <ms>` and `state <s> <ms> after the full
press` per still (INFO); `refused: <why> (take <state>)`, `no still: <why> after <ms>` (WARN);
`failed: ...` (ERR); the steps at DEBUG. `fenykl_release_status()` logs the counters.

## 6. Firmware

`ui_key_inject_level`, `data.key_kind_table`, `data.key_state0/1`, `data.key_shadow0/1`,
`data.key_ring_wr/rd`, `data.trg_half`, `data.trg_half_rel_held`, `data.take_state`,
`data.take_hist*` in `arch/em10ii/firmware.toml`. The stock Wi-Fi remote shutter does not use keys:
`exec_shutter.cgi` posts app events 0x041B0024..29 (`1stpush`, `1strelease`, `2ndpush`,
`2ndrelease`, `1st2ndpush`, `2nd1strelease`), one per request with no wait; the client sequences
them. That path is not used here because the key path is the one pre-capture proved and the events'
handling outside a remote session is unknown.
