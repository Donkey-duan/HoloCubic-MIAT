-- pixpipe_top.vhd - pixel reconstruction accelerator of the JPEG decoder (VHDL-2008)
--
-- One 4:2:0 MCU per run: 6 blocks (Y0 Y1 Y2 Y3 Cb Cr) -> 16x16 RGB565.
-- Bit-exact with TJpgDec R0.03 (JD_FORMAT 1, JD_FASTDECODE 1):
--   block_idct()                 mode 0 (Arai-Agui-Nakajima, Q12 constants, int32 wrap)
--   DC fill of mcu_load()        mode 1 (sample = int16(trunc(coef0 / 256) + 128))
--   colour part of mcu_output()  YCbCr -> RGB888 (CVACC = 1024, truncating division,
--                                clip 0..255) -> RGB565
--
-- Micro-architecture (fixed schedule, no data-dependent timing):
--   IDLE   START = 1: take the loaded coefficient bank, switch CW/MD writes to the other bank
--   BLOCK  6 blocks x 16 clocks: clocks 0..7 one column per clock (8-point 1-D IDCT),
--          clocks 8..15 one row per clock (1-D IDCT + descale, or DC fill)
--   COLOR  64 clocks: one chroma sample per clock -> 2x2 pixels (4 Y samples share Cb/Cr)
--   DONE   FINISH = 1 until START = 0
--   Latency START -> FINISH: 1 + 6*16 + 64 = 161 clocks for every MCU (1.61 us at 100 MHz).
--
-- Ping-pong coefficient banks: while the engine works on bank A the CPU may already write the
-- next MCU into bank B (CW_EN / MD_EN are accepted in every state), so the entropy decoding of
-- MCU n+1 overlaps the reconstruction of MCU n.
-- Memories (behavioural arrays; access pattern fits block RAMs):
--   coefficients 2 x 384 x 32 bit: a column read takes one word of each of the 8 rows, so the
--   array maps to 8 RAMs split by (index / 8) mod 8, one read port each;
--   transpose buffer 64 x 32 bit (registers), samples 384 x 16 bit, pixel RAM 256 x 16 bit
--   (asynchronous read for PR_DATA as required by the interface).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity pixpipe_top is
  port (
    CLK, RST : in  std_logic;
    CW_EN    : in  std_logic;
    CW_ADDR  : in  integer range 0 to 383;
    CW_DATA  : in  signed(31 downto 0);
    MD_EN    : in  std_logic;
    MD_ADDR  : in  integer range 0 to 5;
    MD_DATA  : in  std_logic;
    START    : in  std_logic;
    FINISH   : out std_logic;
    PR_ADDR  : in  integer range 0 to 255;
    PR_DATA  : out std_logic_vector(15 downto 0)
  );
end entity pixpipe_top;

architecture rtl of pixpipe_top is

  subtype word_t is signed(31 downto 0);
  subtype smp_t  is signed(15 downto 0);
  type vec8_t     is array (0 to 7) of word_t;
  type coef_mem_t is array (0 to 767) of word_t;          -- bank*384 + block*64 + raster
  type mode_mem_t is array (0 to 11) of std_logic;        -- bank*6 + block
  type tmp_t      is array (0 to 63) of word_t;
  type smp_mem_t  is array (0 to 383) of smp_t;           -- block*64 + raster
  type pix_mem_t  is array (0 to 255) of std_logic_vector(15 downto 0);

  -- Q12 constants of block_idct()
  constant M13 : integer := 5792;    -- 1.41421 * 4096
  constant M2  : integer := 4433;    -- 1.08239 * 4096
  constant M4  : integer := 10703;   -- 2.61313 * 4096
  constant M5  : integer := 7568;    -- 1.84776 * 4096
  -- colour constants of mcu_output(), CVACC = 1024
  constant C_RCR : integer := 1435;  -- 1.402
  constant C_GCB : integer := 352;   -- 0.344
  constant C_GCR : integer := 731;   -- 0.714
  constant C_BCB : integer := 1814;  -- 1.772

  -- (int32)(a * k) >> 12 with 32-bit wrap-around of the product, as the C code
  function mulsh12(a : word_t; k : integer) return word_t is
    variable p : signed(63 downto 0);
  begin
    p := a * to_signed(k, 32);
    return shift_right(p(31 downto 0), 12);
  end function;

  -- 8-point 1-D inverse DCT of block_idct() (same operation order, int32 wrap)
  function idct8(x : vec8_t) return vec8_t is
    variable v0, v1, v2, v3, v4, v5, v6, v7, t10, t11, t12, t13 : word_t;
    variable y : vec8_t;
  begin
    v0 := x(0); v1 := x(2); v2 := x(4); v3 := x(6);
    t10 := v0 + v2;
    t12 := v0 - v2;
    t11 := mulsh12(v1 - v3, M13);
    v3  := v3 + v1;
    t11 := t11 - v3;
    v0  := t10 + v3;
    v3  := t10 - v3;
    v1  := t11 + t12;
    v2  := t12 - t11;
    v4 := x(7); v5 := x(1); v6 := x(5); v7 := x(3);
    t10 := v5 - v4;
    t11 := v5 + v4;
    t12 := v6 - v7;
    v7  := v7 + v6;
    v5  := mulsh12(t11 - v7, M13);
    v7  := v7 + t11;
    t13 := mulsh12(t10 + t12, M5);
    v4  := t13 - mulsh12(t10, M2);
    v6  := t13 - mulsh12(t12, M4) - v7;
    v5  := v5 - v6;
    v4  := v4 - v5;
    y(0) := v0 + v7; y(7) := v0 - v7;
    y(1) := v1 + v6; y(6) := v1 - v6;
    y(2) := v2 + v5; y(5) := v2 - v5;
    y(3) := v3 + v4; y(4) := v3 - v4;
    return y;
  end function;

  -- int16(trunc(dc / 256) + 128)
  function dc_sample(dc : word_t) return smp_t is
    variable a : signed(32 downto 0);
    variable q : signed(32 downto 0);
  begin
    a := resize(dc, 33);
    if a < 0 then
      q := -shift_right(-a, 8);
    else
      q := shift_right(a, 8);
    end if;
    q := q + 128;
    return q(15 downto 0);
  end function;

  -- C division by 1024 (truncation towards zero)
  function div1024(p : integer) return integer is
  begin
    if p < 0 then
      return -((-p) / 1024);
    else
      return p / 1024;
    end if;
  end function;

  function clip8(v : integer) return integer is
  begin
    if v < 0 then return 0; elsif v > 255 then return 255; else return v; end if;
  end function;

  function to565(r, g, b : integer) return std_logic_vector is
    variable ru, gu, bu : unsigned(7 downto 0);
  begin
    ru := to_unsigned(r, 8); gu := to_unsigned(g, 8); bu := to_unsigned(b, 8);
    return std_logic_vector(ru(7 downto 3) & gu(7 downto 2) & bu(7 downto 3));
  end function;

  type state_t is (S_IDLE, S_BLOCK, S_COLOR, S_DONE);
  signal state     : state_t := S_IDLE;
  signal coef      : coef_mem_t;
  signal mode      : mode_mem_t := (others => '0');
  signal load_bank : integer range 0 to 1 := 0;
  signal run_bank  : integer range 0 to 1 := 0;
  signal blk       : integer range 0 to 5 := 0;
  signal ph        : integer range 0 to 15 := 0;
  signal cidx      : integer range 0 to 63 := 0;
  signal tmp       : tmp_t;
  signal smp       : smp_mem_t;
  signal pix       : pix_mem_t;

begin

  FINISH  <= '1' when state = S_DONE else '0';
  PR_DATA <= pix(PR_ADDR);

  process (CLK)
    variable base : integer;
    variable x, y : vec8_t;
    variable s    : smp_t;
    variable w    : word_t;
    variable cb, cr, yy, rr, gg, bb, px, py, yb : integer;
  begin
    if rising_edge(CLK) then
      -- host writes into the load bank (any state)
      if CW_EN = '1' then
        coef(load_bank * 384 + CW_ADDR) <= CW_DATA;
      end if;
      if MD_EN = '1' then
        mode(load_bank * 6 + MD_ADDR) <= MD_DATA;
      end if;

      if RST = '1' then
        state <= S_IDLE; load_bank <= 0; run_bank <= 0; blk <= 0; ph <= 0; cidx <= 0;
      else
        case state is
          when S_IDLE =>
            if START = '1' then
              run_bank  <= load_bank;
              load_bank <= 1 - load_bank;
              blk <= 0; ph <= 0;
              state <= S_BLOCK;
            end if;

          when S_BLOCK =>
            base := run_bank * 384 + blk * 64;
            if ph < 8 then                                 -- column ph
              if mode(run_bank * 6 + blk) = '0' then
                for k in 0 to 7 loop
                  x(k) := coef(base + 8 * k + ph);
                end loop;
                y := idct8(x);
                for k in 0 to 7 loop
                  tmp(8 * k + ph) <= y(k);
                end loop;
              end if;
            else                                           -- row ph - 8
              if mode(run_bank * 6 + blk) = '0' then
                for k in 0 to 7 loop
                  x(k) := tmp(8 * (ph - 8) + k);
                end loop;
                x(0) := x(0) + 32768;                      -- level shift +128 (<< 8)
                y := idct8(x);
                for k in 0 to 7 loop
                  w := shift_right(y(k), 8);               -- descale, then int16 cast
                  smp(blk * 64 + 8 * (ph - 8) + k) <= w(15 downto 0);
                end loop;
              else
                s := dc_sample(coef(base));
                for k in 0 to 7 loop
                  smp(blk * 64 + 8 * (ph - 8) + k) <= s;
                end loop;
              end if;
            end if;
            if ph = 15 then
              ph <= 0;
              if blk = 5 then
                cidx <= 0;
                state <= S_COLOR;
              else
                blk <= blk + 1;
              end if;
            else
              ph <= ph + 1;
            end if;

          when S_COLOR =>                                  -- chroma sample cidx -> 2x2 pixels
            cb := to_integer(smp(256 + cidx)) - 128;
            cr := to_integer(smp(320 + cidx)) - 128;
            rr := div1024(C_RCR * cr);
            gg := div1024(C_GCB * cb + C_GCR * cr);
            bb := div1024(C_BCB * cb);
            for d in 0 to 3 loop
              px := 2 * (cidx mod 8) + (d mod 2);
              py := 2 * (cidx / 8) + (d / 2);
              yb := (py / 8) * 2 + (px / 8);
              yy := to_integer(smp(yb * 64 + (py mod 8) * 8 + (px mod 8)));
              pix(py * 16 + px) <= to565(clip8(yy + rr), clip8(yy - gg), clip8(yy + bb));
            end loop;
            if cidx = 63 then
              state <= S_DONE;
            else
              cidx <= cidx + 1;
            end if;

          when S_DONE =>
            if START = '0' then
              state <= S_IDLE;
            end if;
        end case;
      end if;
    end if;
  end process;

end architecture rtl;
