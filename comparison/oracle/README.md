# Oracle: requirement-based tests (metrics_v1 Q1-Q6)

```sh
python -I oracle/oracle.py "<build command; {exe} = program to write>" <arm> <out.json> [--vhdl DIR] [--cr]
python -I oracle/tests/test_oracle.py          # the oracle's own tests (about 2 min)
sh b_adapter/build_b.sh <exe>                  # arm B on the neutral platform (main_b.c: rst(); grafcet0();)
```

Every expected value comes from the requirements (`arm_a/task_base.md`, `task_cr1.md`), `platform/README.md`,
`platform/cmp_config.h`, `ACCEL_SPEC.md` and the data files; nothing from either arm's code.

| part | what it does |
|---|---|
| `refdec.c` | the reference: upstream TJpgDec R0.03 (its own `tjpgdcnf.h`, `jd.swap = 0`), jd_decomp at scale 0 into a cleared 240×240 buffer, the platform's FNV-1a frame hash; an MJPEG file is cut at every SOI |
| `scen.py` | gesture traces (`scenarios/*.csv`): short tilt 200 ms (one sample of a 200 ms sampler, whatever its phase), long press 700 ms (3 or 4 samples), gestures ≥ 1 s apart; 0.61 g tilts |
| `make_data.py` | damaged SD roots for R7: corrupt entropy data, files cut before EOI, a 320×240 photo and an MJPEG with a 300 KB and a 320×320 frame, empty folders |
| `oracle_tb.vhd` | neutral GHDL bench for `pixpipe_top` (ACCEL_SPEC protocol), all MCUs of `golden/pp_photos.txt` |
| `oracle.py` | builds the arm, runs the scenarios, recognises each screen by its hash and scores O1–O11 |

Screens are recognised by hash: a frame is a menu card, photo, slide or video frame when its hash equals the
reference decode of that file. Single-colour frames (a cleared screen, the black lead-in of a video) identify nothing.

## Items

| id | req | passes when |
|---|---|---|
| O1.1–1.3 | R2 | a menu card at 2 s; a tilt left shows the other card; a tilt right the first again |
| O2.1–2.2 | R1 | one forward sample does not enter; a long press shows a photo, not before its third sample (≥ 400 ms) |
| O3.1–3.3 | R3 | a tilt left moves to an adjacent photo, a tilt right back; auto-play: ≥ 3 changes, gaps `PIC_SWITCH_MS` −200/+300 ms, the first ≤ +300 ms after the last change, one constant ±1 step |
| O4.1 | R1 | a long lean back shows a menu card (not before its third sample) and no photo afterwards |
| O5.1–5.5 | R4 | the first video's first picture; ≥ 90 % of its distinct frames in order, median gap 1000/`VIDEO_FPS` ± 10 %; the next video follows its last frame without another screen; a tilt left plays an adjacent video, a tilt right the previous one again |
| O6.1 | R5 | every non-uniform frame of the normal runs equals a reference frame |
| O7.1–7.3 | R6 | 160 MHz at `IDLE_160_MS` and 80 MHz at `IDLE_80_MS` after entering video (−0.5 s/+1 s around the press), none earlier; 240 MHz ≤ 0.6 s after a tilt |
| O8.1–8.4 | R7 | corrupt / empty / oversized / no-EOI card: exit 0, no hang, a menu card after the last return and another card after one more tilt |
| O9.1 | R7 | `--fail-imu`: exit 0, no hang, no frame after 2 s, while the same program draws after 2 s with a working sensor |
| O10.1 | R9 | all MCUs bit-exact, no timeout; `n/a` when there is no `pixpipe_top` or its ports differ from the spec |
| O11.1–11.6 | CR1 | slide card reachable; first slide; auto-play in order every `SLIDE_SWITCH_MS` −200/+300 ms; manual switching; long lean back; no base item fails on `sd_cr1` |

Left and right are not tied to a direction (the requirements do not say which way is "next"): a tilt must
reach an adjacent item and the opposite tilt must come back.
