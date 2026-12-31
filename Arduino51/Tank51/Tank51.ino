// USB bench only. No relay or motor.
#include "Safety.h"
#include "TankLogic.h"
#include "TankBle.h"

void setup(){
  pinMode(led,OUTPUT);
  safeStop();
  Serial.begin(115200);
  startRadio();
  startBle();
}

void loop(){
  delay(5);
  checkLink();
  serviceBle();
  digitalWrite(led,linked ? HIGH : LOW);
  if(!heartbeatDue()) return;
  uint32_t level=updateTank();
  reportState(level);
  publishBle(level);
}
