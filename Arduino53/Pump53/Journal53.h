#pragma once
#include <stdint.h>
struct Event53 { uint32_t id,sec; uint16_t code,level; uint32_t value; };
struct Hour53 {uint32_t sec,samples,sumLevel,on,offline,starts;};
static_assert(sizeof(Event53)==16 && sizeof(Hour53)==24,"log size");
template<class R,unsigned N> struct History53 {
 R rows[N]{}; unsigned first=0,count=0,lost=0;
 R& at(unsigned i){return rows[(first+i)%N];}
 void pop(){first=(first+1)%N;--count;}
 void expire(uint32_t s){while(count && s-at(0).sec>=604800UL)pop();}
 void add(R r){expire(r.sec);if(count==N){pop();++lost;}at(count++)=r;}
};
struct Journal53 {
 History53<Event53,768> normal;
 History53<Event53,256> faults;
 History53<Hour53,170> hours;
 uint32_t serial=0,sec=0,tick=0,starts=0,downs=0;
 Hour53 hour{};
 void advance(uint32_t ms){uint32_t d=(ms-tick)/1000;tick+=d*1000;sec+=d;
 normal.expire(sec);faults.expire(sec);hours.expire(sec);
 if(sec-hour.sec>=3600){hour.sec+=3600;hours.add(hour);hour={};hour.sec=sec-sec%3600;}}
 void log(uint16_t c,unsigned l,uint32_t v){Event53 r={++serial,sec,c,uint16_t(l),v};if(c>=10)faults.add(r);else normal.add(r);}
 void sample(unsigned l,bool on,bool link){++hour.samples;hour.sumLevel+=l;hour.on+=on;hour.offline+=!link;}
};
static_assert(sizeof(Journal53)<=24576,"RAM budget");
