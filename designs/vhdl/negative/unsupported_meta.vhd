library ieee;
use ieee.std_logic_1164.all;
entity meta_fixture is
  port (sel : in std_logic_vector(1 downto 0); result_q : out std_logic);
end entity;
architecture unsupported of meta_fixture is
begin
  result_q <= '1' when sel = "1X" else '0';
end architecture;
