// USB bench only. No motor or relay output.
#define TANK 0
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#if TANK
#include <BLEDevice.h>
#include <BLEServer.h>
constexpr int led=2,lit=HIGH;
BLECharacteristic *statusChar;
volatile bool restartAdv=false;
class ServerEvents: public BLEServerCallbacks {
 void onDisconnect(BLEServer*) override { restartAdv=true; }
};
void startBle(){
 BLEDevice::init("EAD-Tank48");
 auto server=BLEDevice::createServer();
 server->setCallbacks(new ServerEvents());
 auto service=server->createService("cac34800-88fa-4070-80c2-032edbd55a48");
 statusChar=service->createCharacteristic("cac34801-88fa-4070-80c2-032edbd55a48",BLECharacteristic::PROPERTY_READ);
 statusChar->setValue("0,0,0,0"); service->start();
 auto ad=BLEDevice::getAdvertising(); ad->addServiceUUID(service->getUUID()); ad->setScanResponse(true); ad->start();
}
#else
constexpr int led=7,lit=HIGH;
#endif
// One pair per test ID. Broadcast is not authenticated.
constexpr uint32_t testID=0x48EA2701;
struct Packet {uint32_t id,role,session,seq,echoSession,echoSeq,level,request;};
uint8_t broadcastMac[]={255,255,255,255,255,255};
portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
Packet inbox={},peer={};
bool pending=false;
#if ESP_IDF_VERSION_MAJOR >= 5
void receive48(const esp_now_recv_info_t*,const uint8_t *data,int n){
#else
void receive48(const uint8_t*,const uint8_t *data,int n){
#endif
 if(n!=sizeof(Packet))return;
 Packet p; memcpy(&p,data,n);
 if(p.id!=testID || p.role!=1-TANK || p.level>100 || p.request>1)return;
 portENTER_CRITICAL(&mux); inbox=p; pending=true; portEXIT_CRITICAL(&mux);
}
uint32_t bootId,seq=0,lastAck=0,ackSeq=0;
bool ready=false,request=false;
void setup(){
 pinMode(led,OUTPUT); digitalWrite(led,!lit); Serial.begin(115200);
 for(int i=0;i<3;i++){
  digitalWrite(led,lit); delay(350);
  digitalWrite(led,!lit); delay(350);
 }
 WiFi.mode(WIFI_STA); WiFi.disconnect();delay(150);
 bootId=esp_random()|1;
 esp_now_peer_info_t p={}; memcpy(p.peer_addr,broadcastMac,6); p.channel=1;
 ready=esp_wifi_set_channel(1,WIFI_SECOND_CHAN_NONE)==ESP_OK && esp_now_init()==ESP_OK && esp_now_register_recv_cb(receive48)==ESP_OK && esp_now_add_peer(&p)==ESP_OK;
 #if TANK
 startBle();
 #endif
}
void loop(){
 delay(10);
 static uint32_t sent=0;
 uint32_t now=millis();
 #if TANK
 if(restartAdv){restartAdv=false;BLEDevice::startAdvertising();}
 #endif
 static bool linked=false;
 bool pulse = ready ? (now%2000<250) : (now%400<200);
 digitalWrite(led,(linked || pulse)?lit:!lit);
 if(now-sent<1000)return;
 sent=now;
 portENTER_CRITICAL(&mux);bool fresh=pending;if(fresh)peer=inbox;pending=false;portEXIT_CRITICAL(&mux);
 if(fresh && peer.echoSession==bootId && peer.echoSeq!=ackSeq && seq-peer.echoSeq<=3){
  lastAck=now;ackSeq=peer.echoSeq;
 }
 linked=ready && ackSeq && now-lastAck<5000;
 #if TANK
 // Virtual tank, one step per second. Pump echoes its virtual state.
 static uint32_t level=94;
 if(linked){if(peer.request)level=level>=98?100:level+2;else if(level>0)--level;}
 if(level<=95)request=true;
 if(level>=100)request=false;
 #else
 uint32_t level=peer.level; request=linked && peer.request;
 #endif
 Packet out={testID,TANK,bootId,++seq,peer.session,peer.seq,level,request};
 int tx=ready ? (int)esp_now_send(broadcastMac,(uint8_t*)&out,sizeof(out)) : -1;
 Serial.printf("G7 radio=%d rx=%d ack=%lu tx=%d link=%d level=%u request=%d seq=%u\n",ready,fresh,(unsigned long)ackSeq,tx,linked,level,request,seq);
 #if TANK
 char buf[21]; snprintf(buf,sizeof(buf),"%u,%d,%u,%d",seq%100000,linked,level,linked && peer.request);
 statusChar->setValue((uint8_t*)buf,strlen(buf));
 #endif
}
