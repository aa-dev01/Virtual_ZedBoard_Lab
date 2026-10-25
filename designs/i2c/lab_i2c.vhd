library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.i2c_registers.all;
entity lab_i2c is
 generic(DEFECT:natural:=0);
 port(clk,reset_n:in std_logic;
  awvalid:in std_logic;awready:out std_logic;awaddr:in std_logic_vector(31 downto 0);
  wvalid:in std_logic;wready:out std_logic;wdata:in std_logic_vector(31 downto 0);wstrb:in std_logic_vector(3 downto 0);
  bvalid:out std_logic;bready:in std_logic;bresp:out std_logic_vector(1 downto 0);
  arvalid:in std_logic;arready:out std_logic;araddr:in std_logic_vector(31 downto 0);
  rvalid:out std_logic;rready:in std_logic;rdata:out std_logic_vector(31 downto 0);rresp:out std_logic_vector(1 downto 0);
  scl_i,sda_i,scl_known,sda_known:in std_logic;
  scl_o,scl_oe,sda_o,sda_oe,device_reset_n:out std_logic;
  sample_observed,high_observed:out std_logic;operation_observed:out std_logic_vector(3 downto 0);
  status_observed,count_observed,error_observed:out std_logic_vector(31 downto 0));
end;
architecture rtl of lab_i2c is
 type phase is(idle,start_low,start_raise,start_high,start_fall,start_finish,stop_low,stop_raise,stop_high,stop_release,
                 low_setup,high_wait,high_hold,fall_wait);
 signal state:phase;
 signal have_a,have_w,bv,rv,active,busy,scl_enable,sda_enable:std_logic;
 signal address,data:std_logic_vector(31 downto 0);signal strobes:std_logic_vector(3 downto 0);
 signal tx,rx,shift_in:std_logic_vector(7 downto 0);
 signal divider,ticks,timeout,age:unsigned(15 downto 0);
 signal step:integer range 0 to 8;signal operation:integer range 0 to 5;
 signal terminal,err,completed,status:std_logic_vector(31 downto 0);
 signal nack:std_logic;
begin
 awready<=not have_a and not bv;wready<=not have_w and not bv;bvalid<=bv;
 arready<=not rv;rvalid<=rv;scl_oe<=scl_enable;sda_oe<=sda_enable;
 scl_o<='0';sda_o<=sda_enable when DEFECT=2 else '0';
 high_observed<='1' when state=high_hold and busy='1' else '0';
 operation_observed<=std_logic_vector(to_unsigned(operation,4));
 status<=terminal or (x"0000000" & "000" & busy) or (x"000000" & "000" & active & "0000");
 status_observed<=status;count_observed<=completed;error_observed<=err;
 process(clk,reset_n)
  variable offset:natural;variable reset_now,cancel_now,mismatch:boolean;
 begin
  if reset_n='0' then
   state<=idle;have_a<='0';have_w<='0';bv<='0';rv<='0';active<='0';busy<='0';scl_enable<='0';sda_enable<='0';
   address<=(others=>'0');data<=(others=>'0');strobes<=(others=>'0');tx<=(others=>'0');rx<=(others=>'0');shift_in<=(others=>'0');
   divider<=to_unsigned(4,16);timeout<=to_unsigned(4096,16);ticks<=(others=>'0');age<=(others=>'0');step<=0;operation<=0;nack<='0';
   terminal<=(others=>'0');err<=(others=>'0');completed<=(others=>'0');bresp<="00";rresp<="00";rdata<=(others=>'0');sample_observed<='0';device_reset_n<='0';
  elsif rising_edge(clk) then
   sample_observed<='0';device_reset_n<='1';
   reset_now:=have_a='1' and have_w='1' and bv='0' and address(11 downto 0)=std_logic_vector(to_unsigned(I2C_COMMAND,12)) and strobes="1111" and data=x"00000007";
   cancel_now:=have_a='1' and have_w='1' and bv='0' and address(11 downto 0)=std_logic_vector(to_unsigned(I2C_COMMAND,12)) and strobes="1111" and data=x"00000006" and busy='1';
   if busy='1' and not reset_now and not cancel_now then
    if scl_known/='1' or sda_known/='1' then
     state<=idle;busy<='0';active<='0';scl_enable<='0';sda_enable<='0';terminal<=x"00000004";err<=x"00000002";
    elsif age+1>=timeout then
     state<=idle;busy<='0';active<='0';scl_enable<='0';sda_enable<='0';terminal<=x"00000004";err<=x"00000003";
    else
     age<=age+1;
     case state is
      when idle=>null;
      when start_low=>
       if scl_i='0' then sda_enable<='0';
        if ticks+1=divider then ticks<=(others=>'0');scl_enable<='0';state<=start_raise;else ticks<=ticks+1;end if;
       else ticks<=(others=>'0');end if;
      when start_raise=>
       if scl_i='1' and sda_i='1' then ticks<=(others=>'0');state<=start_high;end if;
      when start_high=>
       if scl_i='0' or sda_i='0' then ticks<=(others=>'0');state<=start_raise;
       elsif ticks+1=divider then sda_enable<='1';ticks<=(others=>'0');state<=start_fall;
       else ticks<=ticks+1;end if;
      when start_fall=>
       if ticks+1=divider then
        scl_enable<='1';ticks<=(others=>'0');state<=start_finish;
       else ticks<=ticks+1;end if;
      when start_finish=>if scl_i='0' then state<=idle;busy<='0';active<='1';terminal<=x"00000002";end if;
      when stop_low=>
       if scl_i='0' then sda_enable<='1';
        if ticks+1=divider then ticks<=(others=>'0');scl_enable<='0';state<=stop_raise;else ticks<=ticks+1;end if;
       else ticks<=(others=>'0');end if;
      when stop_raise=>if scl_i='1' then ticks<=(others=>'0');state<=stop_high;end if;
      when stop_high=>
       if scl_i='0' then ticks<=(others=>'0');state<=stop_raise;
       elsif ticks+1=divider then ticks<=(others=>'0');sda_enable<='0';state<=stop_release;
       else ticks<=ticks+1;end if;
      when stop_release=>
       if scl_i='1' and sda_i='1' then
        if ticks+1=divider then state<=idle;busy<='0';active<='0';terminal<=x"00000002";ticks<=(others=>'0');else ticks<=ticks+1;end if;
       else ticks<=(others=>'0');end if;
      when low_setup=>
       if scl_i='0' then
        if step<8 and operation=3 then sda_enable<=not tx(7-step);
        elsif step=8 and operation=4 then sda_enable<='1';else sda_enable<='0';end if;
        if ticks+1=divider then ticks<=(others=>'0');scl_enable<='0';state<=high_wait;else ticks<=ticks+1;end if;
       else ticks<=(others=>'0');end if;
      when high_wait=>
       if scl_i='1' or DEFECT=3 then ticks<=(others=>'0');state<=high_hold;end if;
      when high_hold=>
       if scl_i='0' and DEFECT/=3 then state<=high_wait;ticks<=(others=>'0');
       elsif ticks+1=divider then
        ticks<=(others=>'0');scl_enable<='1';state<=fall_wait;
        if DEFECT/=1 then
         sample_observed<='1';
         if step<8 and operation/=3 then shift_in<=shift_in(6 downto 0)&sda_i;end if;
        end if;
        if step=8 and operation=3 then nack<=sda_i;end if;
        mismatch:=false;
        if step<8 then
         if operation=3 then mismatch:=sda_i/=tx(7-step);end if;
        else mismatch:=(operation=4 and sda_i/='0') or (operation=5 and sda_i/='1');end if;
        if mismatch then
         state<=idle;busy<='0';active<='0';scl_enable<='0';sda_enable<='0';terminal<=x"00000004";err<=x"00000002";
        end if;
        if DEFECT=4 and step=7 then state<=idle;busy<='0';terminal<=x"00000002";completed<=std_logic_vector(unsigned(completed)+1);end if;
       else ticks<=ticks+1;end if;
      when fall_wait=>
       if scl_i='0' then
        if DEFECT=1 then sample_observed<='1';if step<8 and operation/=3 then shift_in<=shift_in(6 downto 0)&sda_i;end if;end if;
        if step=8 then
         state<=idle;busy<='0';
         if operation=3 and nack='1' then terminal<=x"00000004";err<=x"00000001";active<='0';scl_enable<='0';sda_enable<='0';
         else terminal<=x"00000002";completed<=std_logic_vector(unsigned(completed)+1);if operation/=3 then rx<=shift_in;end if;end if;
        else step<=step+1;ticks<=(others=>'0');state<=low_setup;end if;
       end if;
     end case;
    end if;
   end if;
   if bv='1' and bready='1' then bv<='0';end if;
   if rv='1' and rready='1' then rv<='0';end if;
   if awvalid='1' and have_a='0' and bv='0' then address<=awaddr;have_a<='1';end if;
   if wvalid='1' and have_w='0' and bv='0' then data<=wdata;strobes<=wstrb;have_w<='1';end if;
   if have_a='1' and have_w='1' and bv='0' then
    have_a<='0';have_w<='0';bv<='1';bresp<="00";offset:=to_integer(unsigned(address(11 downto 0)));
    if address(1 downto 0)/="00" then bresp<="11";
    elsif strobes/="1111" then bresp<="10";err<=x"00000004";
    else case offset is
     when I2C_COMMAND=>
      if data=x"00000007" then
       device_reset_n<='0';
       state<=idle;busy<='0';active<='0';scl_enable<='0';sda_enable<='0';terminal<=(others=>'0');err<=(others=>'0');completed<=(others=>'0');
       tx<=(others=>'0');rx<=(others=>'0');shift_in<=(others=>'0');divider<=to_unsigned(4,16);timeout<=to_unsigned(4096,16);age<=(others=>'0');ticks<=(others=>'0');step<=0;operation<=0;nack<='0';
      elsif cancel_now then device_reset_n<='0';state<=idle;busy<='0';active<='0';scl_enable<='0';sda_enable<='0';terminal<=x"00000008";err<=(others=>'0');
      elsif busy='1' then bresp<="10";err<=x"00000004";
      elsif data=x"00000008" then terminal<=(others=>'0');err<=(others=>'0');
      elsif data=x"00000001" then
       busy<='1';terminal<=(others=>'0');err<=(others=>'0');age<=(others=>'0');ticks<=(others=>'0');operation<=1;
       if active='1' then scl_enable<='1';state<=start_low;else scl_enable<='0';sda_enable<='0';state<=start_raise;end if;
      elsif active='1' and unsigned(data)>=2 and unsigned(data)<=5 then
       busy<='1';terminal<=(others=>'0');err<=(others=>'0');age<=(others=>'0');ticks<=(others=>'0');operation<=to_integer(unsigned(data(3 downto 0)));scl_enable<='1';
       if data=x"00000002" then state<=stop_low;
       else state<=low_setup;step<=0;shift_in<=(others=>'0');nack<='0';end if;
      else bresp<="10";err<=x"00000004";end if;
     when I2C_TX=>if busy='1' or unsigned(data)>255 then bresp<="10";err<=x"00000004";else tx<=data(7 downto 0);end if;
     when I2C_DIVIDER=>if busy='1' or unsigned(data)<2 or unsigned(data)>65535 then bresp<="10";err<=x"00000004";else divider<=unsigned(data(15 downto 0));end if;
     when I2C_TIMEOUT=>if busy='1' or unsigned(data)<16 or unsigned(data)>65535 then bresp<="10";err<=x"00000004";else timeout<=unsigned(data(15 downto 0));end if;
     when others=>bresp<="11";
    end case;end if;
   end if;
   if arvalid='1' and rv='0' then
    rv<='1';rdata<=(others=>'0');rresp<="00";offset:=to_integer(unsigned(araddr(11 downto 0)));
    if araddr(1 downto 0)/="00" then rresp<="11";
    else case offset is
     when I2C_ID=>rdata<=I2C_ID_VALUE;when I2C_TX=>rdata<=x"000000"&tx;when I2C_RX=>rdata<=x"000000"&rx;
     when I2C_STATUS=>rdata<=status;when I2C_DIVIDER=>rdata<=x"0000"&std_logic_vector(divider);
     when I2C_TIMEOUT=>rdata<=x"0000"&std_logic_vector(timeout);when I2C_COUNT=>rdata<=completed;when I2C_ERROR=>rdata<=err;
     when others=>rresp<="11";
    end case;end if;
   end if;
  end if;
 end process;
end;
