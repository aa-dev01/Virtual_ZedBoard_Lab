library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;
entity native_tb is end;
architecture reference of native_tb is
  signal clk : std_logic := '0'; signal reset_n : std_logic := '1';
  signal stimulus, pull_low : std_logic := '0';
  signal addr, comb, captured, sync_count : std_logic_vector(7 downto 0);
  signal rom_data : std_logic_vector(7 downto 0);
  signal external_ff : std_logic := '0';
  signal cross_capture, stim_capture, sda_o, sda_oe, sda_read : std_logic;
  signal sda, contribution : std_logic; signal external_drive : std_logic := 'Z';
  signal sample_request : std_logic := '0';
  type times_t is array(natural range <>) of time;
  constant observation_times : times_t := (1 ps, 2 ps, 3 ps, 4 ps, 5 ps, 6 ps, 7 ps, 8 ps, 9 ps, 10 ps, 11 ps, 12 ps, 13 ps, 14 ps, 15 ps, 16 ps, 17 ps, 18 ps, 19 ps, 20 ps, 21 ps, 22 ps, 23 ps, 24 ps, 25 ps, 26 ps, 27 ps, 28 ps, 29 ps, 30 ps, 31 ps, 32 ps, 33 ps, 34 ps, 35 ps, 36 ps, 37 ps, 38 ps, 39 ps, 40 ps, 41 ps, 42 ps, 43 ps, 44 ps, 45 ps, 46 ps, 47 ps, 48 ps, 49 ps, 50 ps, 51 ps, 52 ps, 53 ps, 54 ps, 55 ps, 56 ps, 57 ps, 58 ps, 59 ps, 60 ps, 61 ps, 62 ps, 63 ps, 64 ps, 65 ps, 66 ps, 67 ps, 68 ps, 69 ps, 70 ps, 71 ps, 72 ps, 73 ps, 74 ps, 75 ps, 76 ps, 77 ps, 78 ps, 79 ps, 80 ps, 81 ps, 82 ps, 83 ps, 84 ps, 85 ps, 86 ps, 87 ps, 88 ps, 89 ps, 90 ps, 91 ps, 92 ps, 93 ps, 94 ps, 95 ps, 96 ps, 97 ps, 98 ps, 99 ps, 100 ps);
  file result_file : text open write_mode is "/home/abdullah/projects/Virtual_ZedBoard_Lab/build/vhdl-release/vhdl_qualification/initialization--bad_initializer/attempts/6ad055d8d48e4250b2dd07be5362e847/reference.csv";
begin
  dut : entity work.explicit_initialization  port map (clk, reset_n, rom_data, external_ff, stimulus, sda, pull_low, addr, comb, captured, cross_capture, stim_capture, sda_o, sda_oe, sda_read, sync_count);
  clock_source : process begin wait for 5 ps; clk <= not clk; end process;
  external_rom : process(addr) begin
    if is_x(addr) then rom_data <= (others => 'X');
    else rom_data <= std_logic_vector(to_unsigned((to_integer(unsigned(addr))*13+7) mod 256, 8)); end if;
  end process;
  external_flop : process(clk, reset_n) begin
    if reset_n = '0' then external_ff <= '0';
    elsif rising_edge(clk) then external_ff <= addr(0); end if;
  end process;
  contribution <= sda_o when sda_oe='1' else 'Z' when sda_oe='0' else 'X';
  sda <= 'H'; sda <= contribution; sda <= external_drive;
  driver : process begin
    wait for 0 ns; reset_n <= '0'; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; reset_n <= '1'; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; stimulus <= '1'; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; stimulus <= '0'; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; reset_n <= '0'; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; reset_n <= '1'; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; sample_request <= not sample_request; wait for 1 ps; std.env.stop; wait;
  end process;
  monitor : postponed process(clk, reset_n, rom_data, external_ff, stimulus, pull_low, sda, addr, comb, captured, cross_capture, stim_capture, sync_count, sda_o, sda_oe, sda_read, contribution, sample_request)
    variable row : line; variable selected : boolean;
    variable header_written : boolean := false;
  begin
    selected := false;
    for i in observation_times'range loop if now = observation_times(i) then selected := true; end if; end loop;
    if selected then
      if not header_written then
        write(row, string'("time_ps,addr,rom_data,comb,captured,external_ff,cross_capture,stim_capture,reset_n,sync_count,sda,sda_read,sda_o,sda_oe,drive")); writeline(result_file, row); header_written := true;
      end if;
      write(row, integer(now / 1 ps));
    write(row, string'(",")); write(row, to_string(addr));
    write(row, string'(",")); write(row, to_string(rom_data));
    write(row, string'(",")); write(row, to_string(comb));
    write(row, string'(",")); write(row, to_string(captured));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => external_ff)));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => cross_capture)));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => stim_capture)));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => reset_n)));
    write(row, string'(",")); write(row, to_string(sync_count));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => sda)));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => sda_read)));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => sda_o)));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => sda_oe)));
    write(row, string'(",")); write(row, to_string(std_logic_vector'(0 => contribution)));
      writeline(result_file, row);
    end if;
  end process;
end architecture;
