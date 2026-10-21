library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity counter_debounce is
  generic (BYPASS : boolean := false);
  port (clk, reset_n : in std_logic;
        rom_data : in std_logic_vector(7 downto 0);
        external_ff, stimulus, sda_i, pull_low : in std_logic;
        addr, comb, captured : out std_logic_vector(7 downto 0);
        cross_capture, stim_capture, sda_o, sda_oe, sda_read : out std_logic;
        sync_count : out std_logic_vector(7 downto 0));
end entity;

architecture rtl of counter_debounce is
  signal stage_a, stage_b, level : std_logic;
  signal stable_ticks : unsigned(1 downto 0);
  signal presses : unsigned(7 downto 0);
begin
  core : entity work.semantic_core
    port map (clk, reset_n, rom_data, external_ff, stimulus, sda_i, pull_low,
              addr, comb, captured, cross_capture, open, sda_o, sda_oe, sda_read, open);
  process(clk, reset_n)
  begin
    if reset_n = '0' then
      stage_a <= '0'; stage_b <= '0'; level <= '0';
      stable_ticks <= (others => '0'); presses <= (others => '0');
    elsif rising_edge(clk) then
      stage_a <= stimulus; stage_b <= stage_a;
      if BYPASS then
        level <= stimulus;
        if stimulus = '1' and level = '0' then presses <= presses + 1; end if;
      elsif stage_b = level then stable_ticks <= (others => '0');
      elsif stable_ticks = 2 then
        level <= stage_b; stable_ticks <= (others => '0');
        if stage_b = '1' then presses <= presses + 1; end if;
      else stable_ticks <= stable_ticks + 1;
      end if;
    end if;
  end process;
  stim_capture <= level;
  sync_count <= std_logic_vector(presses);
end architecture;
