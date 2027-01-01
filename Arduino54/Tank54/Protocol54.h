#pragma once
#include <stdint.h>
struct Cmd54 {uint32_t tx; uint16_t channel,value;};
constexpr uint16_t off54=65535;
inline bool valid54(Cmd54 c){return c.tx && c.channel<6 && (c.value==off54 || c.value<=(c.channel==0?100:(c.channel==2||c.channel==4?300:1)));}
struct State54 {uint16_t v[6];uint32_t tx;uint16_t tick;uint8_t flags,level;};
static_assert(sizeof(State54)==20 && sizeof(Cmd54)==8,"HIL BLE layout");
inline uint8_t fault54(const uint16_t *v,bool tank){
 if(tank)return (v[0]==off54?2:0)|(v[1]!=0?4:0);
 return (v[3]!=1?8:0)|(!v[4]||v[4]==off54?16:0)|(v[5]!=1?32:0);
}
inline float volume54(float liters,int inRate,int use,uint32_t ms){float n=liters+(inRate-use)*(ms/60000.f);return n<0?0:n>2200?2200:n;}
