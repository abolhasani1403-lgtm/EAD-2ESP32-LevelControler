#include "../Arduino53/Tank53/Journal53.h"
#include <cassert>
int main(){Journal53 j; j.log(1,94,1);j.advance(604799000);assert(j.normal.count==1);j.advance(604800000);assert(!j.normal.count && !j.normal.lost);
for(int i=0;i<770;i++)j.log(2,94,i);assert(j.normal.lost==2 && j.normal.at(0).value==2);j.log(10,94,0);assert(j.faults.count==1);
Journal53 k;for(unsigned i=0;i<200;i++){k.sample(94,true,true);k.advance((i+1)*3600000U);}assert(k.hours.count==168 && k.hours.at(0).sec==33*3600 && !k.hours.lost);
}
