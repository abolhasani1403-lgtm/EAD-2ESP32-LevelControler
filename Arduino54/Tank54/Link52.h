// USB bench only. Unauthenticated broadcast. No actuator outputs.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#include <esp_heap_caps.h>
#include "Journal53.h"
#include "Protocol54.h"
State54 state54={{94,0,8,1,30,1},0,0,1,94};
Cmd54 cmd54={};uint32_t target54=0,sent54=0;
float liters54=2068;
Journal53 journal;
bool halt53=false,dry53=false,noFlow53=false,full53=false;
uint32_t dump53=0,end53=0;
#if TANK
#include <BLEDevice.h>
#include <BLEServer.h>
#include <atomic>
BLECharacteristic *statusChar,*history53,*read54;
QueueHandle_t queue54;
class Write54: public BLECharacteristicCallbacks {
 void onWrite(BLECharacteristic *c) override {
  auto s=c->getValue();if(s.length()!=8)return;
  Cmd54 a;memcpy(&a,s.c_str(),8);if(valid54(a))xQueueSend(queue54,&a,0);
 }
};
std::atomic<bool> advertiseAgain(false);
class Events52: public BLEServerCallbacks {
 void onDisconnect(BLEServer*) override { advertiseAgain.store(true); }
};
void beginBLE(){
 BLEDevice::init("EAD-Tank48");
 auto server=BLEDevice::createServer(); server->setCallbacks(new Events52());
 auto service=server->createService(BLEUUID("cac34800-88fa-4070-80c2-032edbd55a48"),16);
 queue54=xQueueCreate(1,sizeof(Cmd54));
 read54=service->createCharacteristic("cac34854-88fa-4070-80c2-032edbd55a48",BLECharacteristic::PROPERTY_READ);
 if(queue54)service->createCharacteristic("cac34855-88fa-4070-80c2-032edbd55a48",BLECharacteristic::PROPERTY_WRITE)->setCallbacks(new Write54());
 statusChar=service->createCharacteristic("cac34801-88fa-4070-80c2-032edbd55a48",BLECharacteristic::PROPERTY_READ);
 history53=service->createCharacteristic("cac34853-88fa-4070-80c2-032edbd55a48",BLECharacteristic::PROPERTY_READ);
 statusChar->setValue("0,0,94,0"); service->start();
 auto ad=BLEDevice::getAdvertising(); ad->addServiceUUID(service->getUUID()); ad->setScanResponse(true); ad->start();
}
#endif
constexpr int linkLed=TANK?2:7;
constexpr uint32_t pairID=0x54EA2701;
struct Frame52 { uint32_t id,role,session,seq,echoSession,echoSeq,level,request; Cmd54 cmd;State54 state; };
static_assert(sizeof(Frame52)==60,"wire format");
Frame52 inbox={},peer={};
portMUX_TYPE lock52=portMUX_INITIALIZER_UNLOCKED;
bool pending=false,ready=false,linked=false,request=false;
uint32_t arrival=0,bootId,seq=0,ack=0,lastAck=0,lastTx=0,level=TANK?94:0;
uint8_t mac52[]={255,255,255,255,255,255};
#if ESP_IDF_VERSION_MAJOR >= 5
void rx52(const esp_now_recv_info_t*,const uint8_t *data,int n){
#else
void rx52(const uint8_t*,const uint8_t *data,int n){
#endif
 if(n!=sizeof(Frame52))return;
 Frame52 f; memcpy(&f,data,n);
 if(f.id!=pairID || f.role!=1-TANK || !f.session || !f.seq || f.level>100 || f.request>1)return;
 for(uint16_t i=0;i<6;i++)if(!valid54({1,i,f.state.v[i]}))return;
 if(f.state.flags>127 || f.state.level!=f.level)return;
 portENTER_CRITICAL(&lock52); inbox=f;arrival=millis();pending=true;portEXIT_CRITICAL(&lock52);
}
void setup(){
 pinMode(linkLed,OUTPUT);digitalWrite(linkLed,LOW);Serial.begin(115200);
 WiFi.mode(WIFI_STA);WiFi.disconnect();delay(150);bootId=esp_random()|1;
 #if TANK
 beginBLE(); // No ESP-NOW handshake required.
 #endif
 esp_now_peer_info_t p={};memcpy(p.peer_addr,mac52,6);p.channel=1;
 ready=esp_wifi_set_channel(1,WIFI_SECOND_CHAN_NONE)==ESP_OK && esp_now_init()==ESP_OK && esp_now_register_recv_cb(rx52)==ESP_OK && esp_now_add_peer(&p)==ESP_OK;
 journal.log(1,level,bootId);
}
void diagnostics53(uint32_t now){
 static bool oldLink=false,oldRun=false;
 if(oldLink!=linked){oldLink=linked;if(!linked)++journal.downs;journal.log(linked?2:10,level,journal.downs);}
 if(oldRun!=request){oldRun=request;if(request){++journal.starts;++journal.hour.starts;}journal.log(request?3:4,level,journal.starts);}
 static uint32_t prev=0;
 if(now-prev>=15000){prev=now;Serial.printf("RAM free=%u min=%u largest=%u journal=%u events=%u faults=%u lost=%u hours=%u\n",unsigned(ESP.getFreeHeap()),unsigned(ESP.getMinFreeHeap()),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)),unsigned(sizeof(journal)),journal.normal.count,journal.faults.count,journal.normal.lost+journal.faults.lost,journal.hours.count);}
 if(dump53 && Serial.availableForWrite()>=90){
  if(dump53<=end53){Event53 e={};for(unsigned i=0;i<journal.normal.count;i++)if(journal.normal.at(i).id==dump53)e=journal.normal.at(i);for(unsigned i=0;i<journal.faults.count;i++)if(journal.faults.at(i).id==dump53)e=journal.faults.at(i);
   if(e.id)Serial.printf("E,%u,%u,%u,%u,%u\n",unsigned(e.id),unsigned(e.sec),e.code,e.level,unsigned(e.value));++dump53;
  }else{unsigned i=dump53-end53-1;if(i>=journal.hours.count){dump53=0;Serial.println("END");}else{auto r=journal.hours.at(i);Serial.printf("H,%u,%u,%u,%u,%u,%u\n",unsigned(r.sec),unsigned(r.samples),unsigned(r.sumLevel),unsigned(r.on),unsigned(r.offline),unsigned(r.starts));++dump53;}}
 }
 #if TANK
 static unsigned cursor=0;static uint32_t rotated=0;
 if(now-rotated>=500){rotated=now;unsigned n=journal.faults.count+journal.normal.count;
 if(n){cursor%=n;Event53 e=cursor<journal.faults.count?journal.faults.at(cursor):journal.normal.at(cursor-journal.faults.count);++cursor;
 uint8_t data[20];memcpy(data,&bootId,4);memcpy(data+4,&e,16);history53->setValue(data,20);}}
 #endif
}
void loop(){
 delay(5);
 #if TANK
 static bool waiting=false; static uint32_t since;
 if(advertiseAgain.exchange(false)){waiting=true;since=millis();}
 if(waiting && millis()-since>=350){waiting=false;BLEDevice::startAdvertising();}
 #endif
 portENTER_CRITICAL(&lock52);bool fresh=pending;Frame52 f=inbox;uint32_t at=arrival;pending=false;portEXIT_CRITICAL(&lock52);
 uint32_t now=millis();
 journal.advance(now);
 if(Serial.available()){
  int c=Serial.read();
  if(c=='?'){dump53=1;end53=journal.serial;}
  else if(c=='r'){halt53=dry53=noFlow53=full53=false;journal.log(5,level,0);}
  else if(c=='x'){halt53=true;journal.log(11,level,0);}
  #if TANK
  else if(c=='h'){full53=true;journal.log(12,level,0);}
  #else
  else if(c=='d'){dry53=true;journal.log(13,level,0);}
  else if(c=='f'){noFlow53=true;journal.log(14,level,0);}
  #endif
 }
 bool blocked=halt53||dry53||noFlow53||full53;
 if(!ready || now-lastAck>=3000)linked=false;
 if(ready && fresh && now-at<1000){
  if(peer.session!=f.session){linked=false;peer={};}
  if(!peer.seq || int32_t(f.seq-peer.seq)>0){
   peer=f;
   // Ignore duplicate echoes without renewing the timeout.
   if(f.echoSession==bootId && f.echoSeq && (!ack || int32_t(f.echoSeq-ack)>0) && seq-f.echoSeq<=2){
    ack=f.echoSeq;lastAck=at;linked=true;
   }
  }
 }
 uint16_t *v=state54.v;
 #if TANK
 if(!linked || target54!=peer.session || now-sent54>6000)cmd54={};
 if(linked){
  for(int i=3;i<6;i++)v[i]=peer.state.v[i];
  if(cmd54.tx && peer.state.tx==cmd54.tx && v[cmd54.channel]==cmd54.value){state54.tx=cmd54.tx;cmd54={};}
 }
 Cmd54 a;
 if(queue54 && xQueueReceive(queue54,&a,0)==pdTRUE && !cmd54.tx){
  if(a.channel<3){v[a.channel]=a.value;state54.tx=a.tx;if(!a.channel && a.value!=off54){level=a.value;liters54=22*level;}}
  else if(linked){cmd54=a;target54=peer.session;sent54=now;}
 }
 #else
 Cmd54 a=peer.cmd;
 if(fresh && f.seq==peer.seq && f.session==peer.session && now-at<1000 && linked && peer.echoSession==bootId && valid54(a) && a.channel>=3 && state54.tx!=a.tx){v[a.channel]=a.value;state54.tx=a.tx;}
 #endif
 state54.flags=(!linked?1:0)|fault54(v,TANK)|(blocked?64:0);
 #if TANK
 if(linked)state54.flags|=peer.state.flags&120;
 #else
 if(linked && (peer.state.flags&7))request=false;
 #endif
 blocked=state54.flags!=0;
 if(!linked || blocked || (!TANK && (!peer.request || peer.level>=100)))request=false;
 digitalWrite(linkLed,linked?HIGH:LOW);
 if(now-lastTx<1000){diagnostics53(now);return;}
 uint32_t elapsed54=now-lastTx;lastTx=now;
 #if TANK
 if(v[0]!=off54){
  liters54=volume54(liters54,linked && peer.request && !blocked?v[4]:0,v[2]==off54?0:v[2],elapsed54);
  level=uint32_t(liters54/22.f);
 }
 if(linked){
  if(level<=95)request=true;
  if(level>=100)request=false;
 }
 #else
 level=peer.level;request=linked && !(peer.state.flags&7) && peer.request && level<100;
 #endif
 if(blocked)request=false;
 if(++seq==0)++seq;
 state54.tick=uint16_t(seq);state54.level=level;
 Frame52 out={pairID,TANK,bootId,seq,peer.session,peer.seq,level,request,cmd54,state54};
 if(!ready || esp_now_send(mac52,(uint8_t*)&out,sizeof(out))!=ESP_OK){linked=false;request=false;digitalWrite(linkLed,LOW);}
 #if TANK
 if(!linked)state54.flags|=1;
 read54->setValue((uint8_t*)&state54,sizeof(state54));
 char buf[21];snprintf(buf,sizeof(buf),"%u,%d,%u,%d",unsigned(seq%100000),linked,unsigned(level),linked && peer.request);
 statusChar->setValue((uint8_t*)buf,strlen(buf));
 #endif
 diagnostics53(now);journal.sample(level,request,linked);
 Serial.printf("54 radio=%d link=%d tx=%u rx=%u ack=%u age=%u level=%u virtual=%d\n",ready,linked,unsigned(seq),unsigned(peer.seq),unsigned(ack),unsigned(now-lastAck),unsigned(level),request);
}
