#pragma once
#include "Protocol.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>

static uint8_t broadcastMac[]={255,255,255,255,255,255};
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static Packet inbox{};
static bool pending;
static uint32_t arrived;

#if ESP_IDF_VERSION_MAJOR >= 5
static void receivePacket(const esp_now_recv_info_t*, const uint8_t *data, int n){
#else
static void receivePacket(const uint8_t*, const uint8_t *data, int n){
#endif
  if(n!=sizeof(Packet)) return;
  Packet p;
  memcpy(&p,data,n);
  if(p.id!=testID || p.role!=1-boardRole || !p.session || !p.seq) return;
  portENTER_CRITICAL(&mux);
  inbox=p;
  arrived=millis();
  pending=true;
  portEXIT_CRITICAL(&mux);
}

static bool takePacket(Packet &p, uint32_t &at){
  portENTER_CRITICAL(&mux);
  bool fresh=pending;
  p=inbox;
  at=arrived;
  pending=false;
  portEXIT_CRITICAL(&mux);
  return fresh;
}

static void startRadio(){
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(150);
  bootId=esp_random()|1;
  esp_now_peer_info_t p={};
  memcpy(p.peer_addr,broadcastMac,6);
  p.channel=channelNumber;
  ready=esp_wifi_set_channel(channelNumber,WIFI_SECOND_CHAN_NONE)==ESP_OK &&
        esp_now_init()==ESP_OK && esp_now_register_recv_cb(receivePacket)==ESP_OK &&
        esp_now_add_peer(&p)==ESP_OK;
}

static bool sendPacket(uint32_t level){
  Packet out={testID,boardRole,bootId,++seq,peer.session,peer.seq,level,request};
  return ready && esp_now_send(broadcastMac,(uint8_t*)&out,sizeof(out))==ESP_OK;
}
