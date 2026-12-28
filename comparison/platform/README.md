# PC platform for the cube display

Your program uses only the functions in `hal.h` and provides:

```c
void setup(void);   /* called once */
void loop(void);    /* called again and again */
```

Do not write `main()`: `main_neutral.c` provides it.

## Build and run

```sh
gcc -O2 -Wall -Wextra -pthread -I<platform> -o app.exe <your .c files> <platform>/hal_neutral.c <platform>/main_neutral.c
./app.exe <sd_root> <scenario.csv> <events.jsonl> [--fail-imu] [--tail-ms N]
```

- `sd_root`: folder that plays the SD card. `hal_file_open("/image/a.jpg")` opens `<sd_root>/image/a.jpg`.
- `scenario.csv`: lines `t_ms,ax,ay,az,gx,gy,gz`. `hal_imu_read()` returns the last line whose `t_ms` is not later than the current time. Before the first line it returns `0,0,16384`.
- `--fail-imu`: `hal_imu_read()` always returns -1, to simulate a broken sensor.
- The run ends when the time passes the last scenario line plus the tail (default 2000 ms).

## Time

Time is simulated:

- It moves 50 µs each time `loop()` returns.
- It moves 10 µs on every `hal_millis()` call.

A program that blocks inside `loop()` without calling `hal_millis()` stops the clock. If `setup()` or a single `loop()` call does not return within 5 s of real time, the run stops with exit code 3.

## What is recorded

The events file has one JSON object per line:

| `ev` | fields | when |
|---|---|---|
| `open` | `path` | `hal_file_open()` or `hal_file_load()` |
| `frame` | `tag`, `hash` | `hal_lcd_frame_done()`. `hash` is the 32-bit FNV-1a hash of the 240×240 frame buffer (pixels row by row, low byte first). |
| `cpu` | `mhz` | `hal_cpu_freq()` changes the frequency |
| `backlight` | `pct` | `hal_backlight()` |
| `log` | `msg` | `hal_log()` |
| `hang` / `end` | | end of the run |

## Settings

`cmp_config.h` holds the values every run uses: the motion sampling period, the album interval, the video frame rate, and the idle times of the power saving.

## Display

The display is 240×240 RGB565. `hal_lcd_push(x, y, w, h, px)` writes a rectangle; parts outside the screen are dropped. Call `hal_lcd_frame_done()` once after a whole image is on the screen.
