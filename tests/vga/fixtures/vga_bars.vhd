-- Phase 7 M4 VGA fixture (VHDL-2008): the vga_bars_core.v pattern with
-- ZedBoard-style port names, pinned by zedboard_vga.xdc. Defaults to the
-- VZLab fast 320x240 preset at DIV=2 (50 MHz pixel clock from 100 MHz).
library ieee;
use ieee.std_logic_1164.all;

entity vga_bars is
  generic (
    H_ACT  : natural := 320;
    H_FP   : natural := 8;
    H_SYNC : natural := 48;
    H_BP   : natural := 24;
    V_ACT  : natural := 240;
    V_FP   : natural := 5;
    V_SYNC : natural := 2;
    V_BP   : natural := 16;
    DIV    : natural := 2
  );
  port (
    clk     : in  std_logic;
    reset_n : in  std_logic;
    red     : out std_logic_vector(3 downto 0);
    green   : out std_logic_vector(3 downto 0);
    blue    : out std_logic_vector(3 downto 0);
    hsync   : out std_logic;
    vsync   : out std_logic
  );
end entity vga_bars;

architecture rtl of vga_bars is
  constant H_TOT : natural := H_ACT + H_FP + H_SYNC + H_BP;
  constant V_TOT : natural := V_ACT + V_FP + V_SYNC + V_BP;
  signal dcnt : natural range 0 to DIV - 1 := 0;
  signal hc   : natural range 0 to H_TOT - 1 := 0;
  signal vc   : natural range 0 to V_TOT - 1 := 0;
begin
  process (clk, reset_n)
    variable rgb : std_logic_vector(11 downto 0);
    variable bar : natural range 0 to 7;
  begin
    if reset_n = '0' then
      dcnt  <= 0;
      hc    <= 0;
      vc    <= 0;
      red   <= (others => '0');
      green <= (others => '0');
      blue  <= (others => '0');
      hsync <= '1';
      vsync <= '1';
    elsif rising_edge(clk) then
      if dcnt = DIV - 1 then
        dcnt <= 0;
        if hc = H_TOT - 1 then
          hc <= 0;
          if vc = V_TOT - 1 then
            vc <= 0;
          else
            vc <= vc + 1;
          end if;
        else
          hc <= hc + 1;
        end if;
      else
        dcnt <= dcnt + 1;
      end if;

      rgb := x"000";
      if hc < H_ACT and vc < V_ACT then
        if hc = 0 or vc = 0 or hc = H_ACT - 1 or vc = V_ACT - 1 then
          rgb := x"FFF";
        elsif vc >= V_ACT - V_ACT / 8 then
          if (hc mod 2) /= (vc mod 2) then
            rgb := x"FFF";
          else
            rgb := x"000";
          end if;
        else
          bar := 0;
          for k in 1 to 7 loop
            if hc * 8 >= k * H_ACT then
              bar := k;
            end if;
          end loop;
          case bar is
            when 0      => rgb := x"FFF";
            when 1      => rgb := x"FF0";
            when 2      => rgb := x"0FF";
            when 3      => rgb := x"0F0";
            when 4      => rgb := x"F0F";
            when 5      => rgb := x"F00";
            when 6      => rgb := x"00F";
            when others => rgb := x"000";
          end case;
        end if;
      end if;
      red   <= rgb(11 downto 8);
      green <= rgb(7 downto 4);
      blue  <= rgb(3 downto 0);
      if hc >= H_ACT + H_FP and hc < H_ACT + H_FP + H_SYNC then
        hsync <= '0';
      else
        hsync <= '1';
      end if;
      if vc >= V_ACT + V_FP and vc < V_ACT + V_FP + V_SYNC then
        vsync <= '0';
      else
        vsync <= '1';
      end if;
    end if;
  end process;
end architecture rtl;
