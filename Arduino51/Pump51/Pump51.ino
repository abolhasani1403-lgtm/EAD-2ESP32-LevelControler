// USB bench only. No relay or motor.
#include "Safety.h"
#include "PumpLogic.h"

void setup(){
  pinMode(led,OUTPUT);
  safeStop();
  Serial.begin(115200);
  startRadio();
}

void loop(){
  delay(5);
  checkLink();
  updatePump();
  digitalWrite(led,linked ? HIGH : LOW);
  if(!heartbeatDue()) return;
  reportState(peer.level);
}
