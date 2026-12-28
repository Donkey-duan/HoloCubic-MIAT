-- pp_color.vhd : G533 - colour-conversion pipeline (A54 in hardware).
-- GRAFCET: 5330 --START--> 5331 stream --v2.(a2=255)--> 5332 FINISH --/START--> 5330
-- Step 5331 runs a 3-stage pipeline, one pixel per clock:
--   S1 fetch Y, Cb-128, Cr-128 (4:2:0 addressing of the TJpgDec MCU buffer)
--   S2 colour matrix products, C division by 1024 (toward zero)
--   S3 add, clip to 0..255, pack RGB565, write PIX RAM
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.pp_pkg.all;

entity pp_color is
	port (
		CLK, RST : in  std_logic;
		START    : in  std_logic;
		YUV      : in  yuv_mcu_t;
		PIX      : out pix_mcu_t;
		FINISH   : out std_logic
	);
end entity pp_color;

architecture arch of pp_color is
	signal X5330, X5331, X5332 : std_logic;
	signal p          : integer range 0 to 256;              -- next pixel to issue
	signal v1, v2     : std_logic;
	signal a1, a2     : integer range 0 to 255;
	signal y1, cb1, cr1 : signed(15 downto 0);               -- stage 1 registers
	signal y2, rd2, gd2, bd2 : signed(31 downto 0);          -- stage 2 registers
	signal pix_r      : pix_mcu_t;
begin

	grafcet : process (CLK, RST)
	begin
		if RST = '1' then
			X5330 <= '1'; X5331 <= '0'; X5332 <= '0';
		elsif rising_edge(CLK) then
			if    X5330 = '1' and START = '1'            then X5330 <= '0'; X5331 <= '1';
			elsif X5331 = '1' and v2 = '1' and a2 = 255  then X5331 <= '0'; X5332 <= '1';
			elsif X5332 = '1' and START = '0'            then X5332 <= '0'; X5330 <= '1';
			end if;
		end if;
	end process grafcet;

	datapath : process (CLK)
		variable iy, ix, yi, ci : integer;
		variable r, g, b : unsigned(7 downto 0);
	begin
		if rising_edge(CLK) then
			if X5330 = '1' then
				p <= 0; v1 <= '0'; v2 <= '0';
			elsif X5331 = '1' then
				-- S1: fetch
				if p < 256 then
					iy := p / 16; ix := p mod 16;
					yi := (iy / 8) * 128 + (ix / 8) * 64 + (iy mod 8) * 8 + (ix mod 8);
					ci := 256 + (iy / 2) * 8 + (ix / 2);
					y1  <= YUV(yi);
					cb1 <= YUV(ci) - 128;
					cr1 <= YUV(ci + 64) - 128;
					a1  <= p;
					v1  <= '1';
					p   <= p + 1;
				else
					v1 <= '0';
				end if;
				-- S2: products and division
				rd2 <= resize(div_tz(resize(cr1, 32) * to_signed(1435, 16), 10), 32);
				gd2 <= resize(div_tz(resize(cb1, 32) * to_signed(352, 16) + resize(cr1, 32) * to_signed(731, 16), 10), 32);
				bd2 <= resize(div_tz(resize(cb1, 32) * to_signed(1814, 16), 10), 32);
				y2  <= resize(y1, 32);
				a2  <= a1;
				v2  <= v1;
				-- S3: add, clip, pack
				if v2 = '1' then
					r := clip8(y2 + rd2);
					g := clip8(y2 - gd2);
					b := clip8(y2 + bd2);
					pix_r(a2) <= std_logic_vector(r(7 downto 3)) & std_logic_vector(g(7 downto 2)) & std_logic_vector(b(7 downto 3));
				end if;
			end if;
		end if;
	end process datapath;

	PIX    <= pix_r;
	FINISH <= X5332;

end architecture arch;
