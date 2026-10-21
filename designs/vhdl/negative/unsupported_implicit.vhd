library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity implicit_fixture is
  port (clk, advance : in std_logic;
        integer_q : out std_logic_vector(3 downto 0);
        idle_q : out std_logic; unknown_q : out std_logic_vector(3 downto 0));
end entity;
architecture unsupported of implicit_fixture is
  type state_t is (idle, running, failed);
  signal state : state_t;
  signal value : integer range 5 to 10;
  signal uninitialized : std_logic_vector(3 downto 0);
begin
  process(clk)
  begin
    if rising_edge(clk) and advance = '1' then
      state <= running; value <= 6; uninitialized <= "1010";
    end if;
  end process;
  integer_q <= std_logic_vector(to_unsigned(value, 4));
  idle_q <= '1' when state = idle else '0';
  unknown_q <= uninitialized;
end architecture;
