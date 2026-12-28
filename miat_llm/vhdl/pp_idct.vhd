-- pp_idct.vhd : G531 - block reconstruction engine (A53 in hardware).
-- GRAFCET (hardware START/FINISH form, START = X531 of the parent):
--   5310 --START.IDCT--> 5311 column pass (8 clk) --ci=7--> 5312 row pass (8 clk)
--        --ri=7--> 5313 FINISH --/START--> 5310
--   5310 --START.DC----> 5314 DC fill --=1--> 5313
-- Synthesis: grafcet PROCESS (one-hot state flip-flops) + datapath PROCESS.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.pp_pkg.all;

entity pp_idct is
	port (
		CLK, RST : in  std_logic;
		START    : in  std_logic;
		DCMODE   : in  std_logic;
		BLK_IN   : in  coef_blk_t;
		BLK_OUT  : out yuv_blk_t;
		FINISH   : out std_logic
	);
end entity pp_idct;

architecture arch of pp_idct is
	signal X5310, X5311, X5312, X5313, X5314 : std_logic;
	signal ci, ri : integer range 0 to 7;
	signal tmp    : coef_blk_t;
	signal yout   : yuv_blk_t;
begin

	grafcet : process (CLK, RST)
	begin
		if RST = '1' then
			X5310 <= '1'; X5311 <= '0'; X5312 <= '0'; X5313 <= '0'; X5314 <= '0';
		elsif rising_edge(CLK) then
			if    X5310 = '1' and START = '1' and DCMODE = '0' then X5310 <= '0'; X5311 <= '1';
			elsif X5310 = '1' and START = '1' and DCMODE = '1' then X5310 <= '0'; X5314 <= '1';
			elsif X5311 = '1' and ci = 7                       then X5311 <= '0'; X5312 <= '1';
			elsif X5312 = '1' and ri = 7                       then X5312 <= '0'; X5313 <= '1';
			elsif X5314 = '1'                                  then X5314 <= '0'; X5313 <= '1';
			elsif X5313 = '1' and START = '0'                  then X5313 <= '0'; X5310 <= '1';
			end if;
		end if;
	end process grafcet;

	datapath : process (CLK)
		variable col, row, r : s32_vec8;
		variable d : s32;
	begin
		if rising_edge(CLK) then
			if X5310 = '1' then                                 -- load block, clear counters
				tmp <= BLK_IN;
				ci  <= 0;
				ri  <= 0;
			elsif X5311 = '1' then                              -- 1-D IDCT of column ci
				for k in 0 to 7 loop
					col(k) := tmp(8 * k + ci);
				end loop;
				r := idct8(col);
				for k in 0 to 7 loop
					tmp(8 * k + ci) <= r(k);
				end loop;
				if ci < 7 then ci <= ci + 1; end if;
			elsif X5312 = '1' then                              -- 1-D IDCT of row ri, descale
				for k in 0 to 7 loop
					row(k) := tmp(8 * ri + k);
				end loop;
				row(0) := row(0) + to_signed(128 * 256, 32);       -- level shift (+128 << 8)
				r := idct8(row);
				for k in 0 to 7 loop
					yout(8 * ri + k) <= r(k)(23 downto 8);           -- (int16_t)(v >> 8)
				end loop;
				if ri < 7 then ri <= ri + 1; end if;
			elsif X5314 = '1' then                              -- DC-only block
				d := div_tz(tmp(0), 8) + 128;                      -- (coef[0] / 256) + 128
				for k in 0 to 63 loop
					yout(k) <= d(15 downto 0);
				end loop;
			end if;
		end if;
	end process datapath;

	BLK_OUT <= yout;
	FINISH  <= X5313;

end architecture arch;
