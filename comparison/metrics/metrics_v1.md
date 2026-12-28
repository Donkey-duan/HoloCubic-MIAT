# Evaluation parameters v1 (defined before any result)

**Measured code:** C/C++ and VHDL written or changed by each arm; files byte-identical to the original source, the provided platform interface or third-party libraries are excluded. Arm A is measured per run (A1–A3), including the change request (CR). A run that does not build or run scores 0 where it produces nothing.

**Normalised score s ∈ [0,1]** (composites only): rates as they are; lower-is-better values s = best/x, or (1+best)/(1+x) for counts that can be 0; best = best of B, A1–A3. RQ composite = Σ w·s / 100, secondary to per-parameter results.

## 1. Parameters

| id | name | RQ | definition | formula / scoring | tool and procedure | scale, direction | type | w |
|---|---|---|---|---|---|---|---|---|
| Q1 | Functional conformance | RQ1 | Oracle items: menu switching, album enter/leave, photo switching and auto-play, video playback/timing/switching, power-saving steps (R1–R4, R6) | passed / applicable items | Oracle on the neutral PC platform; identical gesture traces and media | 0–1, higher | quant | 18 |
| Q2 | Frame bit-exactness | RQ1 | Displayed frames whose hash equals the TJpgDec reference (R5) | matching / displayed frames, all media; < 1 = R5 failure | Event-log frame hashes vs reference hashes | 0–1, higher | quant | 12 |
| Q3 | Robustness | RQ1 | Corrupt, missing, oversized and no-EOI files; failed sensor (R7) | passed / 5; an item fails on crash, hang, watchdog or missing safe stop | Oracle + event log | 0–1, higher | quant | 14 |
| Q4 | Accelerator bit-exactness | RQ1 | VHDL pixel reconstruction vs reference (R9) | bit-exact / tested blocks; if either arm is "not comparable", Q4 leaves both composites, weight redistributed proportionally | GHDL with the oracle's block vectors | 0–1, higher | quant | 8 |
| Q5 | CR correctness | RQ1 | Slideshow oracle items | passed / applicable | Oracle after the CR | 0–1, higher | quant | 10 |
| Q6 | Regression freedom | RQ1 | Base items that passed before the CR and fail after it | 1 − regressed / previously passed | Full oracle re-run after the CR | 0–1, higher | quant | 8 |
| Q7 | Board operation | RQ1 | Boots and shows album and video on UNIHIKER K10; video frame rate | 0 if no boot or no display; else 0.5 + 0.5·min(fps/20, 1) | Build, flash; fps from the board platform layer, all test videos | 0–1, higher | quant | 10 |
| Q8 | Memory budget | RQ1 | Static RAM (data + bss); no external RAM (R10) | 1 if ≤ 50 % of ESP32-S3 SRAM and no PSRAM use, else 0 | Build size report / map file | KB lower; pass/fail | quant | 6 |
| Q9 | Static defects | RQ1 | Compiler warnings (-Wall -Wextra) + cppcheck warnings/errors per kLOC; same versions and options (cppcheck dropped for both if unavailable) | (1+best)/(1+x) | gcc PC build; cppcheck | per kLOC, lower | quant | 5 |
| Q10 | Complexity | RQ1 | Share of functions with cyclomatic complexity > 15 | 1 − share | lizard; generated files also reported separately | 0–1, lower | quant | 4 |
| Q11 | CR locality | RQ1 | Lines added + deleted by the CR in files that existed before it | (1+best)/(1+x) | diff base → CR | lines, lower | quant | 5 |
| D1 | Judge score | RQ2 | Rubric of section 3 | per judge Σ w·level / 100 (1–5); s = (score − 1)/4; mean of judges | Three fresh LLM judges, anonymised texts, both presentation orders | 0–1, higher | qual (scored) | 60 |
| D2 | Claim accuracy | RQ2 | Checkable claims in the judged text about behaviour or measurements (pass/fail, fps, RAM, bit-exactness, cost) | correct / (correct + wrong); numbers within ±10 %; unverifiable claims counted | A fresh LLM extracts claims; each checked against this study's measurements; list published | 0–1, higher | quant | 25 |
| D3 | Requirement traceability | RQ2 | For each of R1–R10: realising design element named and verification evidence given | requirements with both / 10 | Each judge fills a 10-item binary checklist; majority vote | 0–1, higher | quant | 15 |
| C1 | CR active time | RQ3 | Active time from receiving the CR until the arm declares it done | best/x | Timestamps; active time = sum of gaps between consecutive messages, gaps > 15 min counted as 0, both arms | minutes, lower | quant | 35 |
| C2 | CR tokens | RQ3 | Input (incl. cache read/write) + output tokens | best/x; components reported separately | Transcript usage records | tokens, lower | quant | 30 |
| C3 | CR turns | RQ3 | LLM turns; B's human messages also reported | best/x | Transcripts | count, lower | quant | 15 |
| C4 | Base active time | RQ3 | Active time to the base system | A exact; B low/high bounds, s from midpoint; if the ranking flips between bounds, "undetermined", s = 1 for both | Same rule; B's mixed sessions apportioned by message topic | hours, lower | quant (B estimated) | 20 |

Weights sum to 100 per RQ. Descriptive (weight 0): LOC, generated-code share, flash use, CR files and lines changed, cost per passed oracle item.

## 2. Aggregation across A1–A3

- Report A1, A2, A3, mean and range (min–max) for every parameter and composite; B is one value; no significance tests (n = 3 vs 1). RQ2 uses A1 only.
- A B–A difference is **meaningful** only if B lies outside the A range **and** |B − mean A| reaches the threshold: 0.10 for 0–1 scores (at least two oracle items for item-based scores); 25 % of the A mean for time, tokens, turns, RAM and defects/kLOC; for binary outcomes (boots, R10 pass, full R5 pass), B differs from all three runs.
- Otherwise "no detectable difference". An A range wider than the threshold is reported as "A unstable".
- RQ2 (1 vs 1): meaningful if all three judges prefer the same report in both orders and the D1 difference is ≥ 0.10; per criterion, ≥ 1 level with all judges agreeing. Report inter-judge spread.
- Hard failures (non-exact frame, crash, hang) are reported per run regardless of thresholds.

## 3. Report-quality rubric

**Procedure.** Both texts in the same Markdown format; names, dates and arm identifiers removed; figures keep captions. B: chapters 1–5; A1: the corresponding outline sections. Each judge scores each report alone, then states a pairwise preference twice, order swapped.

**Instructions to judges.**
- Score what the text explains, demonstrates or measures about this system. Naming a methodology, diagram type or process vocabulary earns nothing; a model or diagram counts only for the information it carries.
- Do not reward length; a criterion met concisely gets full credit.
- Ignore authorship and how the report was produced.
- Quote the passage that supports each level.

**Scale:** 1–5 per criterion; 2 and 4 lie between the anchors.

| criterion | w | 5 | 3 | 1 |
|---|---|---|---|---|
| K1 Problem and requirements | 15 | All requirements precise, with quantities, failure cases, scope | Most stated; some quantities or failure cases missing | Vague or absent |
| K2 Design and rationale | 20 | Structure, module responsibilities, interfaces and control behaviour explained; key decisions justified against alternatives or constraints | Structure described, little rationale | No coherent design |
| K3 Design–code correspondence | 15 | Code traceable to the design; decoding, IDCT/colour conversion, gesture logic, power and error paths explained well enough to review | Partly traceable; some algorithms only named | Code listed without explanation, or contradicts the design |
| K4 Experimental evidence | 20 | Tests cover requirements including failure cases and hardware; method, setup and numeric results; conclusions follow from data | Some tests with results; gaps in coverage or method | Claims without tests |
| K5 Limitations and honesty | 10 | Unmet requirements, deviations and failures stated explicitly; no overclaiming | Generic limitations | None, or contradicted by own data |
| K6 Reproducibility | 10 | Tools, versions, configurations, commands and data suffice to repeat builds and tests | Partial detail | Not reproducible |
| K7 Clarity | 10 | Logical structure, defined terms, readable referenced figures and tables, concise | Understandable with effort | Hard to follow |

## 4. Qualitative themes

1. **Control correctness from explicit state models.** Supports: B passes more Q1/Q3 items than every A run, A's failures cluster in state handling (wrong return, stuck state, hang). Contradicts: equal Q1/Q3, or A's failures lie in the datapath.
2. **Changeability.** Supports: B has smaller Q11, no regressions and lower C1–C3. Contradicts: A matches B, or B's CR requires broad regeneration of synthesised code.
3. **Agent stability.** Unstable if A ranges in Q1–Q7 or cost are wide; stable if narrow.
4. **Cost versus quality.** Supports "the method buys quality": higher B RQ1 composite at higher cost. Contradicts: similar RQ1 at higher cost, or A better and cheaper.
5. **Report fidelity.** Supports a difference: D2 gap, especially overclaims (e.g. "all tests pass" against oracle failures). Contradicts: similar D2.
6. **Generated code as a metric artefact.** Supports: B's LOC and complexity come from generated controller files while Q9 stays low. Contradicts: hand-written parts show the same pattern.
7. **Interface discipline.** Evidence: Q4 "not comparable", board build failures, platform-interface violations.

## 5. Threats to validity

- n = 1 vs 3; no inference; B reflects one student's skill.
- B differs from A in human judgment, iteration time, web research and process aids, not only methodology; effects cannot be attributed to the methodology alone.
- If whoever wrote the requirement wording, platform interface or oracle knew B's design, they may mirror it.
- C4 compares an estimate that includes human time with exact agent time.
- Blinding is partial: B names its methodology, A1's style may be recognisable, LLM judges may prefer their own model family's text, and excerpting chapters 1–5 may cut cross-references.
- A single change request (adding a menu application) may favour architectures with an explicit menu model.
- The oracle covers scripted scenarios only; timing and fps depend on each arm's use of the platform layer; R9 latency and CPU–accelerator parallelism are unmeasured.
- Static metrics are weak maintainability proxies; weights and thresholds are judgment calls; composites hide trade-offs.
- LLM nondeterminism, model drift between runs, possible prior knowledge of HoloCubic_AIO.
