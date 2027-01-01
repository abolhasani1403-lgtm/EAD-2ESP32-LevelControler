#include "../Arduino54/Tank54/Journal53.h"
#include "../Arduino54/Tank54/Protocol54.h"
#include <cassert>
int main(){assert(valid54({1,4,300})&&!valid54({1,4,301})&&!valid54({0,0,1})&&!valid54({1,6,0}));assert(volume54(1320,30,8,60000)==1342);uint16_t v[]={94,0,8,1,30,1};assert(!fault54(v,false));v[3]=off54;assert(fault54(v,false)==8);Journal53 j; j.log(1,94,1);j.advance(604799000);assert(j.normal.count==1);j.advance(604800000);assert(!j.normal.count && !j.normal.lost);
for(int i=0;i<770;i++)j.log(2,94,i);assert(j.normal.lost==2 && j.normal.at(0).value==2);j.log(10,94,0);assert(j.faults.count==1);
Journal53 k;for(unsigned i=0;i<200;i++){k.sample(94,true,true);k.advance((i+1)*3600000U);}assert(k.hours.count==168 && k.hours.at(0).sec==33*3600 && !k.hours.lost);
}
