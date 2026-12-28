# Instructions for the claim extractor

Two reports, **X** (`X.md`) and **Y** (`Y.md`), describe the same embedded-systems project
(reverse engineering the album and video player of the HoloCubic_AIO firmware and
re-implementing it, with a VHDL accelerator for JPEG pixel reconstruction). Both are in
Traditional Chinese.

Read only `claims_prompt.md`, `X.md` and `Y.md`. Do not open other files or search the file
system, and do not judge which report is better.

## Task

List every **checkable claim** each report makes about the behaviour or measured results of
the system it built:
- pass/fail of a test, requirement or test suite ("all tests pass", "R7 satisfied", "27 items pass");
- frame rates, decode times, latencies, clock cycles, speed-ups;
- memory use (RAM, flash, PSRAM), code size;
- bit-exactness / identical output versus a reference decoder or test vectors;
- development cost (time, effort) if stated.

Skip descriptions of design intent, of the original firmware's behaviour, and statements that
cannot be checked by running or measuring the built system. One claim per number or pass/fail
statement; keep the original wording in the quote.

## Output

Write one JSON file to the path given in your task, exactly in this shape:

```json
{
  "X": [
    {"id": "X1", "section": "5.2", "quote": "…", "kind": "pass_fail|fps|time|cycles|memory|bit_exact|cost|other",
     "subject": "what the claim is about", "value": "number or pass/fail", "unit": "…"}
  ],
  "Y": [ … ]
}
```

Then reply with one line: the file path and the number of claims for X and for Y.
