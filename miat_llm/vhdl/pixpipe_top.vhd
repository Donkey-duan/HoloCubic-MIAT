-- pixpipe_top.vhd : G53 - pixel-reconstruction accelerator (A53 + A54 in hardware).
-- GRAFCET (hardware START/FINISH form, START driven by step 53 of the accelerated G5):
--   530 --START--> 531 [G531: IDCT/DC of block b] --X5313--> 532 store block b, b := b+1
--   532 --b/=5--> 531          532 --b=5--> 533 [G533: colour pipeline]
--   533 --X5332--> 534 FINISH --/START--> 530
-- CPU side: coefficient RAM and mode register written over a simple bus (CW_*, MD_*),
-- PIX RAM read through PR_ADDR / PR_DATA. Swap of the RGB565 bytes stays in software.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.pp_pkg.all;

entity pixpipe_top is
	port (
		CLK, RST : in  std_logic;
		-- bus: coefficient RAM (word = block*64 + raster index)
		CW_EN    : in  std_logic;
		CW_ADDR  : in  integer range 0 to 383;
		CW_DATA  : in  s32;
		MD_EN    : in  std_logic;
		MD_ADDR  : in  integer range 0 to 5;
		MD_DATA  : in  std_logic;
		-- control
		START    : in  std_logic;
		FINISH   : out std_logic;
		-- PIX RAM read port
		PR_ADDR  : in  integer range 0 to 255;
		PR_DATA  : out std_logic_vector(15 downto 0)
	);
end entity pixpipe_top;

architecture arch of pixpipe_top is
	signal X530, X531, X532, X533, X534 : std_logic;
	signal b        : integer range 0 to 5;
	signal coef_ram : coef_mcu_t;
	signal mode_reg : mode_t;
	signal yuv_buf  : yuv_mcu_t;
	signal eng_out  : yuv_blk_t;
	signal pix      : pix_mcu_t;
	signal idct_finish, color_finish : std_logic;
	signal blk_sel  : coef_blk_t;                -- block multiplexer (coefficient RAM -> engine)
	signal mode_sel : std_logic;
begin

	-- controller G53
	grafcet : process (CLK, RST)
	begin
		if RST = '1' then
			X530 <= '1'; X531 <= '0'; X532 <= '0'; X533 <= '0'; X534 <= '0';
		elsif rising_edge(CLK) then
			if    X530 = '1' and START = '1'        then X530 <= '0'; X531 <= '1';
			elsif X531 = '1' and idct_finish = '1'  then X531 <= '0'; X532 <= '1';
			elsif X532 = '1' and b /= 5             then X532 <= '0'; X531 <= '1';   -- Divergence OR
			elsif X532 = '1' and b = 5              then X532 <= '0'; X533 <= '1';
			elsif X533 = '1' and color_finish = '1' then X533 <= '0'; X534 <= '1';
			elsif X534 = '1' and START = '0'        then X534 <= '0'; X530 <= '1';
			end if;
		end if;
	end process grafcet;

	-- datapath of G53 (plus the bus write port, active only while idle in 530)
	datapath : process (CLK)
	begin
		if rising_edge(CLK) then
			if X530 = '1' then
				b <= 0;
				if CW_EN = '1' then coef_ram(CW_ADDR / 64)(CW_ADDR mod 64) <= CW_DATA; end if;
				if MD_EN = '1' then mode_reg(MD_ADDR) <= MD_DATA; end if;
			elsif X532 = '1' then
				for k in 0 to 63 loop
					yuv_buf(b * 64 + k) <= eng_out(k);
				end loop;
				if b < 5 then b <= b + 1; end if;
			end if;
		end if;
	end process datapath;

	blk_sel  <= coef_ram(b);
	mode_sel <= mode_reg(b);

	-- sub-controllers: START of a child = active parent step
	u_idct : entity work.pp_idct
		port map (CLK => CLK, RST => RST, START => X531, DCMODE => mode_sel,
		          BLK_IN => blk_sel, BLK_OUT => eng_out, FINISH => idct_finish);

	u_color : entity work.pp_color
		port map (CLK => CLK, RST => RST, START => X533, YUV => yuv_buf,
		          PIX => pix, FINISH => color_finish);

	FINISH  <= X534;
	PR_DATA <= pix(PR_ADDR);

end architecture arch;
