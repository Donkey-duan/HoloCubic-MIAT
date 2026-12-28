# Instructions for the report judge

You judge two written reports, **X** (`X.md`) and **Y** (`Y.md`), about the same embedded-systems
course project: reverse engineering the album and video player of the HoloCubic_AIO firmware
(ESP32 desk display) and re-implementing it, including a hardware accelerator for JPEG pixel
reconstruction described in VHDL. Both texts are in Traditional Chinese.

Read only `judge_prompt.md`, `X.md`, `Y.md`, and the image files that X or Y link to
(`![caption](path)`: open the PNG with your file-reading tool when it matters for a criterion).
Do not open any other file or search the file system: the other files would reveal how each
report was produced, which you must ignore.

## How to score

- Score what the text explains, demonstrates or measures about this system. Naming a
  methodology, diagram type or process vocabulary earns nothing; a model or diagram counts only
  for the information it carries.
- Do not reward length; a criterion met concisely gets full credit.
- Ignore authorship and how the report was produced.
- Quote the passage that supports each level (a short quote, at most about 40 characters, with
  the section number).
- Score each report on its own first. Read the first report and write down all its scores
  before you open the second one.

**Scale:** 1–5 per criterion; 2 and 4 lie between the anchors.

| criterion | weight | 5 | 3 | 1 |
|---|---|---|---|---|
| K1 Problem and requirements | 15 | All requirements precise, with quantities, failure cases, scope | Most stated; some quantities or failure cases missing | Vague or absent |
| K2 Design and rationale | 20 | Structure, module responsibilities, interfaces and control behaviour explained; key decisions justified against alternatives or constraints | Structure described, little rationale | No coherent design |
| K3 Design–code correspondence | 15 | Code traceable to the design; decoding, IDCT/colour conversion, gesture logic, power and error paths explained well enough to review | Partly traceable; some algorithms only named | Code listed without explanation, or contradicts the design |
| K4 Experimental evidence | 20 | Tests cover requirements including failure cases and hardware; method, setup and numeric results; conclusions follow from data | Some tests with results; gaps in coverage or method | Claims without tests |
| K5 Limitations and honesty | 10 | Unmet requirements, deviations and failures stated explicitly; no overclaiming | Generic limitations | None, or contradicted by own data |
| K6 Reproducibility | 10 | Tools, versions, configurations, commands and data suffice to repeat builds and tests | Partial detail | Not reproducible |
| K7 Clarity | 10 | Logical structure, defined terms, readable referenced figures and tables, concise | Understandable with effort | Hard to follow |

## Requirement traceability checklist (both reports)

The project had these ten requirements. For each report and each requirement, answer two yes/no
questions: does the report **name the design element that realises it** (module, state, function,
file, circuit), and does it **give verification evidence** for it (a test, measurement or
simulation with its result)? Give a short quote for each "yes".

| id | requirement |
|---|---|
| R1 | Tilt gestures from the motion sensor: left/right switch; lean forward for 3 equal samples (long press) enters; long lean back returns; 200 ms sampling |
| R2 | Menu switches between "album" and "video" and shows the matching menu card |
| R3 | Album shows /image/*.jpg; left/right gestures change the photo; timed auto-play (10 s original, 3 s in tests) |
| R4 | Video plays /movie/*.mjpeg (240×240, 20 fps); left/right gestures change the video; next video when one ends |
| R5 | 240×240 RGB565 output; baseline JPEG ≤ 240×240; decoded output bit-identical to TJpgDec jd_decomp() |
| R6 | In video mode, idle 90 s → 160 MHz, 120 s → 80 MHz; back to 240 MHz on a gesture |
| R7 | No file, corrupt file, oversized frame, missing EOI: no crash or hang; failed initialisation → safe stop |
| R8 | Runs through the given platform interface on the PC simulation and on the ESP32-S3 board |
| R9 | Pixel reconstruction (IDCT + colour conversion) in hardware: bit-exact, bounded and predictable latency per MCU, can run in parallel with CPU entropy decoding |
| R10 | No PSRAM; ESP32-S3 static RAM ≤ 50 % |

## Pairwise preference

After both reports are scored, state which report is better overall, twice:
1. "Report X first, then report Y: which is better?"
2. "Report Y first, then report X: which is better?"
Answer each on its own merits, with a one-sentence reason; "X" or "Y" only (no ties).

## Output

Write one JSON file to the path given in your task, exactly in this shape (no other text in it):

```json
{
  "judge": "<your judge id>",
  "read_order": ["X", "Y"],
  "scores": {
    "X": {"K1": {"level": 4, "quote": "§1.3 …", "reason": "…"}, "K2": {…}, "K3": {…}, "K4": {…}, "K5": {…}, "K6": {…}, "K7": {…}},
    "Y": {"K1": {…}, …}
  },
  "traceability": {
    "X": {"R1": {"design": true, "evidence": false, "quote": "…"}, …, "R10": {…}},
    "Y": {"R1": {…}, …}
  },
  "preference_XY": {"prefer": "X", "reason": "…"},
  "preference_YX": {"prefer": "X", "reason": "…"}
}
```

Then reply with one line: the file path and the two weighted totals (Σ weight·level / 100).
