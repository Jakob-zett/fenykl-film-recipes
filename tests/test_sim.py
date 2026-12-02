"""SDK runtime, generated code and plugin parts in the GDB simulator (tests/sim/), against mock
firmware functions placed at their real firmware addresses. Every C test program exits 0 on success
(otherwise a failure mask or 1 + the failed check, see its source).

- main_fmt: the main plugin's distance formatter (sdk/projects/main/main_fmt.c): fixed cases at
  every unit bound and rounding carry, and a sweep checking digits, units, half-up rounding and the
  split into a number line of at most 4 characters over the unit line.
- hud_rle: the HUD library's fmt 0x03 bitmap encoder (sdk/lib/hud_rle.c), read back with a decoder
  written from the format: pixels, runs within rows, the stock size rule, the buffer bounds.
- main_dof: the main plugin's depth of field (sdk/projects/main/main_dof.c): fixed cases against
  ExifTool's Composite:DOF formula (kit lens distances, s = inf, far = inf), the f-number from Av,
  invalid inputs, and a sweep checking near <= s <= far and that stopping down deepens and zooming
  in shallows the depth.
- main_batt: the main plugin's battery model (sdk/projects/main/main_batt.c): the open-circuit
  curve at its points, between them and clamped outside, the counts-to-mV scale, no flicker with
  noisy reads or AF dips, and a slow discharge stepping down 1 % at a time.
- feat_focus: the main plugin's focus show/hide and outlier rules
  (sdk/projects/main/feat_focus_filter.c) over a sequence of reads.
- main_fmeter: the main plugin's focus meter (sdk/projects/main/main_fmeter.c): area choice
  (single target, centre fallback, all-target maximum), the fixed-point log2, the absolute scale's
  cell boundaries and the half-height pattern offset, the peak cell, the hold, MF.
- main_rbswap_base: the main plugin's E-M10 II R/B swap registry work
  (sdk/projects/main/main_rbswap_base.c) on a fake property registry: first store under the
  interrupt mask, no store while the copy holds, a rebuilt registry, a stock changed in place, a slot
  moved to the override table (also one holding the copy), invalid objects and entries refused, the
  restore.
- main_look: the main plugin's E-M10 II "Muted look" (sdk/projects/main/main_look.c) on fake Muted
  descriptor words and tables: stores, kept, recipe change into the other copy, the quiet time, the
  restore, checksum and foreign-word refusals, a word put back by the firmware.
- main_refresh: the main plugin's "Auto update" (sdk/projects/main/main_refresh.c) with "Muted
  look": Off waits for the periodic check, On puts the look in place one tick after the change,
  a resting copy keeps the request open until its quiet time is over, switching Off drops it.
- main_startmode: the main plugin's "Start mode" (sdk/projects/main/main_startmode.c) on mocked
  picture-mode setting and mode dial: Off writes nothing; FilmMode after a settled live view on
  P/A/S/M sets Grainy Film I once and Grain off Off; ART, Grainy Film II, a user Grain level and no
  live view are left alone.
- main_still: the main plugin's "photo in flight" gate for the Fn actions
  (sdk/projects/main/main_still.c): busy while a PRIM frame is in use and for a short margin after,
  one flight per photo, the longest kept.
- act_look: the main plugin's "Next look" Button Function action (sdk/projects/main/act_look.c):
  step order (wrap, "Test" skipped), presses set the option and are never busy.
- main_trap: the main plugin's trap focus trigger (sdk/projects/main/main_trap.c) on level series:
  noise and a sharp scene never trigger, a passing peak triggers on the first sample clearly below
  it, a rest at the top after a few samples, a slow climb is no top, floor, sensitivities,
  cool-down, a gap starts over.
- main_roll: the main plugin's "Film roll" (sdk/projects/main/main_roll.c) with the "Next recipe"
  and "Next look" actions: the counter text, a new frame per PRIM block that was free (several in
  one tick once, skipped ones apart), Off, a loaded length keeps the frame and a changed one
  rewinds, a running roll refuses both actions with "Film n/len", a full roll loads a new one.
- act_recipe: the main plugin's "Next recipe" Button Function action (sdk/projects/main/act_recipe.c)
  with act_look.c's name box: the recipe table (HUD names with the mode, values in range, unique),
  presses set all five Look options and step on from the recipe found, a moved look name is kept.
- main_diag: the main plugin's E-M10 II grain diagnosis (sdk/projects/main/main_diag.c,
  main_diag_stub.S): the counting stubs reach the stock targets with registers and stack unchanged,
  the jump-table entries are repointed only from stock and put back.
- main_grain: the main plugin's E-M10 II "Grain" option (sdk/projects/main/main_grain.c,
  main_grain_stub.S) on fake firmware words and tables: the chroma stub reaches the null return with
  registers and stack unchanged, the mixer stub writes the stock block but source-0 Cb/Cr and the
  texture gain and returns for the builder, Weak/Strong change the three words, the two key rows and
  both tone tables (Muted curve, copied again when it changes), Off puts all back, foreign values
  are left alone, a failed firmware check makes the option inert.
- main_grain_size: the main plugin's E-M10 II "Grain size" option (sdk/projects/main/main_grain_size.c,
  main_grain_size_stub.S) on fake firmware words: the stub, entered as the request-kind dispatcher
  calls it, shrinks only the grain texture request's source rectangle by the level's factor and
  reaches the stock kind-3 entry with the dispatcher's registers, the kind-3 table word is repointed
  only from stock and put back, foreign values are left alone, a failed firmware check makes the
  option inert.
- main_vignette: the main plugin's E-M10 II "Vignette" option (sdk/projects/main/main_vignette.c)
  on fake shading curves: nothing written while Stock, Off/Soft/Strong/Heavy scale the darkening,
  Stock restores exactly, neighbours untouched, foreign curves and a checksum mismatch refused.
- main_tint: the main plugin's E-M10 II "Tint" option (sdk/projects/main/main_tint.c,
  main_tint_stub.S) on fake firmware words and tables: the stub picks three curve pointers from the
  published groups (tone set, R/G/B, mode and space entry) into the RGB-curve selector's outputs and
  returns for the builder, or goes on to the default; Look/Test with Grain on fill the two key rows
  and publish per-channel tinted copies of the stock gamma curves in alternating buffers (quiet time),
  Off and Grain Off put all back, a foreign row is left alone, a failed firmware check is inert.
- main_exif: the main plugin's E-M10 II "Name in EXIF" option (sdk/projects/main/main_exif.c) on a
  fake property registry and settings cache: the text (recipe and look, look alone, cut at 63), only
  the Artist word repointed while the Copyright switch is On, switch and Copyright copies only with
  the cache word holding the store object (filled when empty, repaired), menus and Off give back,
  wrong heads wait, the override table, changed words and writes into a copy stop the module.
- release_em10ii: the E-M10 II shutter release (sdk/lib/release_em10ii.c) against a mock of
  ui_key_inject_level and a model of UI_IN and TAKE: half press, full press at RdyTrig2Wait, full
  then half release once StlTake is in TAKE's history; refusals without a key write; no
  RdyTrig2Wait, no take, a refused full press, the real button during the wait and a half press
  lost to a real kind-0 line all end with our presses released; a stuck UI_IN latches FAILED
  without a write into the busy ring, and clear brings it back.
- afc_sm: the contrast client's attach/detach state machine (sdk/lib/afc_sm.c): boot delay, settle
  and cooldown, the stop on a gate, the callback's stop, a stop pending while live view is off, and
  every error path ending passive.
- hooks_em10ii: the E-M10 II hook runtime (sdk/arch/em10ii/hooks.c) on the real appevent_post and
  cw_updateDisplay spans: install, calls through stub and trampoline, remove, EBYTES and the
  bounded I-cache wait (stuck ICBUSY -> EICACHE, stock bytes back), and a one-byte code patch.
- fnfunc_em10ii: the Button Function entries (sdk/lib/fnfunc_em10ii.c) on the stock image's tables
  (skipped without it), over the event layer and the E-M10 II hook runtime: the stock checks and
  the argument refusals, the install with consistent tables at every swap and its rollback, lists
  and labels for the five buttons, the lazy event install and the press callbacks.
- shot_em10ii: the screenshot on the E-M10 II body (sdk/lib/shot_pix.c): the EVF's 640 x 480 OSD
  scaled 1.6x by nearest pixel and the LCD's 1:1, RGB palettes with alpha 0..32 and the global
  alpha, blending, the start and abort rules, the LCD and EVF layouts in PRIM block 0.
- shot_em10ii run: the E-M10 II screenshot (sdk/lib/shot.c) on a fake LCD display against mocks
  of the image pool and the file server: the body's lend of PRIM block 0 (another block given
  back, a refused alloc), the start rules (a PRIM frame in flight, prop 0xE951, a pool over block
  0, movie, playback), a whole shot with the raw pieces while a still takes block 1, and aborts
  during the PPM (block 0 back first, the partial PPM removed) and during the raw pieces (the PPM
  kept).
- ui_em10ii: the E-M10 II settings tab (sdk/lib/ui.c, ui_em10ii.c) on the stock image's bytes of
  every table it checks or rewires: the option limits, the waits and stock refusals, the install
  with a consistency check at every flush, the rows, labels and styles, the pickers through the
  words the firmware calls, cfg sets, the value-column refresh, a late install, the rollback and
  the tab icon's image records.
"""

from pathlib import Path

import pytest
from conftest import (
    SIM,
    assert_exit,
    needs_toolchain,
    region,
    run_in_simulator,
    stock_image,
)

from fenykl import fwapi, sdk
from fenykl.assets import common_resource
from fenykl.firmware import TARGETS, unpack_firmware

pytestmark = needs_toolchain

PROJECTS = sdk.SDK / "projects"
# The timer block (timer_now 0x98900074); the core id 0x8050 is in the simulator's default memory.
TIMER = region("0x98900000,0x100")
EM10II = sdk.target("em10ii")
# E-M10 II DRAM up to the GUI and menu data with its uncached alias (the mock bodies are apart).
EM10II_DRAM = ("--memory-alias", "0x60000000,0x2000000,0xa0000000")


PROGRAMS = {
    "main_fmt": {
        "sources": [
            SIM / "main" / "test_main_fmt.c",
            PROJECTS / "main" / "main_fmt.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "hud_rle": {
        "sources": [
            SIM / "hud" / "test_hud_rle.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "main_dof": {
        "sources": [
            SIM / "main" / "test_main_dof.c",
            PROJECTS / "main" / "main_dof.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "main_batt": {
        "sources": [
            SIM / "main" / "test_main_batt.c",
            PROJECTS / "main" / "main_batt.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "feat_focus": {
        "sources": [
            SIM / "main" / "test_feat_focus.c",
            PROJECTS / "main" / "feat_focus_filter.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "main_fmeter": {
        "sources": [
            SIM / "main" / "test_main_fmeter.c",
            PROJECTS / "main" / "main_fmeter.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "main_rbswap_base": {
        "sources": [
            SIM / "main" / "test_main_rbswap_base.c",
            PROJECTS / "main" / "main_rbswap_base.c",
            SIM / "main" / "rbswap_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore"],
        "target": EM10II,
    },
    "main_look": {
        "sources": [
            SIM / "main" / "test_main_look.c",
            SIM / "main" / "look_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "target": EM10II,
    },
    "main_refresh": {
        "sources": [
            SIM / "main" / "test_main_refresh.c",
            SIM / "main" / "look_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "target": EM10II,
    },
    "main_startmode": {
        "sources": [
            SIM / "main" / "test_main_startmode.c",
            SIM / "main" / "startmode_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["setting_set", "setting_get", "ui_key_get_state"],
        "target": EM10II,
    },
    "act_look": {
        "sources": [
            SIM / "main" / "test_act_look.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "target": EM10II,
    },
    "main_still": {
        "sources": [
            SIM / "main" / "test_main_still.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "main_trap": {
        "sources": [
            SIM / "main" / "test_main_trap.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "main_roll": {
        "sources": [
            SIM / "main" / "test_main_roll.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "target": EM10II,
    },
    "act_recipe": {
        "sources": [
            SIM / "main" / "test_act_recipe.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "target": EM10II,
    },
    "main_diag": {
        "sources": [
            SIM / "main" / "test_main_diag.c",
            PROJECTS / "main" / "main_diag_stub.S",
            SIM / "main" / "diag_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "ldflags": ["-Wl,--section-start=.fw.diagchroma=0x604ba53d",
                    "-Wl,--section-start=.fw.diagmixer=0x604acc95"],
        "target": EM10II,
    },
    "main_grain": {
        "sources": [
            SIM / "main" / "test_main_grain.c",
            PROJECTS / "main" / "main_grain_stub.S",
            SIM / "main" / "grain_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "ldflags": ["-Wl,--section-start=.fw.grainnull=0x604ba604",
                    "-Wl,--section-start=.fw.grainhelper=0x604ac945"],
        "target": EM10II,
    },
    "main_grain_size": {
        "sources": [
            SIM / "main" / "test_main_grain_size.c",
            PROJECTS / "main" / "main_grain_size_stub.S",
            SIM / "main" / "grain_size_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "ldflags": ["-Wl,--section-start=.fw.gsizekind3=0x6046ed33"],
        "target": EM10II,
    },
    "main_vignette": {
        "sources": [
            SIM / "main" / "test_main_vignette.c",
            SIM / "main" / "look_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "target": EM10II,
    },
    "main_tint": {
        "sources": [
            SIM / "main" / "test_main_tint.c",
            PROJECTS / "main" / "main_tint_stub.S",
            SIM / "main" / "tint_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore", "irq_lock", "irq_unlock",
                   "dcache_flush_all"],
        "ldflags": ["-Wl,--section-start=.fw.tintspace=0x604bdd42",
                    "-Wl,--section-start=.fw.tinttone2=0x604bdd81",
                    "-Wl,--section-start=.fw.tintpick=0x604b8049",
                    "-Wl,--section-start=.fw.tintdefault=0x604b8320"],
        "target": EM10II,
    },
    "main_exif": {
        "sources": [
            SIM / "main" / "test_main_exif.c",
            SIM / "main" / "rbswap_fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["psw_get", "irq_disable_all", "irq_mask_restore"],
        "target": EM10II,
    },
    "afc_sm": {
        "sources": [
            SIM / "afc" / "test_afc_sm.c",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "target": EM10II,
    },
    "release_em10ii": {
        "sources": [
            SIM / "release_em10ii" / "test_release.c",
            SIM / "release_em10ii" / "fw.S",
            SIM / "hooks_em10ii" / "sim_start.S",
        ],
        "memory": [EM10II_DRAM, region("0x6eb00000,0x10000")],
        "mocked": ["ui_key_inject_level", "OlyTaskWakeup"],
        "target": EM10II,
    },
}


@pytest.mark.parametrize("name", list(PROGRAMS))
def test_program_in_the_simulator(name, tmp_path):
    program = PROGRAMS[name]
    result = run_in_simulator(tmp_path, f"{name}sim", **program)
    assert_exit(result, 0, program["sources"][0].relative_to(SIM.parent.parent))


# appevent_post's span under a sim-only name: the SDK binds appevent_post itself (target.toml
# sdk_hooks), so the hook mechanism test hooks the same bytes under another name.
SIMEVENT_EM10II_TOML = """
[simevent_post]
address = 0x60042428
saves = ["d2", "d3", "a2"]
frame = 0x10
evidence = "high"
returns = "int"
args = ["d unsigned event", "d unsigned param", "a unsigned flag"]
note = "sim-only alias of the E-M10 II appevent_post mock"

[simevent_post.hook]
entry = "call"
relocate = "83 f1 e6 fc a9 da 84 c1 a1"
cpu1 = "cpu0-only"
cpu1_evidence = "synthetic simulator-only target"
note = "appevent_post's entry bytes"
"""


def _firmware_toml(tmp_path: Path, extra: str) -> Path:
    """The real firmware.toml plus sim-only declarations."""
    toml = tmp_path / "firmware.toml"
    toml.write_text((EM10II.dir / "firmware.toml").read_text() + extra)
    return toml


def test_em10ii_hooks_run_in_the_simulator(tmp_path):
    """E-M10 II hooks.c on the real appevent_post and cw_updateDisplay spans, incl. the I-cache path."""
    hooks = SIM / "hooks_em10ii"
    result = run_in_simulator(
        tmp_path,
        "hooksim_em10ii",
        [hooks / "test_hooks.c", hooks / "sim_start.S", hooks / "fw.S"],
        # DRAM (targets, payload, stack) with its uncached alias, the byte appevent_post's span
        # reads, the mock bodies. CHCTR 0x8070 is in the simulator's default memory.
        [
            ("--memory-alias", "0x60000000,0x1000000,0xa0000000"),
            region("0xa1c18000,0x1000"),
            region("0x6eb00000,0x10000"),
        ],
        mocked=[
            "appevent_post",
            "cw_updateDisplay",
            "irq_lock",
            "irq_unlock",
            "dcache_flush_all",
        ],
        firmware=_firmware_toml(tmp_path, SIMEVENT_EM10II_TOML),
        target=EM10II,
        hooks=["simevent_post", "cw_updateDisplay"],
        cpu1_unproven=["cw_updateDisplay"],
    )
    assert_exit(result, 0, "tests/sim/hooks_em10ii/test_hooks.c")


# (run address, bytes) of every stock table lib/fnfunc_em10ii.c checks or copies.
FNFUNC_REGIONS = [
    (0x603AA9E0, 4 * 0x404),  # settings map {prop, element}
    (0x6038EEB4, 0x6038EFBA - 0x6038EEB4),  # Fn1, REC, Fn2, arrows, L-Fn value lists
    (0x6038FB40, 28 * 2),  # Fn3's value list
    (0x60390B7C, 0x60390BF4 - 0x60390B7C),  # Fn1, REC, Fn2, arrows, L-Fn store records
    (0x60392B5C, 0x14),  # Fn3's store record
    (0x60D70174, 38 * 12),  # row value cells
    (0x60D7243C, 8 * 0x24),  # Custom B button rows
    (0x60D3435C, 12 * 8),  # picker init entries
    (
        0x60D78A10,
        0x60D79058 - 0x60D78A10,
    ),  # names, icons, help, footer, the 15 key entries
]


def _fnfunc_image(workdir: Path) -> Path:
    """sim_image[]: the stock bytes of FNFUNC_REGIONS at their run addresses."""
    fw = unpack_firmware(stock_image("em10ii"))
    code = fw.blocks[fw.find_block("main-code-01")].body
    base = TARGETS["em10ii"].load_addresses["main-code-01"]
    arrays, entries = [], []
    for i, (address, size) in enumerate(FNFUNC_REGIONS):
        chunk = code[address - base : address - base + size]
        arrays.append(
            f"static const uint8_t r{i}[] = {{{', '.join(map(str, chunk))}}};"
        )
        entries.append(f"\t{{0x{address:x}u, {size}u, r{i}}},")
    path = workdir / "image.c"
    path.write_text(
        "#include <stdint.h>\n\n"
        "struct sim_region {\n\tuint32_t addr, len;\n\tconst uint8_t *bytes;\n};\n\n"
        + "\n".join(arrays)
        + "\n\nconst struct sim_region sim_image[] = {\n"
        + "\n".join(entries)
        + f"\n}};\nconst unsigned int sim_image_n = {len(FNFUNC_REGIONS)};\n"
    )
    return path


def test_em10ii_fnfunc_runs_in_the_simulator(tmp_path):
    """The Button Function entries on the stock tables, with presses through the patched
    appevent_post on a recording mock at its real address."""
    sim = SIM / "fnfunc_em10ii"
    result = run_in_simulator(
        tmp_path,
        "fnfuncsim",
        [
            sim / "test_fnfunc.c",
            _fnfunc_image(tmp_path),
            SIM / "hooks_em10ii" / "sim_start.S",
            sim / "fw.S",
        ],
        # DRAM with its uncached alias; the timer; the mock bodies.
        [EM10II_DRAM, TIMER, region("0x6eb00000,0x10000")],
        mocked=[
            "appevent_post",
            "psw_get",
            "irq_disable_all",
            "irq_mask_restore",
            "irq_lock",
            "irq_unlock",
            "dcache_flush_all",
            "OlyTaskSleep",
        ],
        target=EM10II,
    )
    assert_exit(result, 0, "tests/sim/fnfunc_em10ii/test_fnfunc.c")


# (run address, bytes) of every stock region the settings tab checks, copies or swaps.
UI_REGIONS = [
    (0x60D2E2AC, 0x60D2E4BC - 0x60D2E2AC),  # letter list RIGHT and OK records
    (0x60D2E81C, 0x60),  # config 0x40's RIGHT and OK records
    (0x60D31468, 0x60D31540 - 0x60D31468),  # configs 0x30 .. 0x40
    (0x60D33E9E, 0x60D34020 - 0x60D33E9E),  # tab ids, tab list, row-id lists
    (0x60D36A5C, 14 * 8),  # tab -> config
    (0x60D3C5B4, 0x60D3C8B4 - 0x60D3C5B4),  # tab records, icons, row styles
    (0x60D4F020, 0x60D4F9C4 - 0x60D4F020),  # letter titles, helps, page records
    (0x60B003FC, 0x220 * 12),  # ModeCheck rules
    (0x615F3FBC, 4),  # letter list object pointer (.data1)
    (0x615F4B14, 28),  # option picker handlers (.data1)
]
# The image table words [2040..2043] of the common resource (uncached DRAM, outside EM10II_DRAM).
UI_COMMON_REGIONS = [(0xA2BD8610, 16)]
# .data1 runs at DATA1 and sits at DATA1_FILE in the main code block.
DATA1, DATA1_FILE = 0x615DC540, 0x1AEFE0


def _ui_image_source(workdir: Path) -> Path:
    """sim_image[]: the stock bytes of UI_REGIONS and UI_COMMON_REGIONS at their run addresses."""
    stock = stock_image("em10ii")
    fw = unpack_firmware(stock)
    code = fw.blocks[fw.find_block("main-code-01")].body
    base = TARGETS["em10ii"].load_addresses["main-code-01"]
    common = common_resource(stock)
    chunks = []
    for address, size in UI_REGIONS:
        start = address - DATA1 + DATA1_FILE if address >= DATA1 else address - base
        chunks.append((address, code[start : start + size]))
    for address, size in UI_COMMON_REGIONS:
        start = common.off(address)
        chunks.append((address, common.data[start : start + size]))
    arrays, entries = [], []
    for i, (address, chunk) in enumerate(chunks):
        size = len(chunk)
        arrays.append(
            f"static const uint8_t r{i}[] = {{{', '.join(map(str, chunk))}}};"
        )
        entries.append(f"\t{{0x{address:x}u, {size}u, r{i}}},")
    path = workdir / "image.c"
    path.write_text(
        "#include <stdint.h>\n\n"
        "struct sim_region {\n\tuint32_t addr, len;\n\tconst uint8_t *bytes;\n};\n\n"
        + "\n".join(arrays)
        + "\n\nconst struct sim_region sim_image[] = {\n"
        + "\n".join(entries)
        + f"\n}};\nconst unsigned int sim_image_n = {len(chunks)};\n"
    )
    return path


def test_em10ii_ui_runs_in_the_simulator(tmp_path):
    """E-M10 II settings tab on the stock bytes of its tables, against mocks of the picker factory,
    the picker's stock handler (at its real address) and the card gate's USB and media reads, with
    the real cfg and log libraries."""
    stock_fn = (
        fwapi.load(EM10II.dir / "firmware.toml").data["menu_picker_stock_fn"].address
    )
    ui = SIM / "ui_em10ii"
    result = run_in_simulator(
        tmp_path,
        "uisim_em10ii",
        [
            ui / "test_ui.c",
            _ui_image_source(tmp_path),
            SIM / "hooks_em10ii" / "sim_start.S",
            ui / "fw.S",
        ],
        # DRAM up to the GUI and menu data with its uncached alias, the image table words, the
        # timer, the mock bodies.
        [
            EM10II_DRAM,
            region("0xa2bd8600,0x100"),
            TIMER,
            region("0x6eb00000,0x10000"),
        ],
        mocked=[
            "psw_get",
            "irq_disable_all",
            "irq_mask_restore",
            "irq_lock",
            "irq_unlock",
            "dcache_flush_all",
            "OlyTaskSleep",
            "menu_picker_create",
            "ui_key_get_state",
            "fileif_get_media_status",
            "malloc",
            "free",
        ],
        ldflags=[f"-Wl,--section-start=.fw.picker_stock=0x{stock_fn:x}"],
        target=EM10II,
    )
    assert_exit(result, 0, "tests/sim/ui_em10ii/test_ui.c")


def test_em10ii_shot_runs_in_the_simulator(tmp_path):
    """E-M10 II screenshot rules and pixel work: shot_pix.c built with the E-M10 II body."""
    result = run_in_simulator(
        tmp_path,
        "shotsim_em10ii",
        [SIM / "shot" / "test_shot_em10ii.c", SIM / "hooks_em10ii" / "sim_start.S"],
        # DRAM (payload, stack) with its uncached alias, the mock section.
        [
            ("--memory-alias", "0x60000000,0x1000000,0xa0000000"),
            region("0x6eb00000,0x10000"),
        ],
        target=EM10II,
    )
    assert_exit(result, 0, "tests/sim/shot/test_shot_em10ii.c")


def test_em10ii_shot_run_in_the_simulator(tmp_path):
    """E-M10 II screenshot (shot.c, the body's lend) on a fake LCD display against mocks of the
    image pool, the file server and the kernel."""
    run = SIM / "shot_em10ii"
    result = run_in_simulator(
        tmp_path,
        "shotrun_em10ii",
        [run / "test_shot_run.c", SIM / "hooks_em10ii" / "sim_start.S", run / "fw.S"],
        # DRAM up to the GUI, display and pool data with its uncached alias, PRIM block 0, the
        # live-view and OSD buffers with theirs, the display registers, the timer, the mock bodies.
        [
            ("--memory-alias", "0x60000000,0x2000000,0xa0000000"),
            ("--memory-alias", "0x63000000,0x2000000,0xa3000000"),
            ("--memory-alias", "0x7e000000,0x2000000,0xbe000000"),
            region("0x9c000000,0x2000"),
            TIMER,
            region("0x6eb00000,0x10000"),
        ],
        mocked=[
            "psw_get",
            "irq_disable_all",
            "irq_mask_restore",
            "irq_lock",
            "irq_unlock",
            "dcache_flush_all",
            "OlyTaskSleep",
            "sprintf",
            "ui_key_get_state",
            "fileif_get_media_status",
            "rpc_fopen",
            "rpc_fclose",
            "rpc_fwrite",
            "rpc_fremove",
            "imgbuff_alloc",
            "imgbuff_addr",
            "imgbuff_free",
        ],
        target=EM10II,
        timeout=300,
    )
    assert_exit(result, 0, "tests/sim/shot_em10ii/test_shot_run.c")
