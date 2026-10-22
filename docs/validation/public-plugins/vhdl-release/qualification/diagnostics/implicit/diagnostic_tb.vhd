library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity diagnostic_tb is end;
architecture probe of diagnostic_tb is signal clk, advance, idle_q : std_logic := '0'; signal integer_q, unknown_q : std_logic_vector(3 downto 0); begin
 dut : entity work.implicit_fixture port map (clk, advance, integer_q, idle_q, unknown_q);
 process begin wait for 1 ps;
            assert integer_q = "0101" and idle_q = '1' and is_x(unknown_q) severity failure;
            report "NATIVE integer_q=" & to_string(integer_q) & " idle_q=" & std_logic'image(idle_q) & " unknown_q=" & to_string(unknown_q); std.env.stop; wait; end process;
end;