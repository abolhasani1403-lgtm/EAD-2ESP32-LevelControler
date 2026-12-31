#pragma once
#include "Radio.h"
static unsigned good;
static uint32_t lastAck, remoteSession, rxSeq;

static void safeStop(){
  linked=false;
  request=false;
  good=0;
  digitalWrite(led,LOW);
}

static void checkLink(){
  if(!ready || millis()-lastAck>=timeoutMs) safeStop();
  Packet q;
  uint32_t at;
  if(!takePacket(q,at) || !ready) return;
  if(remoteSession!=q.session){
    safeStop();
    remoteSession=q.session;
    rxSeq=0;
    peer={};
  }
  if(q.level>100 || q.request>1 || millis()-at>=maxPacketAgeMs){
    safeStop();
    return;
  }
  if(q.seq<=rxSeq) return;
  rxSeq=q.seq;
  peer=q;
  if(q.echoSession!=bootId || q.echoSeq<=ackSeq || q.echoSeq>seq || seq-q.echoSeq>1){
    safeStop();
    return;
  }
  if(at-lastAck>recoveryGapMs) safeStop();
  ackSeq=q.echoSeq;
  lastAck=at;
  if(good<requiredAcks) ++good;
  linked=good>=requiredAcks;
}

static bool heartbeatDue(){
  static uint32_t sent=0;
  uint32_t now=millis();
  if(now-sent<heartbeatMs) return false;
  sent=now;
  return true;
}

static void reportState(uint32_t level){
  if(!sendPacket(level)) safeStop();
  Serial.printf("%s radio=%d ACK=%lu level=%lu virtual=%d\n",
    linked?"OK":"F01 SAFE",ready,(unsigned long)ackSeq,(unsigned long)level,request);
}
