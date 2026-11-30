#pragma once
#include "navi48_scdc_trial.h"
#include "navi48_dispread_flow.h"
namespace n48scdc {
// Adapter for the existing bounded DC_I2C engine. Deliberately no exported selector.
// Owner must serialize the *whole* Trial, not just individual transfers, and hold
// a monitor-generation/blanked-source/primary-state lease until restore completes.
template<class Engine,class Lease> class Transport {
    Engine &e;Lease &lease;
public:
    Transport(Engine &engine,Lease &owner):e(engine),lease(owner){}
    bool guard(){return lease.valid();}
    bool read(unsigned line,uint8_t offset,uint8_t &value){
        if(line!=3 || !guard())return false;
        auto r=n48dr::scdc_read(e,line,offset,1);
        if(r.status!=N48DR_OK || !r.released || !guard())return false;
        value=r.data[0];return true;
    }
    bool write(unsigned line,uint8_t offset,uint8_t value){
        if(!guard())return false;
        n48dr_plan p;
        if(write_plan(line,offset,value,&p)!=N48DR_OK)return false;
        // Existing engine writes fifo exactly as planned. No reply data requested.
        auto r=n48dr::i2c_xfer(e,line,p,0);
        return r.status==N48DR_OK && r.released && guard();
    }
};
}
