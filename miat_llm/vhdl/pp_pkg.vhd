-- pp_pkg.vhd : types and arithmetic of the pixel-reconstruction accelerator.
-- The arithmetic reproduces TJpgDec R0.03 bit for bit (JD_FASTDECODE = 1):
--   * 32-bit two's-complement wrap of every add/sub/multiply (C int32_t),
--   * "x * M >> 12" = low 32 bits of the product, arithmetic shift right 12,
--   * C integer division truncates toward zero (DC fill, colour matrix),
--   * (int16_t) casts keep the low 16 bits.
-- Datapath functions of this package were drafted with an AI assistant from the
-- C source and then checked against the golden vectors (tb_pixpipe).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package pp_pkg is
	subtype s32 is signed(31 downto 0);
	subtype s16 is signed(15 downto 0);
	type s32_vec8   is array (0 to 7)   of s32;
	type coef_blk_t is array (0 to 63)  of s32;               -- one 8x8 block, raster order
	type yuv_blk_t  is array (0 to 63)  of s16;
	type coef_mcu_t is array (0 to 5)   of coef_blk_t;        -- Y0 Y1 Y2 Y3 Cb Cr (H2V2)
	type yuv_mcu_t  is array (0 to 383) of s16;               -- = TJpgDec mcubuf
	type pix_mcu_t  is array (0 to 255) of std_logic_vector(15 downto 0);
	type mode_t     is array (0 to 5)   of std_logic;         -- '1' = DC fill, '0' = IDCT

	constant M13 : integer := 5792;     -- (int32_t)(1.41421*4096)
	constant M2  : integer := 4433;     -- (int32_t)(1.08239*4096)
	constant M4  : integer := 10703;    -- (int32_t)(2.61313*4096)
	constant M5  : integer := 7568;     -- (int32_t)(1.84776*4096)

	function mulsh12 (a : s32; m : integer) return s32;
	function idct8   (x : s32_vec8) return s32_vec8;
	function div_tz  (x : signed; sh : natural) return signed;   -- x / 2**sh, toward zero
	function clip8   (x : signed) return unsigned;
end package pp_pkg;

package body pp_pkg is

	function mulsh12 (a : s32; m : integer) return s32 is
		variable p : signed(63 downto 0);
	begin
		p := a * to_signed(m, 32);
		return shift_right(p(31 downto 0), 12);
	end function;

	-- 8-point AAN (Arai-Agui-Nakajima) IDCT, same operation order as block_idct()
	function idct8 (x : s32_vec8) return s32_vec8 is
		variable v0, v1, v2, v3, v4, v5, v6, v7 : s32;
		variable t10, t11, t12, t13 : s32;
		variable y : s32_vec8;
	begin
		v0 := x(0); v1 := x(2); v2 := x(4); v3 := x(6);          -- even part
		t10 := v0 + v2;
		t12 := v0 - v2;
		t11 := mulsh12(v1 - v3, M13);
		v3  := v3 + v1;
		t11 := t11 - v3;
		v0  := t10 + v3;
		v3  := t10 - v3;
		v1  := t11 + t12;
		v2  := t12 - t11;
		v4 := x(7); v5 := x(1); v6 := x(5); v7 := x(3);          -- odd part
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

	function div_tz (x : signed; sh : natural) return signed is
		variable r : signed(x'length - 1 downto 0) := x;
	begin
		if r(r'left) = '1' then
			return shift_right(r + to_signed(2 ** sh - 1, r'length), sh);
		else
			return shift_right(r, sh);
		end if;
	end function;

	function clip8 (x : signed) return unsigned is
	begin
		if x < 0 then
			return to_unsigned(0, 8);
		elsif x > 255 then
			return to_unsigned(255, 8);
		else
			return unsigned(x(7 downto 0));
		end if;
	end function;

end package body pp_pkg;
