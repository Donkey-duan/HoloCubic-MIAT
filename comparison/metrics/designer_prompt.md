You are the evaluation designer of a small empirical software-engineering study. Define the evaluation parameters **before any result exists**. You will not see results, and your list will be frozen (hashed) as soon as you finish.

## Study

A university embedded-systems course asks each student to submit two reports on the same project, and then to compare the two development methods qualitatively and quantitatively, with evaluation parameters defined by AI (you).

**Project:** reverse engineering of HoloCubic_AIO, an open-source ESP32 firmware for a small cube display. The scope is the photo album, the video player (MJPEG), the gesture input from a motion sensor, the JPEG decoder, and a hardware accelerator (VHDL) for the decoder's pixel reconstruction. Requirements:

- R1 gestures: tilt left/right to switch; forward three samples in a row to enter; back three in a row to return; 200 ms sampling
- R2 menu between Album and Video, with a menu card each
- R3 album: show /image/*.jpg, switch by gesture, auto-play
- R4 video: /movie/*.mjpeg at 240×240, 20 fps, switch by gesture, next video at the end
- R5 output 240×240 RGB565; baseline JPEG; bit-exact with the reference decoder TJpgDec
- R6 power: lower the CPU clock after 90 s and 120 s of idle video, restore on a gesture
- R7 failure handling: missing files, corrupt files, oversized frames and missing EOI must not crash or hang; a failed initialisation goes to a safe stop
- R8 runs on a PC simulation and on an ESP32-S3 board through a given platform interface
- R9 pixel reconstruction (IDCT + colour conversion) in hardware: bit-exact, bounded latency per block, can run in parallel with the CPU's entropy decoding
- R10 no external RAM needed; at most 50% of the ESP32-S3 static RAM

**Arm B, "methodology + LLM":** a student working with an LLM (Claude Opus) over several days, following a structured design methodology:

- hierarchical functional decomposition
- a discrete-event (state-machine) model per module
- controller code synthesised mechanically from the models
- LLM-generated datapath and drivers
- a hardware-abstraction layer
- verification by simulation and on the board

The student also used generic LLM process aids (brainstorming, planning) and web research.

**Arm A, "LLM only":** the same LLM (Claude Opus), as an autonomous coding agent with file, shell, compiler and web tools. It receives:

- the original source code
- the same requirements, with R8 worded neutrally
- the same platform interface (C header, PC platform, board support files, accelerator interface)
- the test media
- the course report outline

It gets no methodology and no human help after the task is given. It produces the system and the report on its own. It runs three times independently (A1, A2, A3); the report of A1 is the submitted one.

**Change request (both arms, after the base system):** add a third application, "slideshow", selectable from the menu: show /slide/*.jpg every 5 s, switch by tilt, return by tilting back; album and video unchanged.

## What can be measured

- **Source code** of each arm: base, and after the change request.
- **A neutral PC platform.** Both arms run on it. It writes an event log: file opens, a hash of every displayed frame, CPU-frequency changes, hangs, a 5 s watchdog.
- **An oracle written from the requirements** (not from either implementation), with check items:
  - menu switching
  - entering and leaving the album
  - switching photos and auto-play
  - video playback, timing and switching
  - bit-exactness of every frame against the reference decoder
  - power-saving steps
  - the corrupt, missing, oversized and no-EOI files
  - the failed sensor
  - VHDL bit-exactness in GHDL (or "not comparable" if the accelerator interface differs)
  - the slideshow change request
- **Builds for a real ESP32-S3 board** (UNIHIKER K10): flash and RAM use from the build, frame rate measured by the board's platform layer, boots and displays or not.
- **Static analysis:** lines of code, cyclomatic complexity (lizard), compiler warnings with -Wall -Wextra, cppcheck if available.
- **Change-request diffs:** files and lines changed, and whether the earlier checks regressed.
- **Cost:**
  - Arm A: tokens, wall time and agent turns from the agent transcripts, exact.
  - Arm B, base system: estimated only, from conversation timestamps of sessions that mixed the base work with other work (report writing, an unrelated extension, planning).
  - The change request: measured exactly for both arms. It is the only clean cost comparison.
- **The two reports.** Arm B's report also has chapters on an extension Arm A did not build. Judges will compare A1's report with Arm B's chapters 1–5 only (problem, methods and tools, system design, code, experiments). Three fresh LLM judges score them, with author information hidden as far as possible. Arm B's report necessarily names its methodology.

## Your output

A Markdown document with:

1. A table of evaluation parameters. For each:
   - id
   - name
   - research question (RQ1 system quality, RQ2 documentation quality, RQ3 cost)
   - definition
   - formula or scoring rule
   - measurement tool and procedure
   - scale and direction (higher or lower is better)
   - quantitative or qualitative
   - weight

   Weights add up to 100 within each research question.
2. How to aggregate across A1–A3: for example mean and range, and what counts as a meaningful difference with n = 3.
3. **A report-quality rubric for the judges:** criteria, levels with descriptions, and the score scale. It must apply to both reports without favouring either method, so do not reward the use of any particular methodology or its terms as such.
4. Qualitative discussion themes to examine, with what evidence would support or contradict each.
5. Known threats to validity of this design that your parameters cannot remove.

Be concrete and measurable. Do not use parameters that need information the list above does not provide. Keep it under 1,800 words.
