#pragma once
#include "Protocol.h"
// Virtual command only. No motor output.
static void updatePump(){
  request=linked && peer.request && peer.level<100;
}
