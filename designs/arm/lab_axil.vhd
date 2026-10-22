library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.registers.all;

-- Finite reviewed AXI4-Lite fixture. Every state element has explicit reset.
entity lab_axil is
  generic (BROKEN_GPIO: boolean := false);
  port (clk, reset_n: in std_logic;
    awvalid: in std_logic; awready: out std_logic; awaddr: in std_logic_vector(31 downto 0);
    wvalid: in std_logic; wready: out std_logic; wdata: in std_logic_vector(31 downto 0); wstrb: in std_logic_vector(3 downto 0);
    bvalid: out std_logic; bready: in std_logic; bresp: out std_logic_vector(1 downto 0);
    arvalid: in std_logic; arready: out std_logic; araddr: in std_logic_vector(31 downto 0);
    rvalid: out std_logic; rready: in std_logic; rdata: out std_logic_vector(31 downto 0); rresp: out std_logic_vector(1 downto 0);
    switches: in std_logic_vector(7 downto 0); buttons: in std_logic_vector(4 downto 0);
    gpio_observed, count_observed, ticks_observed: out std_logic_vector(31 downto 0);
    irq: out std_logic);
end;
architecture rtl of lab_axil is
  signal gpio, count, control, cmp, ien, ticks: std_logic_vector(31 downto 0);
  signal pending: std_logic;
  signal have_a, have_w, bv, rv: std_logic;
  signal address, data: std_logic_vector(31 downto 0);
  signal strobes: std_logic_vector(3 downto 0);
  function merge(oldval, newval: std_logic_vector(31 downto 0); mask: std_logic_vector(3 downto 0)) return std_logic_vector is
    variable v: std_logic_vector(31 downto 0) := oldval;
  begin
    for n in 0 to 3 loop
      if mask(n)='1' then v(n*8+7 downto n*8):=newval(n*8+7 downto n*8); end if;
    end loop;
    return v;
  end;
begin
  awready <= not have_a and not bv;
  wready <= not have_w and not bv;
  arready <= not rv;
  bvalid <= bv; rvalid <= rv;
  irq <= pending and ien(0);
  gpio_observed <= not gpio when BROKEN_GPIO else gpio;
  count_observed <= count; ticks_observed <= ticks;
  process(clk,reset_n)
    variable offset: natural;
  begin
    if reset_n='0' then
      gpio<=(others=>'0'); count<=(others=>'0'); control<=(others=>'0'); cmp<=(others=>'0');
      ien<=(others=>'0'); pending<='0'; ticks<=(others=>'0');
      have_a<='0'; have_w<='0'; address<=(others=>'0'); data<=(others=>'0'); strobes<=(others=>'0');
      bv<='0'; rv<='0'; bresp<="00"; rresp<="00"; rdata<=(others=>'0');
    elsif rising_edge(clk) then
      ticks<=std_logic_vector(unsigned(ticks)+1);
      if control(0)='1' then
        count<=std_logic_vector(unsigned(count)+1);
        if unsigned(count)+1=unsigned(cmp) then pending<='1'; end if;
      end if;
      if bv='1' and bready='1' then bv<='0'; end if;
      if rv='1' and rready='1' then rv<='0'; end if;
      if awvalid='1' and have_a='0' and bv='0' then address<=awaddr; have_a<='1'; end if;
      if wvalid='1' and have_w='0' and bv='0' then data<=wdata; strobes<=wstrb; have_w<='1'; end if;
      if have_a='1' and have_w='1' and bv='0' then
        have_a<='0'; have_w<='0'; bv<='1'; bresp<="00";
        offset:=to_integer(unsigned(address(11 downto 0)));
        if address(1 downto 0)/="00" then bresp<="11";
        else
          case offset is
            when REG_GPIO => gpio<=merge(gpio,data,strobes);
            when REG_COUNTER => count<=merge(count,data,strobes);
            when REG_CONTROL => control<=merge(control,data,strobes) and x"00000001";
            when REG_IRQ_COMPARE => cmp<=merge(cmp,data,strobes);
            when REG_IRQ_ENABLE => ien<=merge(ien,data,strobes) and x"00000001";
            when REG_IRQ_ACK => if strobes(0)='1' and data(0)='1' then pending<='0'; end if;
            when REG_ID | REG_VERSION | REG_IRQ_STATUS | REG_TIME_LO | REG_INPUTS => bresp<="10";
            when others => bresp<="11";
          end case;
        end if;
      end if;
      if arvalid='1' and rv='0' then
        rv<='1'; rdata<=(others=>'0'); rresp<="00";
        offset:=to_integer(unsigned(araddr(11 downto 0)));
        if araddr(1 downto 0)/="00" then rresp<="11";
        else
          case offset is
            when REG_ID => rdata<=REG_ID_VALUE;
            when REG_VERSION => rdata<=REG_VERSION_VALUE;
            when REG_GPIO => rdata<=gpio;
            when REG_COUNTER => rdata<=count;
            when REG_CONTROL => rdata<=control;
            when REG_IRQ_COMPARE => rdata<=cmp;
            when REG_IRQ_ENABLE => rdata<=ien;
            when REG_IRQ_STATUS => rdata<=x"0000000" & "000" & pending;
            when REG_TIME_LO => rdata<=ticks;
            when REG_INPUTS => rdata<=x"0000" & "000" & buttons & switches;
            when others => rresp<="11";
          end case;
        end if;
      end if;
    end if;
  end process;
end;
