#pragma once
#include "Protocol.h"
// Virtual level only, advanced once per heartbeat.
static uint32_t updateTank(){
  static uint32_t level=initialLevel;
  if(linked){
    if(peer.request) level=level>=98 ? 100 : level+2;
    else if(level) --level;
    if(level<=startLevel) request=true;
    if(level>=100) request=false;
  }
  return level;
}
