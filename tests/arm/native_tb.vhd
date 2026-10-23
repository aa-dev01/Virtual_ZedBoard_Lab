library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all; use ieee.std_logic_textio.all;
use std.textio.all;
entity native_tb is generic (INPUT_FILE: string; OUTPUT_FILE: string); end;
architecture test of native_tb is
  signal clk,reset_n,awvalid,awready,wvalid,wready,bvalid,bready,arvalid,arready,rvalid,rready,irq: std_logic;
  signal awaddr,wdata,araddr,rdata,gpio,count,ticks: std_logic_vector(31 downto 0);
  signal wstrb: std_logic_vector(3 downto 0); signal bresp,rresp: std_logic_vector(1 downto 0);
  signal switches: std_logic_vector(7 downto 0);signal buttons: std_logic_vector(4 downto 0);
begin
  dut: entity work.lab_axil port map(clk,reset_n,awvalid,awready,awaddr,wvalid,wready,wdata,wstrb,
    bvalid,bready,bresp,arvalid,arready,araddr,rvalid,rready,rdata,rresp,switches,buttons,gpio,count,ticks,irq);
  process
    file inputs: text open read_mode is INPUT_FILE; file outputs: text open write_mode is OUTPUT_FILE;
    variable l,o: line;
    type words is array(0 to 12) of std_logic_vector(31 downto 0);variable v: words;
    procedure field(variable dest: inout line; val: std_logic_vector) is
    begin hwrite(dest,std_logic_vector(resize(unsigned(val),32)));write(dest,string'(" "));end;
    procedure bitfield(variable dest: inout line; val: std_logic) is
      variable z:std_logic_vector(0 downto 0);
    begin z(0):=val;field(dest,z);end;
  begin
    while not endfile(inputs) loop
      readline(inputs,l);for i in 0 to 12 loop hread(l,v(i));end loop;
      clk<=v(0)(0);reset_n<=v(1)(0);awaddr<=v(2);awvalid<=v(3)(0);wdata<=v(4);wstrb<=v(5)(3 downto 0);
      wvalid<=v(6)(0);bready<=v(7)(0);araddr<=v(8);arvalid<=v(9)(0);rready<=v(10)(0);switches<=v(11)(7 downto 0);buttons<=v(12)(4 downto 0);
      wait for 5 ns;
      field(o,rdata);field(o,gpio);field(o,count);field(o,ticks);bitfield(o,awready);bitfield(o,wready);
      bitfield(o,bvalid);field(o,bresp);bitfield(o,arready);bitfield(o,rvalid);field(o,rresp);bitfield(o,irq);writeline(outputs,o);
    end loop;
    std.env.finish;
  end process;
end;
