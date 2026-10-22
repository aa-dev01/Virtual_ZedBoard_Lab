library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity diagnostic_tb is end;
architecture probe of diagnostic_tb is signal sel : std_logic_vector(1 downto 0) := "00"; signal result_q : std_logic; begin
 dut : entity work.meta_fixture port map (sel, result_q);
 process begin for n in 0 to 3 loop sel <= std_logic_vector(to_unsigned(n,2)); wait for 1 ps;
              assert result_q = '0' severity failure;
              report "NATIVE sel=" & to_string(sel) & " result_q=" & std_logic'image(result_q);
            end loop; std.env.stop; wait; end process;
end;