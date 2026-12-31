#pragma once
#include "Protocol.h"
#include <BLEDevice.h>
#include <BLEServer.h>

BLECharacteristic *statusChar;
volatile bool restartAdv=false;
class ServerEvents: public BLEServerCallbacks {
 void onDisconnect(BLEServer*) override { restartAdv=true; }
};
void startBle(){
 BLEDevice::init("EAD-Tank50");
 auto server=BLEDevice::createServer();
 server->setCallbacks(new ServerEvents());
 auto service=server->createService("cac34800-88fa-4070-80c2-032edbd55a50");
 statusChar=service->createCharacteristic("cac34801-88fa-4070-80c2-032edbd55a50",BLECharacteristic::PROPERTY_READ);
 statusChar->setValue("0,0,0,0"); service->start();
 auto ad=BLEDevice::getAdvertising(); ad->addServiceUUID(service->getUUID()); ad->setScanResponse(true); ad->start();
}
static void serviceBle(){
  if(restartAdv){
    restartAdv=false;
    BLEDevice::startAdvertising();
  }
}
static void publishBle(uint32_t level){
 char buf[21];snprintf(buf,sizeof(buf),"%lu,%d,%lu,%d",(unsigned long)(ackSeq%100000),linked,(unsigned long)level,linked&&peer.request);
 statusChar->setValue((uint8_t*)buf,strlen(buf));
}
