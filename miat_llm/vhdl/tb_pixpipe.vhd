-- tb_pixpipe.vhd : self-checking testbench of the pixel-reconstruction accelerator.
-- Replays MCUs captured from the software decoder (tools/gen_pp_vectors), drives the
-- CPU bus and the START/FINISH handshake exactly as the accelerated G5 does, and
-- compares all 256 RGB565 words of every MCU. Clock = 100 MHz (10 ns).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;
use work.pp_pkg.all;

entity tb_pixpipe is
	generic (
		VEC_FILE : string  := "../golden/pp_wave.txt";
		RES_FILE : string  := "tb_result.txt";
		MAX_MCU  : integer := 1000000
	);
end entity tb_pixpipe;

architecture sim of tb_pixpipe is
	signal CLK      : std_logic := '0';
	signal RST      : std_logic := '1';
	signal CW_EN, MD_EN, MD_DATA, START, FINISH : std_logic := '0';
	signal CW_ADDR  : integer range 0 to 383 := 0;
	signal CW_DATA  : s32 := (others => '0');
	signal MD_ADDR  : integer range 0 to 5 := 0;
	signal PR_ADDR  : integer range 0 to 255 := 0;
	signal PR_DATA  : std_logic_vector(15 downto 0);
	signal cyc      : natural := 0;
	signal done     : boolean := false;
begin

	CLK <= not CLK after 5 ns when not done;

	counter : process (CLK)
	begin
		if rising_edge(CLK) then cyc <= cyc + 1; end if;
	end process counter;

	dut : entity work.pixpipe_top
		port map (CLK => CLK, RST => RST, CW_EN => CW_EN, CW_ADDR => CW_ADDR, CW_DATA => CW_DATA,
		          MD_EN => MD_EN, MD_ADDR => MD_ADDR, MD_DATA => MD_DATA, START => START,
		          FINISH => FINISH, PR_ADDR => PR_ADDR, PR_DATA => PR_DATA);

	stim : process
		file vf     : text open read_mode is VEC_FILE;
		file rf     : text open write_mode is RES_FILE;
		variable L, O : line;
		variable mx, my, md, cv, ev, got : integer;
		variable exp_px : pix_mcu_t;
		variable nm, nidct, ndc, nbad, nbad_mcu, c0, lat : integer := 0;
		variable lat_tot, lat_min, lat_max : integer := 0;
		variable nidct_mcu : integer;
		variable lat_by_idct : integer_vector(0 to 6) := (others => 0);
		variable cnt_by_idct : integer_vector(0 to 6) := (others => 0);
		variable bad : boolean;
	begin
		lat_min := integer'high;
		RST <= '1';
		wait for 22 ns;
		RST <= '0';
		wait until rising_edge(CLK);
		while not endfile(vf) and nm < MAX_MCU loop
			-- 1. load the MCU over the bus (one word per clock)
			readline(vf, L); read(L, mx); read(L, my);
			nidct_mcu := 0;
			for blk in 0 to 5 loop
				readline(vf, L); read(L, md);
				MD_EN <= '1'; MD_ADDR <= blk;
				if md = 1 then MD_DATA <= '1'; ndc := ndc + 1;
				else MD_DATA <= '0'; nidct := nidct + 1; nidct_mcu := nidct_mcu + 1; end if;
				wait until rising_edge(CLK);
				MD_EN <= '0';
				for i in 0 to 63 loop
					read(L, cv);
					CW_EN <= '1'; CW_ADDR <= blk * 64 + i; CW_DATA <= to_signed(cv, 32);
					wait until rising_edge(CLK);
				end loop;
				CW_EN <= '0';
			end loop;
			readline(vf, L);
			for i in 0 to 255 loop
				read(L, ev);
				exp_px(i) := std_logic_vector(to_unsigned(ev, 16));
			end loop;
			-- 2. START ... FINISH (latency measured in clock edges)
			START <= '1';
			c0 := cyc;
			wait until FINISH = '1';
			lat := cyc - c0;
			lat_tot := lat_tot + lat;
			if lat < lat_min then lat_min := lat; end if;
			if lat > lat_max then lat_max := lat; end if;
			lat_by_idct(nidct_mcu) := lat_by_idct(nidct_mcu) + lat;
			cnt_by_idct(nidct_mcu) := cnt_by_idct(nidct_mcu) + 1;
			-- 3. read PIX RAM and compare
			bad := false;
			for i in 0 to 255 loop
				PR_ADDR <= i;
				wait until rising_edge(CLK);
				if PR_DATA /= exp_px(i) then
					if nbad < 8 then
						report "mismatch mcu " & integer'image(nm) & " (" & integer'image(mx) & "," & integer'image(my) &
						       ") px " & integer'image(i) & " exp " & integer'image(to_integer(unsigned(exp_px(i)))) &
						       " got " & integer'image(to_integer(unsigned(PR_DATA))) severity warning;
					end if;
					nbad := nbad + 1;
					bad := true;
				end if;
			end loop;
			if bad then nbad_mcu := nbad_mcu + 1; end if;
			-- 4. release START, wait for the accelerator to return to 530
			START <= '0';
			wait until FINISH = '0';
			wait until rising_edge(CLK);
			nm := nm + 1;
		end loop;

		write(O, string'("vectors=") & VEC_FILE); writeline(rf, O);
		write(O, string'("mcus=") & integer'image(nm) & " idct_blocks=" & integer'image(nidct) &
		         " dc_blocks=" & integer'image(ndc)); writeline(rf, O);
		write(O, string'("pixel_mismatches=") & integer'image(nbad) & " bad_mcus=" & integer'image(nbad_mcu)); writeline(rf, O);
		if nm > 0 then
			write(O, string'("latency_clk total=") & integer'image(lat_tot) & " min=" & integer'image(lat_min) &
			         " max=" & integer'image(lat_max) & " mean_x100=" & integer'image(lat_tot * 100 / nm)); writeline(rf, O);
		end if;
		for k in 0 to 6 loop
			if cnt_by_idct(k) > 0 then
				write(O, string'("idct_blocks_in_mcu=") & integer'image(k) & " mcus=" & integer'image(cnt_by_idct(k)) &
				         " latency_clk=" & integer'image(lat_by_idct(k) / cnt_by_idct(k))); writeline(rf, O);
			end if;
		end loop;
		report "tb_pixpipe: mcus=" & integer'image(nm) & " mismatches=" & integer'image(nbad) &
		       " latency total=" & integer'image(lat_tot) severity note;
		done <= true;
		wait;
	end process stim;

end architecture sim;
