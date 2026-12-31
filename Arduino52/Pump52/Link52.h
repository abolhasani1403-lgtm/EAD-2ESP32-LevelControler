// USB bench only. Unauthenticated broadcast. No actuator outputs.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#if TANK
#include <BLEDevice.h>
#include <BLEServer.h>
#include <atomic>
BLECharacteristic *statusChar;
std::atomic<bool> advertiseAgain(false);
class Events52: public BLEServerCallbacks {
 void onDisconnect(BLEServer*) override { advertiseAgain.store(true); }
};
void beginBLE(){
 BLEDevice::init("EAD-Tank48");
 auto server=BLEDevice::createServer(); server->setCallbacks(new Events52());
 auto service=server->createService("cac34800-88fa-4070-80c2-032edbd55a48");
 statusChar=service->createCharacteristic("cac34801-88fa-4070-80c2-032edbd55a48",BLECharacteristic::PROPERTY_READ);
 statusChar->setValue("0,0,94,0"); service->start();
 auto ad=BLEDevice::getAdvertising(); ad->addServiceUUID(service->getUUID()); ad->setScanResponse(true); ad->start();
}
#endif
constexpr int linkLed=TANK?2:7;
constexpr uint32_t pairID=0x48EA2701;
struct Frame52 { uint32_t id,role,session,seq,echoSession,echoSeq,level,request; };
static_assert(sizeof(Frame52)==32,"wire format");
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
 if(!linked)request=false;
 digitalWrite(linkLed,linked?HIGH:LOW);
 if(now-lastTx<1000)return;
 lastTx=now;
 #if TANK
 if(linked){
  if(peer.request)level=level>=98?100:level+2;else if(level)--level;
  if(level<=95)request=true;
  if(level>=100)request=false;
 }
 #else
 level=peer.level;request=linked && peer.request && level<100;
 #endif
 if(++seq==0)++seq;
 Frame52 out={pairID,TANK,bootId,seq,peer.session,peer.seq,level,request};
 if(!ready || esp_now_send(mac52,(uint8_t*)&out,sizeof(out))!=ESP_OK){linked=false;request=false;digitalWrite(linkLed,LOW);}
 #if TANK
 char buf[21];snprintf(buf,sizeof(buf),"%u,%d,%u,%d",unsigned(seq%100000),linked,unsigned(level),linked && peer.request);
 statusChar->setValue((uint8_t*)buf,strlen(buf));
 #endif
 Serial.printf("52 radio=%d link=%d tx=%u rx=%u ack=%u age=%u level=%u virtual=%d\n",ready,linked,unsigned(seq),unsigned(peer.seq),unsigned(ack),unsigned(now-lastAck),unsigned(level),request);
}
