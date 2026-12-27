#include "display_identity.h"
#include "Navi48DisplayOps.h"
#include <cassert>
#include <cstring>
static void init(uint8_t *p, unsigned model, unsigned input) {
    memset(p,0,256); memset(p+1,255,6);p[8]=1;p[10]=model;p[12]=1;p[20]=input;p[126]=1;p[145]=88;
    for(int i=0;i<127;i++)p[127]-=p[i];
}
int main(){
    uint8_t main[256],a[256],b[256],again[256];
    static_assert(N48_DISPA_INDEX==2 && N48_DISP_INDEX==1,"display IDs, not array offsets");
    for(unsigned different=0;different<4;different++) for(unsigned first=1;first<=2;first++){
        init(main,different==1,165);
        init(a,different==2,162);init(b,different==3,165);
        memcpy(again,b,256);
        if(first==1){
            n48identity::distinct(main,a,1);
            n48identity::distinct(main,b,2,n48identity::key(a));
        } else {
            n48identity::distinct(main,b,2);
            n48identity::distinct(main,a,1,n48identity::key(b));
        }
        n48identity::distinct(main,again,2,n48identity::key(a));
        assert(!memcmp(b,again,256));
        assert(n48identity::valid(a)&&n48identity::valid(b)&&a[145]==88&&b[145]==88);
        assert(memcmp(main+8,a+8,8)&&memcmp(main+8,b+8,8)&&memcmp(a+8,b+8,8));
    }
}
