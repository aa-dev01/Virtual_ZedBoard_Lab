#!/usr/bin/env python3
"""Real raw PTY client example: challenge the guest fixture and verify its response."""
import argparse,errno,os,select,struct,time,tty,termios
class Client:
 def __init__(self,path):
  self.fd=os.open(path,os.O_RDWR|os.O_NONBLOCK|os.O_NOCTTY|os.O_CLOEXEC);tty.setraw(self.fd,termios.TCSANOW);self.buffer=bytearray();self.sequence=1
 def close(self):
  if self.fd>=0:os.close(self.fd);self.fd=-1
 def receive(self,deadline):
  if not select.select([self.fd],[],[],max(0,deadline-time.monotonic()))[0]:raise TimeoutError('UART response deadline')
  b=os.read(self.fd,8192)
  if not b:raise EOFError('UART endpoint hung up (session lost)')
  self.buffer.extend(b)
 def until(self,marker,timeout=180):
  end=time.monotonic()+timeout
  while marker not in self.buffer:self.receive(end)
  i=self.buffer.index(marker)+len(marker);data=bytes(self.buffer[:i]);del self.buffer[:i];return data
 def write(self,data,timeout=8,fragment=17):
  view=memoryview(data);end=time.monotonic()+timeout
  while view:
   if not select.select([],[self.fd],[],max(0,end-time.monotonic()))[1]:raise TimeoutError('UART write backpressure deadline')
   try:n=os.write(self.fd,view[:fragment]);view=view[n:]
   except BlockingIOError:pass
 def request(self,data=b'',op=1):
  seq=self.sequence;self.sequence+=1;return b'\xa6'+struct.pack('<BHH',op,len(data),seq)+data+struct.pack('<I',checksum(data,seq))
 def transact(self,data,fragment=17):
  seq=self.sequence;self.write(self.request(data),fragment=fragment);end=time.monotonic()+20
  # UART console prefix precedes binary framing; consume through the first B7.
  self.until(b'\xb7',timeout=20);self.buffer[:0]=b'\xb7'
  while len(self.buffer)<6:self.receive(end)
  magic,op,n,rseq=struct.unpack('<BBHH',self.buffer[:6]);assert n<=256 and magic==0xb7 and op==1 and rseq==seq,'UART response framing/sequence'
  while len(self.buffer)<10+n:self.receive(end)
  actual=bytes(self.buffer[6:6+n]);h=struct.unpack('<I',self.buffer[6+n:10+n])[0];del self.buffer[:10+n]
  expected=bytes(b^((0x5a+seq+i)&255)for i,b in enumerate(data))
  assert n==len(data)and actual==expected and h==checksum(actual,seq),'UART bidirectional transformed binary data'
  return actual
 def __enter__(self):return self
 def __exit__(self,*args):self.close()
def checksum(data,seq):
 h=2166136261^seq
 for b in data:h=((h^b)*16777619)&0xffffffff
 return h
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('endpoint');p.add_argument('--hex',default='00010a0d137f80ff');a=p.parse_args()
 with Client(a.endpoint)as c:
  # On a fixture newly started use until(READY) first; reconnect has no replay.
  print(c.transact(bytes.fromhex(a.hex)).hex())
