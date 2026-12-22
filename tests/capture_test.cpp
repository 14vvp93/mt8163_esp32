#include "stream.h"
#include <cassert>
int main(){
 Capture c;Frame f{};f.id=0x201;f.dlc=2;f.data[0]=1;f.us=100;
 c.add(f);assert(c.rowCount==1&&c.rows[0].count==1);
 f.us=200;f.data[1]=5;c.add(f);assert(c.rows[0].period==100&&c.rows[0].changed==2);
 f.us=300;c.add(f);assert(c.rows[0].changed==2);
 f.dlc=1;c.add(f);assert(c.rows[0].changed==2);
 f.flags=2;c.add(f);assert(c.rowCount==2);
 for(unsigned i=0;i<Capture::LOG+976;++i){f.id=i;f.us=400+i;c.add(f);}
 assert(c.logCount==Capture::LOG&&c.received==Capture::LOG+981&&c.overwritten==981&&c.rowCount==256);
 Frame out[Capture::LOG];c.copyLog(out);assert(out[0].id==976&&out[Capture::LOG-1].id==Capture::LOG+975);
 Frame tail[1024];c.copyLog(tail,1024);assert(tail[0].id==Capture::LOG-48&&tail[1023].id==Capture::LOG+975);
 uint8_t buf[Phone::HEADER+Phone::LIMIT*Phone::STRIDE];
 auto check=[&](uint64_t cursor,unsigned first,unsigned count){
   assert(Phone::pack(buf,c,cursor,3,125,125,0,1,2,3)==44+22*count);
   assert(buf[28]+256u*buf[29]==first);
   for(unsigned i=0;i<count;i++){
     const auto p=buf+44+22*i;
     assert(p[8]+256u*p[9]==first+i-5 && p[12]==2);
   }
 };
 check(0,981,512);check(1493,1493,512);check(Capture::LOG+980,Capture::LOG+980,1);check(Capture::LOG+981,Capture::LOG+981,0);
 c.clear();assert(!c.logCount&&!c.rowCount&&!c.received&&!c.overwritten);
 c.add(f);assert(c.rowCount==1&&c.rows[0].count==1&&c.rows[0].changed==0);
}
