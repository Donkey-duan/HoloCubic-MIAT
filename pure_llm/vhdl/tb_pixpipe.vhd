-- tb_pixpipe.vhd - test bench of pixpipe_top (VHDL-2008, GHDL)
--
-- Reads test vectors in the format of platform/accel/ACCEL_SPEC.md (golden/pp_photos.txt or
-- vectors dumped by tests/golden_check.c --dump) and follows the protocol of the spec at 100 MHz:
--   load (MD_EN / CW_EN one word per clock) -> START -> wait FINISH (count clocks)
--   -> read 256 pixels, one per clock, compare -> START low -> wait FINISH low.
-- Generics:
--   VEC_FILE  vector file
--   OVERLAP   true: the coefficients of MCU n+1 are written while MCU n is being processed
--             (ping-pong banks, CPU entropy decoding in parallel with the accelerator)
--   MAX_MCUS  0 = all
--   RESET_MID true: an extra reset pulse in the middle of the run (must not disturb results)
-- Prints a summary line "TB RESULT: ..." and stops with failure severity on mismatches.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;

entity tb_pixpipe is
  generic (
    VEC_FILE  : string  := "../golden/pp_photos.txt";
    OVERLAP   : boolean := false;
    MAX_MCUS  : integer := 0;
    RESET_MID : boolean := false
  );
end entity tb_pixpipe;

architecture sim of tb_pixpipe is
  constant TCLK : time := 10 ns;                       -- 100 MHz

  signal CLK     : std_logic := '0';
  signal RST     : std_logic := '1';
  signal CW_EN   : std_logic := '0';
  signal CW_ADDR : integer range 0 to 383 := 0;
  signal CW_DATA : signed(31 downto 0) := (others => '0');
  signal MD_EN   : std_logic := '0';
  signal MD_ADDR : integer range 0 to 5 := 0;
  signal MD_DATA : std_logic := '0';
  signal START   : std_logic := '0';
  signal FINISH  : std_logic;
  signal PR_ADDR : integer range 0 to 255 := 0;
  signal PR_DATA : std_logic_vector(15 downto 0);
  signal done    : boolean := false;

  -- latency monitor results
  signal lat_min : integer := integer'high;
  signal lat_max : integer := 0;
  signal lat_sum : integer := 0;
  signal lat_n   : integer := 0;

  type int_arr_t is array (natural range <>) of integer;
  type mcu_t is record
    valid : boolean;
    mx, my : integer;
    mode  : int_arr_t(0 to 5);
    coef  : int_arr_t(0 to 383);
    pix   : int_arr_t(0 to 255);
  end record;

  file vf : text;

begin
  CLK <= not CLK after TCLK / 2 when not done else '0';

  dut : entity work.pixpipe_top
    port map (CLK => CLK, RST => RST, CW_EN => CW_EN, CW_ADDR => CW_ADDR, CW_DATA => CW_DATA,
              MD_EN => MD_EN, MD_ADDR => MD_ADDR, MD_DATA => MD_DATA, START => START,
              FINISH => FINISH, PR_ADDR => PR_ADDR, PR_DATA => PR_DATA);

  -- clocks with START = 1 before FINISH rises
  monitor : process (CLK)
    variable cnt : integer := 0;
    variable running : boolean := false;
  begin
    if rising_edge(CLK) then
      if FINISH = '1' then
        if running then
          if cnt < lat_min then lat_min <= cnt; end if;
          if cnt > lat_max then lat_max <= cnt; end if;
          lat_sum <= lat_sum + cnt;
          lat_n <= lat_n + 1;
        end if;
        running := false; cnt := 0;
      elsif START = '1' then
        running := true; cnt := cnt + 1;
      end if;
    end if;
  end process;

  stim : process
    variable cur, nxt : mcu_t;
    variable n_mcu, n_err, n_bad_px, clocks : integer := 0;
    variable l : line;

    procedure read_mcu(m : inout mcu_t) is
      variable ln : line;
      variable v : integer;
      variable ok : boolean;
    begin
      m.valid := false;
      loop                                              -- skip empty lines
        if endfile(vf) then return; end if;
        readline(vf, ln);
        exit when ln'length > 0;
      end loop;
      read(ln, m.mx, ok); read(ln, m.my, ok);
      for b in 0 to 5 loop
        readline(vf, ln);
        read(ln, v); m.mode(b) := v;
        for i in 0 to 63 loop
          read(ln, v); m.coef(b * 64 + i) := v;
        end loop;
      end loop;
      readline(vf, ln);
      for i in 0 to 255 loop
        read(ln, v); m.pix(i) := v;
      end loop;
      m.valid := true;
    end procedure;

    procedure tick is
    begin
      wait until rising_edge(CLK);
      clocks := clocks + 1;
    end procedure;

    procedure load(m : in mcu_t) is                     -- 6 mode words + 384 coefficients
    begin
      for b in 0 to 5 loop
        MD_EN <= '1'; MD_ADDR <= b;
        if m.mode(b) = 1 then MD_DATA <= '1'; else MD_DATA <= '0'; end if;
        tick;
      end loop;
      MD_EN <= '0';
      for i in 0 to 383 loop
        CW_EN <= '1'; CW_ADDR <= i; CW_DATA <= to_signed(m.coef(i), 32);
        tick;
      end loop;
      CW_EN <= '0';
    end procedure;

    procedure check(m : in mcu_t) is                    -- read and compare 256 pixels
      variable bad : integer := 0;
    begin
      for i in 0 to 255 loop
        PR_ADDR <= i;
        tick;
        if to_integer(unsigned(PR_DATA)) /= m.pix(i) then
          bad := bad + 1;
          if n_err < 10 and bad <= 3 then
            report "MCU " & integer'image(n_mcu) & " (" & integer'image(m.mx) & "," &
                   integer'image(m.my) & ") pixel " & integer'image(i) & ": got " &
                   integer'image(to_integer(unsigned(PR_DATA))) & " expected " &
                   integer'image(m.pix(i)) severity warning;
          end if;
        end if;
      end loop;
      if bad > 0 then n_err := n_err + 1; n_bad_px := n_bad_px + bad; end if;
    end procedure;

    procedure run_wait is
    begin
      while FINISH /= '1' loop tick; end loop;
    end procedure;

    procedure release_mcu is
    begin
      START <= '0';
      tick;
      while FINISH /= '0' loop tick; end loop;
    end procedure;

  begin
    file_open(vf, VEC_FILE, read_mode);
    RST <= '1';
    tick; tick;
    RST <= '0';
    tick;

    read_mcu(cur);
    if OVERLAP then
      load(cur);
      while cur.valid loop
        START <= '1';
        tick;                                           -- engine has taken bank A
        if MAX_MCUS = 0 or n_mcu + 1 < MAX_MCUS then
          read_mcu(nxt);
        else
          nxt.valid := false;
        end if;
        if nxt.valid then load(nxt); end if;            -- written into bank B while A runs
        run_wait;
        check(cur);
        release_mcu;
        n_mcu := n_mcu + 1;
        cur := nxt;
      end loop;
    else
      while cur.valid loop
        load(cur);
        START <= '1';
        tick;
        run_wait;
        check(cur);
        release_mcu;
        n_mcu := n_mcu + 1;
        if RESET_MID and n_mcu = 7 then                 -- reset between MCUs
          RST <= '1'; tick; RST <= '0'; tick;
        end if;
        exit when MAX_MCUS > 0 and n_mcu >= MAX_MCUS;
        read_mcu(cur);
      end loop;
    end if;
    file_close(vf);
    tick; tick;
    assert n_mcu > 0 report "no test vector in " & VEC_FILE severity failure;

    write(l, string'("TB RESULT: file=") & VEC_FILE & string'(" overlap=") & boolean'image(OVERLAP) &
             string'(" mcus=") & integer'image(n_mcu) &
             string'(" mismatching_mcus=") & integer'image(n_err) &
             string'(" mismatching_pixels=") & integer'image(n_bad_px) &
             string'(" latency_min=") & integer'image(lat_min) &
             string'(" latency_max=") & integer'image(lat_max) &
             string'(" latency_avg_x100=") & integer'image((lat_sum * 100) / lat_n) &
             string'(" clocks_total=") & integer'image(clocks) &
             string'(" clocks_per_mcu_x10=") & integer'image((clocks * 10) / n_mcu));
    writeline(output, l);
    done <= true;
    assert n_err = 0 report "PIXPIPE MISMATCH" severity failure;
    assert lat_min = lat_max report "latency not constant" severity failure;
    wait;
  end process;
end architecture sim;
