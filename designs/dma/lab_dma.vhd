library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.dma_registers.all;
-- Project word-at-a-time DMA. Data moves only through this RTL latch.
entity lab_dma is
  generic (DEFECT: natural := 0);
  port (clk, reset_n, adapter_active: in std_logic;
    awvalid: in std_logic; awready: out std_logic; awaddr: in std_logic_vector(31 downto 0);
    wvalid: in std_logic; wready: out std_logic; wdata: in std_logic_vector(31 downto 0); wstrb: in std_logic_vector(3 downto 0);
    bvalid: out std_logic; bready: in std_logic; bresp: out std_logic_vector(1 downto 0);
    arvalid: in std_logic; arready: out std_logic; araddr: in std_logic_vector(31 downto 0);
    rvalid: out std_logic; rready: in std_logic; rdata: out std_logic_vector(31 downto 0); rresp: out std_logic_vector(1 downto 0);
    req_valid: out std_logic; req_ready: in std_logic; req_write: out std_logic;
    req_address, req_data, desc_src, desc_dst, desc_length, desc_offset, desc_tag: out std_logic_vector(31 downto 0);
    rsp_valid: in std_logic; rsp_ready: out std_logic; rsp_error, rsp_data: in std_logic_vector(31 downto 0);
    status_observed, bytes_observed, error_observed: out std_logic_vector(31 downto 0); irq: out std_logic);
end;
architecture rtl of lab_dma is
  type phase is (idle, read_request, read_response, write_request, write_response);
  signal state: phase;
  signal src,dst,len,tag,progress,word_latch,terminal,err: std_logic_vector(31 downto 0);
  signal enabled,cancel_pending,have_a,have_w,bv,rv: std_logic;
  signal address,data: std_logic_vector(31 downto 0);
  signal strobes: std_logic_vector(3 downto 0);
  signal status: std_logic_vector(31 downto 0);
begin
  awready<=not have_a and not bv; wready<=not have_w and not bv;
  arready<=not rv; bvalid<=bv; rvalid<=rv;
  desc_src<=src; desc_dst<=dst; desc_length<=len; desc_offset<=progress; desc_tag<=tag;
  -- A private request may be withdrawn before its VALID/READY acceptance.
  -- A beat accepted on the CANCEL edge is already issued and must drain.
  req_valid<='1' when (state=read_request or state=write_request) and cancel_pending='0' else '0';
  req_write<='1' when state=write_request else '0';
  req_address<=std_logic_vector(unsigned(dst)+unsigned(progress)) when state=write_request else std_logic_vector(unsigned(src)+unsigned(progress));
  req_data<=not word_latch when DEFECT=2 else word_latch;
  rsp_ready<='1' when state=read_response or state=write_response else '0';
  status<=terminal or x"00000001" when state/=idle else terminal;
  status_observed<=status; bytes_observed<=progress; error_observed<=err;
  irq<=enabled when terminal/=x"00000000" else '0';
  process(clk,reset_n)
    variable offset: natural;
    variable cancel_now, cancelling: boolean;
  begin
    if reset_n='0' then
      src<=(others=>'0');dst<=(others=>'0');len<=(others=>'0');tag<=(others=>'0');progress<=(others=>'0');
      word_latch<=(others=>'0');terminal<=(others=>'0');err<=(others=>'0');state<=idle;
      enabled<='0';cancel_pending<='0';have_a<='0';have_w<='0';bv<='0';rv<='0';
      address<=(others=>'0');data<=(others=>'0');strobes<=(others=>'0');bresp<="00";rresp<="00";rdata<=(others=>'0');
    elsif rising_edge(clk) then
      -- Decode the command being committed on THIS edge. Signal assignment
      -- order cannot make a new cancel_pending value visible in this process.
      cancel_now := have_a='1' and have_w='1' and bv='0' and
        address(11 downto 0)=std_logic_vector(to_unsigned(DMA_COMMAND,12)) and
        strobes="1111" and data=x"00000002" and state/=idle;
      cancelling := cancel_pending='1' or cancel_now;
      case state is
        when idle => null;
        when read_request =>
          if cancel_pending='1' then terminal<=x"00000008";state<=idle;
          elsif req_ready='1' then state<=read_response;
          elsif cancel_now then terminal<=x"00000008";state<=idle;end if;
        when read_response =>
          if rsp_valid='1' then
            if rsp_error/=x"00000000" then err<=rsp_error;terminal<=x"00000004";state<=idle;
            elsif cancelling then terminal<=x"00000008";state<=idle;
            else word_latch<=rsp_data;state<=write_request;end if;
          end if;
        when write_request =>
          if cancel_pending='1' then terminal<=x"00000008";state<=idle;
          elsif req_ready='1' then
            state<=write_response;
            if DEFECT=1 then terminal<=x"00000002";end if;
          elsif cancel_now then terminal<=x"00000008";state<=idle;end if;
        when write_response =>
          if rsp_valid='1' then
            if rsp_error/=x"00000000" then err<=rsp_error;terminal<=x"00000004";state<=idle;
            else
              progress<=std_logic_vector(unsigned(progress)+4);
              if cancelling then terminal<=x"00000008";state<=idle;
              elsif unsigned(progress)+4=unsigned(len) then terminal<=x"00000002";state<=idle;
              else state<=read_request;end if;
            end if;
          end if;
      end case;
      if bv='1' and bready='1' then bv<='0';end if;
      if rv='1' and rready='1' then rv<='0';end if;
      if awvalid='1' and have_a='0' and bv='0' then address<=awaddr;have_a<='1';end if;
      if wvalid='1' and have_w='0' and bv='0' then data<=wdata;strobes<=wstrb;have_w<='1';end if;
      if have_a='1' and have_w='1' and bv='0' then
        have_a<='0';have_w<='0';bv<='1';bresp<="00";
        offset:=to_integer(unsigned(address(11 downto 0)));
        if address(1 downto 0)/="00" then bresp<="11";
        elsif strobes/="1111" then bresp<="10";
        else
          case offset is
            when DMA_COMMAND =>
              if data=x"00000001" then
                if state=idle and terminal=x"00000000" and adapter_active='0' then
                  progress<=(others=>'0');err<=(others=>'0');cancel_pending<='0';state<=read_request;
                else bresp<="10";end if;
              elsif data=x"00000002" then
                if state/=idle then cancel_pending<='1';end if;
              else bresp<="10";end if;
            when DMA_IRQ_ACK =>
              if state=idle and adapter_active='0' and data=x"00000001" then terminal<=(others=>'0');
              else bresp<="10";end if;
            when DMA_IRQ_ENABLE => enabled<=data(0);
            when DMA_SRC | DMA_DST | DMA_LENGTH | DMA_TAG =>
              if state/=idle or terminal/=x"00000000" or adapter_active='1' then bresp<="10";
              else
                case offset is
                  when DMA_SRC=>src<=data;when DMA_DST=>dst<=data;when DMA_LENGTH=>len<=data;when others=>tag<=data;
                end case;
              end if;
            when others=>bresp<="11";
          end case;
        end if;
      end if;
      if arvalid='1' and rv='0' then
        rv<='1';rdata<=(others=>'0');rresp<="00";
        offset:=to_integer(unsigned(araddr(11 downto 0)));
        if araddr(1 downto 0)/="00" then rresp<="11";
        else
          case offset is
            when DMA_ID=>rdata<=DMA_ID_VALUE;
            when DMA_SRC=>rdata<=src;when DMA_DST=>rdata<=dst;when DMA_LENGTH=>rdata<=len;
            when DMA_STATUS=>rdata<=status or (x"000000" & "000" & adapter_active & "0000");
            when DMA_BYTES=>rdata<=progress;when DMA_TAG=>rdata<=tag;
            when DMA_IRQ_ENABLE=>rdata<=x"0000000" & "000" & enabled;
            when DMA_ERROR=>rdata<=err;
            when others=>rresp<="11";
          end case;
        end if;
      end if;
    end if;
  end process;
end;
