library ieee;use ieee.std_logic_1164.all;use ieee.numeric_std.all;use ieee.std_logic_textio.all;use std.textio.all;
entity dma_native_tb is generic(INPUT_FILE:string;OUTPUT_FILE:string);end;
architecture test of dma_native_tb is
 signal clk,reset_n,active,awvalid,awready,wvalid,wready,bvalid,bready,arvalid,arready,rvalid,rready:std_logic;
 signal req_valid,req_ready,req_write,rsp_valid,rsp_ready,irq:std_logic;
 signal awaddr,wdata,araddr,rdata,req_address,req_data,src,dst,len,off,tag,rsp_error,rsp_data,status,bytes,error:std_logic_vector(31 downto 0);
 signal wstrb:std_logic_vector(3 downto 0);signal bresp,rresp:std_logic_vector(1 downto 0);
begin
 dut:entity work.lab_dma port map(clk,reset_n,active,awvalid,awready,awaddr,wvalid,wready,wdata,wstrb,bvalid,bready,bresp,
 arvalid,arready,araddr,rvalid,rready,rdata,rresp,req_valid,req_ready,req_write,req_address,req_data,src,dst,len,off,tag,
 rsp_valid,rsp_ready,rsp_error,rsp_data,status,bytes,error,irq);
 process
 file inputs:text open read_mode is INPUT_FILE;file outputs:text open write_mode is OUTPUT_FILE;
 variable l,o:line;type words is array(0 to 15)of std_logic_vector(31 downto 0);variable v:words;
 procedure field(variable dest:inout line;val:std_logic_vector)is
 begin hwrite(dest,std_logic_vector(resize(unsigned(val),32)));write(dest,string'(" "));end;
 procedure bitfield(variable dest:inout line;val:std_logic)is variable z:std_logic_vector(0 downto 0);
 begin z(0):=val;field(dest,z);end;
 begin
 while not endfile(inputs)loop
 readline(inputs,l);for i in 0 to 15 loop hread(l,v(i));end loop;
 clk<=v(0)(0);reset_n<=v(1)(0);active<=v(2)(0);awaddr<=v(3);awvalid<=v(4)(0);wdata<=v(5);wstrb<=v(6)(3 downto 0);
 wvalid<=v(7)(0);bready<=v(8)(0);araddr<=v(9);arvalid<=v(10)(0);rready<=v(11)(0);req_ready<=v(12)(0);rsp_valid<=v(13)(0);rsp_error<=v(14);rsp_data<=v(15);
 wait for 5 ns;
 field(o,rdata);field(o,req_address);field(o,req_data);field(o,src);field(o,dst);field(o,len);field(o,off);field(o,tag);field(o,status);field(o,bytes);field(o,error);
 bitfield(o,awready);bitfield(o,wready);bitfield(o,bvalid);field(o,bresp);bitfield(o,arready);bitfield(o,rvalid);field(o,rresp);
 bitfield(o,req_valid);bitfield(o,req_write);bitfield(o,rsp_ready);bitfield(o,irq);writeline(outputs,o);
 end loop;std.env.finish;end process;
end;
