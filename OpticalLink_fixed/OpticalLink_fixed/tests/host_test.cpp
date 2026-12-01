#include "link_frame.h"
#include "link_phy.h"
#include "hal.h"
#include "config.h"
#include <vector>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <algorithm>
struct Edge { uint32_t time; bool level; };
static std::vector<Edge> edges;
static uint32_t tick; static bool txLevel; static size_t cursor; static bool rxLevel;
void hal_init(){}
uint32_t hal_micros(){ return tick++; }
void hal_wait_until_us(uint32_t t){ if ((int32_t)(t-tick)>0) tick=t; }
void hal_laser(bool x){ if(x!=txLevel){edges.push_back({tick,x});txLevel=x;} }
bool hal_light(){ while(cursor<edges.size() && (int32_t)(tick-edges[cursor].time)>=0)rxLevel=edges[cursor++].level;return rxLevel; }
static std::vector<uint8_t> bytes; static size_t pos;
static bool readByte(uint8_t *p){if(pos>=bytes.size())return false;*p=bytes[pos++];return true;}
static void setBytes(const uint8_t *p,size_t n){bytes.assign(p,p+n);pos=0;}
int main(){
 uint8_t buf[WIRE_MAX]; uint8_t ctl[8];
 assert(crc16((const uint8_t*)"123456789",9)==0x29B1);
 size_t n=frame_make_echo(ctl,1,0xFE80,0xABCD); setBytes(ctl,n); assert(frame_read(readByte,buf,sizeof buf)==8); assert(!memcmp(ctl,buf,n));
 n=frame_make_conf(ctl,0,0xFFFF); setBytes(ctl,n); assert(frame_read(readByte,buf,6)==6);
 uint8_t bad[10]={FT_DATA,1,0,0,0,0,0,0,0xFF,0xFF};
 uint8_t guard[12]; memset(guard,0xAA,sizeof guard); setBytes(bad,10); assert(frame_read(readByte,guard+2,8)==-2); assert(guard[10]==0xAA&&guard[11]==0xAA); assert(pos==1);
 setBytes(bad,10); assert(frame_read(readByte,buf,sizeof buf)==-2);
 bad[8]=17;bad[9]=0; setBytes(bad,10); assert(frame_read(readByte,buf,sizeof buf)==-1);
 uint8_t data[WIRE_MAX]; memset(data,0,sizeof data); data[0]=FT_DATA;data[1]=1;unsigned clen=1+MAX_MSG+TAG_LEN;data[8]=clen&255;data[9]=clen>>8;for(unsigned i=10;i<10+clen;i++)data[i]=(uint8_t)(i*37);n=frame_seal(data,10+clen);setBytes(data,n);assert(frame_read(readByte,buf,sizeof buf)==(int)n);data[11]^=1;setBytes(data,n);assert(frame_read(readByte,buf,sizeof buf)==-4);data[11]^=1;
 // Capture real transmitter code and replay its edges into actual receiver code.
 for(unsigned start=0;start<=12;start++){
  edges.clear();tick=0;txLevel=false;phy_tx(data,n);tick=start*BIT_US;cursor=0;rxLevel=false;
  assert(phy_hunt(40*BIT_US/1000));assert(frame_read(phy_rx_byte,buf,sizeof buf)==(int)n);assert(!memcmp(data,buf,n));
 }
 // A false preamble followed by a gap must not prevent finding the next frame.
 edges.clear();tick=0;txLevel=false;
 for(unsigned i=0;i<10;i++){hal_laser(true);tick+=BIT_US/2;hal_laser(false);tick+=BIT_US/2;}
 tick+=5*BIT_US;phy_tx(data,n);tick=0;cursor=0;rxLevel=false;assert(phy_hunt(80*BIT_US/1000));assert(frame_read(phy_rx_byte,buf,sizeof buf)==(int)n);
 puts("PASS: CRC, control frames, truncated/oversized frames, guard bytes, maximum payload, corrupted CRC, 13 receive offsets, false-preamble recovery");
}
