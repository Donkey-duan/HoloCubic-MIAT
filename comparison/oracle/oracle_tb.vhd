-- oracle_tb.vhd - neutral test bench for R9 / O10 (platform/accel/ACCEL_SPEC.md).
-- Drives any pixpipe_top that has the entity of the spec with golden/pp_photos.txt and writes
--   mcus=<n> exact=<MCUs with all 256 pixels equal> bad_px=<pixels different> maxclk=<clocks START->FINISH> timeouts=<n>
-- to the result file. Written from the spec only.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;

entity oracle_tb is
  generic (VEC : string := "pp_photos.txt"; RES : string := "o10_result.txt"; MAXMCU : integer := 100000);
end entity oracle_tb;

architecture sim of oracle_tb is
  signal CLK      : std_logic := '0';
  signal RST      : std_logic := '1';
  signal CW_EN    : std_logic := '0';
  signal CW_ADDR  : integer range 0 to 383 := 0;
  signal CW_DATA  : signed(31 downto 0) := (others => '0');
  signal MD_EN    : std_logic := '0';
  signal MD_ADDR  : integer range 0 to 5 := 0;
  signal MD_DATA  : std_logic := '0';
  signal START    : std_logic := '0';
  signal FINISH   : std_logic;
  signal PR_ADDR  : integer range 0 to 255 := 0;
  signal PR_DATA  : std_logic_vector(15 downto 0);
  signal done     : boolean := false;
begin
  CLK <= not CLK after 5 ns when not done else '0';     -- 100 MHz

  dut : entity work.pixpipe_top
    port map (CLK => CLK, RST => RST, CW_EN => CW_EN, CW_ADDR => CW_ADDR, CW_DATA => CW_DATA,
              MD_EN => MD_EN, MD_ADDR => MD_ADDR, MD_DATA => MD_DATA, START => START, FINISH => FINISH,
              PR_ADDR => PR_ADDR, PR_DATA => PR_DATA);

  run : process
    file fv : text;
    file fr : text;
    variable lv, lr : line;
    variable st     : file_open_status;
    variable v, n, exact, bad, mx, tmo, ncl, bad_here : integer := 0;
    type px_t is array (0 to 255) of integer;
    variable expect : px_t;
    variable got    : boolean;

    -- next integer of the vector file, across lines; ok = false at the end of the file
    procedure next_int(variable x : out integer; variable ok : out boolean) is
      variable r : boolean;
    begin
      loop
        if lv /= null and lv'length > 0 then
          read(lv, x, r);
          if r then ok := true; return; end if;
        end if;
        if endfile(fv) then ok := false; return; end if;
        readline(fv, lv);
      end loop;
    end procedure;
  begin
    file_open(st, fv, VEC, read_mode);
    file_open(fr, RES, write_mode);
    wait until rising_edge(CLK); wait until rising_edge(CLK);
    RST <= '0';
    wait until rising_edge(CLK);
    mcu : while n < MAXMCU loop
      next_int(v, got); exit mcu when not got;                    -- mcu x
      next_int(v, got); exit mcu when not got;                    -- mcu y
      for b in 0 to 5 loop
        next_int(v, got); exit mcu when not got;
        MD_ADDR <= b; MD_DATA <= '1' when v = 1 else '0'; MD_EN <= '1';
        wait until rising_edge(CLK);
        MD_EN <= '0';
        for i in 0 to 63 loop
          next_int(v, got); exit mcu when not got;
          CW_ADDR <= b * 64 + i; CW_DATA <= to_signed(v, 32); CW_EN <= '1';
          wait until rising_edge(CLK);
        end loop;
        CW_EN <= '0';
      end loop;
      for i in 0 to 255 loop
        next_int(v, got); exit mcu when not got;
        expect(i) := v;
      end loop;
      START <= '1';
      ncl := 0;
      while FINISH /= '1' and ncl < 100000 loop
        wait until rising_edge(CLK);
        ncl := ncl + 1;
      end loop;
      if FINISH /= '1' then tmo := tmo + 1; START <= '0'; exit mcu; end if;
      if ncl > mx then mx := ncl; end if;
      bad_here := 0;
      for i in 0 to 255 loop
        PR_ADDR <= i;
        wait until falling_edge(CLK);                   -- combinational read: settle half a clock
        if is_x(PR_DATA) or to_integer(unsigned(PR_DATA)) /= expect(i) then bad_here := bad_here + 1; end if;
        wait until rising_edge(CLK);
      end loop;
      if bad_here = 0 then exact := exact + 1; end if;
      bad := bad + bad_here;
      START <= '0';
      ncl := 0;
      while FINISH /= '0' and ncl < 100000 loop
        wait until rising_edge(CLK);
        ncl := ncl + 1;
      end loop;
      if FINISH /= '0' then tmo := tmo + 1; exit mcu; end if;
      n := n + 1;
    end loop;
    write(lr, string'("mcus=") & integer'image(n) & " exact=" & integer'image(exact) & " bad_px=" &
              integer'image(bad) & " maxclk=" & integer'image(mx) & " timeouts=" & integer'image(tmo));
    writeline(fr, lr);
    file_close(fr);
    done <= true;
    wait;
  end process;
end architecture sim;
