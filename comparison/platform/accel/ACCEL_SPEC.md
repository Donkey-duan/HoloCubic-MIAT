# Pixel-reconstruction accelerator: interface

Requirement R9 asks for the pixel reconstruction of the JPEG decoder in hardware, described in VHDL. Pixel reconstruction means the inverse DCT plus the YCbCr→RGB565 colour conversion. Implement it behind the interface below, so that one test bench can drive it.

## Scope

- One MCU per run, 4:2:0 (H2V2) only: 6 blocks, Y0 Y1 Y2 Y3 Cb Cr, giving 16×16 pixels.
- **Reference:** TJpgDec R0.03, configured as `upstream/AIO_Firmware_PIO/lib/TJpg_Decoder/src` (JD_FORMAT 1 = RGB565). The output must be bit-exact with TJpgDec's `block_idct()` followed by its colour conversion in `mcu_output()`.
- **Inputs per block:**
  - 64 values, the int32 input of TJpgDec's `block_idct()`: coefficients already de-quantised with TJpgDec's pre-scaled tables, raster order.
  - One mode bit:
    - mode 0: run the inverse DCT
    - mode 1: the block has only a DC term; TJpgDec skips the inverse DCT and fills all 64 samples from the DC value (see `mcu_load()`)

## VHDL entity (VHDL-2008, GHDL 6.1)

```vhdl
entity pixpipe_top is
  port (
    CLK, RST : in  std_logic;                       -- RST synchronous, active high
    CW_EN    : in  std_logic;                       -- coefficient write: word = block*64 + raster index
    CW_ADDR  : in  integer range 0 to 383;
    CW_DATA  : in  signed(31 downto 0);
    MD_EN    : in  std_logic;                       -- mode write for one block
    MD_ADDR  : in  integer range 0 to 5;
    MD_DATA  : in  std_logic;                       -- 0 = inverse DCT, 1 = DC fill
    START    : in  std_logic;                       -- level: high = run this MCU
    FINISH   : out std_logic;                       -- level: high when the MCU is done, until START falls
    PR_ADDR  : in  integer range 0 to 255;          -- pixel RAM read, raster order of the 16x16 MCU
    PR_DATA  : out std_logic_vector(15 downto 0)    -- RGB565 (R in bits 15..11), combinational read
  );
end entity pixpipe_top;
```

## Protocol

The test bench uses a 100 MHz clock.

1. **Load:** writes the mode of each block and its 64 coefficients, one word per clock on the rising edge (`MD_EN`/`CW_EN` high for one clock each).
2. **Run:** sets `START` high and waits until `FINISH` is high. It records the number of clocks.
3. **Read:** reads the 256 pixels by changing `PR_ADDR`, one per clock, and compares them with the reference.
4. **Release:** sets `START` low and waits until `FINISH` is low. The next MCU follows.

The accelerator must accept any number of MCUs in a row.

## Test vectors

`golden/pp_photos.txt` (text, numbers separated by spaces), per MCU:

```
<mcu x> <mcu y>
<mode Y0> <64 values of Y0>
<mode Y1> <64 values of Y1>
<mode Y2> <64 values of Y2>
<mode Y3> <64 values of Y3>
<mode Cb> <64 values of Cb>
<mode Cr> <64 values of Cr>
<256 expected RGB565 words, raster order>
```

The vectors come from the test photos in `data/sd/image`, decoded by the reference.
