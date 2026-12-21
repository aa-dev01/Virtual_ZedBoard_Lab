-- A first design for the ZedBoard: the LEDs show the switches.
-- Hold the centre button (BTNC) and they show a running counter instead.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity switches_and_leds is
  port (
    clk  : in  std_logic;                     -- 100 MHz clock of the board
    btnc : in  std_logic;                     -- centre button
    sw   : in  std_logic_vector(7 downto 0);  -- slide switches SW7..SW0
    led  : out std_logic_vector(7 downto 0)   -- LEDs LD7..LD0
  );
end entity;

architecture rtl of switches_and_leds is
  signal counter : unsigned(29 downto 0) := (others => '0');
begin

  process (clk)
  begin
    if rising_edge(clk) then
      counter <= counter + 1;
      if btnc = '1' then
        led <= std_logic_vector(counter(29 downto 22));
      else
        led <= sw;
      end if;
    end if;
  end process;

end architecture;
