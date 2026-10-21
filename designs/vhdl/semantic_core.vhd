-- Fresh qualified fixture; not a reconstruction of the external audit experiments.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity semantic_core is
  generic (STEP : positive := 1; COMB_MASK : natural := 165;
           STUCK_LOW : boolean := false; ASYNC_RESET : boolean := true);
  port (clk, reset_n : in std_logic;
        rom_data : in std_logic_vector(7 downto 0);
        external_ff, stimulus, sda_i, pull_low : in std_logic;
        addr, comb, captured : out std_logic_vector(7 downto 0);
        cross_capture, stim_capture, sda_o, sda_oe, sda_read : out std_logic;
        sync_count : out std_logic_vector(7 downto 0));
end entity;

architecture rtl of semantic_core is
  signal count : unsigned(7 downto 0);
  signal sync_q : unsigned(7 downto 0) := (others => '0');
begin
  process(clk, reset_n)
  begin
    if ASYNC_RESET and reset_n = '0' then
      count <= (others => '0');
      captured <= (others => '0');
      cross_capture <= '0'; stim_capture <= '0';
    elsif rising_edge(clk) then
      if reset_n = '0' then
        count <= (others => '0'); captured <= (others => '0');
        cross_capture <= '0'; stim_capture <= '0';
      else
        count <= count + STEP;
        captured <= rom_data;
        cross_capture <= external_ff; stim_capture <= stimulus;
      end if;
    end if;
  end process;
  process(clk)
  begin
    if rising_edge(clk) then
      if reset_n = '0' then sync_q <= (others => '0');
      else sync_q <= sync_q + 1; end if;
    end if;
  end process;
  addr <= std_logic_vector(count);
  sync_count <= std_logic_vector(sync_q);
  comb <= rom_data xor std_logic_vector(to_unsigned(COMB_MASK, 8));
  sda_o <= '0';
  sda_oe <= '1' when STUCK_LOW else pull_low;
  sda_read <= sda_i;
end architecture;
