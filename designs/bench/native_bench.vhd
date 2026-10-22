-- Fresh Phase-1C board wrapper. The external seven-segment panel is not on a ZedBoard.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity native_bench is
  generic (BROKEN_LED : boolean := false);
  port (clk, reset_n : in std_logic;
        rom_data : in std_logic_vector(7 downto 0);
        external_ff, stimulus, sda_i, pull_low : in std_logic;
        switches : in std_logic_vector(7 downto 0);
        buttons : in std_logic_vector(4 downto 0);
        addr, comb, captured : out std_logic_vector(7 downto 0);
        cross_capture, stim_capture, sda_o, sda_oe, sda_read : out std_logic;
        sync_count, leds : out std_logic_vector(7 downto 0);
        segments_lo, segments_hi : out std_logic_vector(6 downto 0));
end entity;
architecture rtl of native_bench is
  signal address_value, presses, display_value, led_value : std_logic_vector(7 downto 0);
  function segments(value : std_logic_vector(3 downto 0)) return std_logic_vector is
  begin
    case value is
      when x"0" => return "0111111"; when x"1" => return "0000110";
      when x"2" => return "1011011"; when x"3" => return "1001111";
      when x"4" => return "1100110"; when x"5" => return "1101101";
      when x"6" => return "1111101"; when x"7" => return "0000111";
      when x"8" => return "1111111"; when x"9" => return "1101111";
      when x"A" => return "1110111"; when x"B" => return "1111100";
      when x"C" => return "0111001"; when x"D" => return "1011110";
      when x"E" => return "1111001"; when others => return "1110001";
    end case;
  end function;
begin
  counter : entity work.counter_debounce
    port map (clk, reset_n, rom_data, external_ff, stimulus or buttons(0), sda_i, pull_low or buttons(3),
              address_value, comb, captured, cross_capture, stim_capture, sda_o, sda_oe, sda_read, presses);
  addr <= address_value;
  sync_count <= presses;
  led_value <= switches xor address_value when buttons(1) = '1' else switches xor presses;
  leds <= not led_value when BROKEN_LED else led_value;
  display_value <= switches when buttons(2) = '1' else presses;
  segments_lo <= (others => '0') when buttons(4) = '1' else segments(display_value(3 downto 0));
  segments_hi <= (others => '0') when buttons(4) = '1' else segments(display_value(7 downto 4));
end architecture;
