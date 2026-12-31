// BENCH ONLY. LED is a link indicator, NEVER connect a relay.
#define TANK 0
constexpr int led=7;
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
// One pair per test ID. Broadcast is not authenticated.
constexpr uint32_t testID=0x50EA2701;
struct Packet {uint32_t id,role,session,seq,echoSession,echoSeq,level,request;};
uint8_t broadcastMac[]={255,255,255,255,255,255};
portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
Packet inbox={},peer={};
bool pending=false; uint32_t arrived;
#if ESP_IDF_VERSION_MAJOR >= 5
void receive48(const esp_now_recv_info_t*,const uint8_t *data,int n){
#else
void receive48(const uint8_t*,const uint8_t *data,int n){
#endif
 if(n!=sizeof(Packet))return;
 Packet p; memcpy(&p,data,n);
 if(p.id!=testID || p.role!=1-TANK || !p.session || !p.seq)return;
 portENTER_CRITICAL(&mux); inbox=p; arrived=millis(); pending=true; portEXIT_CRITICAL(&mux);
}

uint32_t bootId,seq=0,lastAck=0,ackSeq=0,remote=0,rxSeq=0,sent=0;
bool ready=false,request=false,linked=false;
unsigned good=0;
void safeStop(){ linked=false; request=false; good=0; digitalWrite(led,LOW); }
void setup(){
 pinMode(led,OUTPUT); safeStop(); Serial.begin(115200);
 WiFi.mode(WIFI_STA); WiFi.disconnect();delay(150);
 bootId=esp_random()|1;
 esp_now_peer_info_t p={}; memcpy(p.peer_addr,broadcastMac,6); p.channel=1;
 ready=esp_wifi_set_channel(1,WIFI_SECOND_CHAN_NONE)==ESP_OK && esp_now_init()==ESP_OK && esp_now_register_recv_cb(receive48)==ESP_OK && esp_now_add_peer(&p)==ESP_OK;
}
void loop(){
 delay(5);
 uint32_t now=millis();
 if(!ready || now-lastAck>=3000) safeStop();
 Packet q; uint32_t at;
 portENTER_CRITICAL(&mux);bool fresh=pending;q=inbox;at=arrived;pending=false;portEXIT_CRITICAL(&mux);
 now=millis();
 if(fresh && ready){
  if(remote!=q.session){safeStop();remote=q.session;rxSeq=0;peer={};}
  if(q.level>100 || q.request>1 || now-at>=1000){safeStop();}
  else if(q.seq>rxSeq){
   rxSeq=q.seq;peer=q;
   if(q.echoSession==bootId && q.echoSeq>ackSeq && q.echoSeq<=seq && seq-q.echoSeq<=1){
    if(at-lastAck>1600) safeStop();
    ackSeq=q.echoSeq;lastAck=at;if(good<3)++good;linked=good>=3;
   }else safeStop();
  }
 }
 uint32_t level=peer.level;
 request=linked && peer.request && level<100;
 digitalWrite(led,linked?HIGH:LOW);
 if(now-sent<1000)return;
 sent=now;
 Packet out={testID,TANK,bootId,++seq,peer.session,peer.seq,level,request};
 if(!ready || esp_now_send(broadcastMac,(uint8_t*)&out,sizeof(out))!=ESP_OK)safeStop();
 Serial.printf("%s radio=%d ACK=%lu level=%lu virtual=%d\n",linked?"OK":"F01 SAFE",ready,(unsigned long)ackSeq,(unsigned long)level,request);
}
