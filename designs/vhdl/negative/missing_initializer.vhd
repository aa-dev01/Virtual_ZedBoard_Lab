library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity missing_initializer is
  port (clk, reset_n : in std_logic;
        rom_data : in std_logic_vector(7 downto 0);
        external_ff, stimulus, sda_i, pull_low : in std_logic;
        addr, comb, captured : out std_logic_vector(7 downto 0);
        cross_capture, stim_capture, sda_o, sda_oe, sda_read : out std_logic;
        sync_count : out std_logic_vector(7 downto 0));
end entity;
architecture broken of missing_initializer is
  signal initialized_q : unsigned(7 downto 0); -- Deliberate defect; never qualified.
begin
  core : entity work.semantic_core
    port map (clk, reset_n, rom_data, external_ff, stimulus, sda_i, pull_low,
              addr, comb, captured, cross_capture, stim_capture, sda_o, sda_oe, sda_read, open);
  process(clk)
  begin
    if rising_edge(clk) and stimulus = '1' then initialized_q <= initialized_q + 1; end if;
  end process;
  sync_count <= std_logic_vector(initialized_q);
end architecture;
