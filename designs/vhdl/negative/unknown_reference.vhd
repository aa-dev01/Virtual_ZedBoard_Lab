library ieee;
use ieee.std_logic_1164.all;
entity unknown_reference is
  port (clk, reset_n : in std_logic;
        rom_data : in std_logic_vector(7 downto 0);
        external_ff, stimulus, sda_i, pull_low : in std_logic;
        addr, comb, captured : out std_logic_vector(7 downto 0);
        cross_capture, stim_capture, sda_o, sda_oe, sda_read : out std_logic;
        sync_count : out std_logic_vector(7 downto 0));
end entity;
architecture broken of unknown_reference is
  signal unreset_q : std_logic_vector(7 downto 0); -- Deliberate native U observation.
begin
  core : entity work.semantic_core
    port map (clk, reset_n, rom_data, external_ff, stimulus, sda_i, pull_low,
              addr, comb, open, cross_capture, stim_capture, sda_o, sda_oe, sda_read, sync_count);
  process(clk)
  begin
    if rising_edge(clk) and stimulus = '1' then unreset_q <= rom_data; end if;
  end process;
  captured <= unreset_q;
end architecture;
