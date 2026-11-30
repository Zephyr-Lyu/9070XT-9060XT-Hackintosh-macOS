// VCN60-BEGIN
#pragma once
#include <stdint.h>
namespace n48vcn60 {
// Stable evidence ABI. IDs are appended, never renumbered. Raw is the observed
// register/field (or the documented bit mask for a compound software owner).
enum Id : uint32_t {
 None=0,
 Token=1,
 Device=2,
 MemoryToken=3,
 Ppsmc=4,
 Uclk=5,
 MemoryPhase=6,
 MemoryFault=7,
 Capability=8,
 MemoryOwner=9,
 DalOwner=10,
 SharedDevice=11,
 SharedToken=12,
 SharedGeneration=13,
 SharedEpoch=14,
 SharedHeld=15,
 SharedFault=16,
 DisplayToken=17,
 DisplayBusy=18,
 DmBusy=19,
 Ring=20,
 RingWptr=21,
 RingRptr=22,
 RingIdle=23,
 MainOwner=24,
 PresentationIdentity=25,
 PresentationEpoch=26,
 PresentationRequest=27,
 SecondaryLease=28,
 SecondaryIdentity=29,
 SecondaryBuffers=30,
 SecondarySlots=31,
 SecondaryLink=32,
 NativeGate=33,
 DalGate=34,
 DalStopped=35,
 Serial=36,
 Transition=37,
 ReadBounds=38,
 DeadRead=39,
 ReaderValid=40,
 Pll=41,
 DispDfs=42,
 DppDfs=43,
 Dentist=44,
 Dpref=45,
 Dcf=46,
 Dtb=47,
 Enable=48,
 DtoDb=49,
 Dto0=50,
 Dto1=51,
 Dto2=52,
 Dto3=53,
 Decode=54,
 Vco=55,
 DispClock=56,
 DppClock=57,
 DentistAgree=58,
 DentistDone=59,
 ClockState=60,
 KnownMask=61,
 HeldEnable=62,
 HeldDto0=63,
 HeldDto1=64,
 HeldDto2=65,
 HeldDto3=66,
 HeldDcf=67,
 Plan=68,
 Layout=69,
 Det0=70,
 Det1=71,
 Det2=72,
 Det3=73,
 Pipe1DtoRatio=74,
 PixelPhase=75,
 PixelModulo=76,
 StrictOrdinary=77,
 StrictClose=78,
 ReaderDrain=79,
 NoSendProof=80,
 SendInterlock=81,
 Pipe1Restore=82,
 WatchdogIdentity=83,
 FrameSample=84,
 Prepare=85,
 WorkerDeadline=86,
 EmergencyRetained=87,
 MainTrialBusy=88,
 MainHoldAlive=89,
 MainWatchAlive=90,
 MainLaunching=91,
 MainTrialPhase=92,
 MainForward=93,
 MainOperation=94,
 MainCachedOp=95,
 MainCachedRc=96,
 MainCachedResult=97,
 MainLive=98,
 MainMoving=99,
 MainLeaseTaken=100,
 MainAbort=101,
 MainRate=102,
 MainReturn=103,
 MainHardwareReturn=104,
 MainPrepared=105,
 MainFailed=106,
 MainReturning=107,
 MainDesktopScanOpen=108,
 MainDesktopHdmiOpen=109,
 MainDesktopProviderOpen=110,
 MainClockState=111,
 MainClockFault=112,
 MainLeaseToken=113,
 MainTrialToken=114,
 MainGeneration=115,
 MainEpoch=116,
 MainScanGeneration=117,
 MainHoldGeneration=118,
 MainScanToken=119,
 MainClosing=120,
 MainHeld=121,
 MainPairLive=122,
 MainPrivateTable=123,
 MainPresentationLease=124,
 MainDalLease=125,
 PresentationSession=126,
 PresentationScanOwner=127,
 PresentationProducerSession=128,
 PresentationSlot=129,
 PresentationTokenSession=130,
 PresentationGeneration=131,
 PresentationEpochZero=132,
 PresentationRequestZero=133,
 PresentationProducerToken=134,
 PresentationFault=135,
 PresentationFramebuffer=136,
 PresentationAcquired=137,
 PresentationReleased=138,
 SecondaryAcquired=139,
 SecondaryRevoked=140,
 SecondaryRestoring=141,
 SecondaryGeneration=142,
 SecondaryInstance=143,
 SecondarySession=144,
 NativeSlot=145,
 NativeSession=146,
 NativeOpen=147,
 NativeId=148,
 NativeHello=149,
 NativeWs=150,
 NativeClosing=151,
 NativeProvider=152,
 NativeScanOwner=153,
 NativeAttached=154,
 NativeRetained=155,
 NativeEpoch=156,
 NativeTokenSession=157,
 NativeGeneration=158,
 NativeRequest=159,
 NativePhase=160,
 NativeFault=161,
 NativeRecheck=162,
 SecondaryBufA=163,
 SecondaryBufB=164,
 SecondaryWidth=165,
 SecondaryHeight=166,
 SecondaryPitch=167,
 SecondaryStage=168,
 SecondaryMcA=169,
 SecondaryMcB=170,
 SecondaryPinned=171,
 SecondarySlot0Used=172,
 SecondarySlot0Mc=173,
 SecondarySlot0Bytes=174,
 SecondarySlot1Used=175,
 SecondarySlot1Mc=176,
 SecondarySlot1Bytes=177,
 SecondarySlot2Used=178,
 SecondarySlot2Mc=179,
 SecondarySlot2Bytes=180,
 SecondaryLayout=181,
 SecondaryRateBusy=182,
 SecondaryResizing=183,
 SecondaryLiveSeq=184,
 SecondaryUp=185,
 SecondaryLinkLive=186,
 SecondaryRateMode=187,
 PlanDcf750=188,
 PlanOwners=189,
 PlanMain=190,
 PlanNoSecondary=191,
 PlanHdmi=192,
 PlanRequired1=193,
 PlanRequired2=194,
 SecondaryGateOwner=195,
 SecondaryGateWord=196,
 SecondaryToken=197,
 ProducerSession=198,
 ProducerGeneration=199,
 ProducerEpoch=200,
 SecondaryContender=201,
 CapabilityCurrent=202,
 PrepareMode=203,
 PrepareWindow=204,
 PrepareEpoch=205,
 PrepareGeneration=206,
 PrepareCapability=207,
 PrepareStrict=208,
 PreparePolicy=209,
 PrepareDisplay=210,
 PrepareReader=211,
 PrepareHealth=212,
 AdmissionRefused=213,
 StrictHealth=214,
};
struct Failure { uint32_t id=0,raw=0; };
inline bool check(bool ok,Id id,uint32_t raw,Failure&f) {
 if(!ok&&!f.id)f={uint32_t(id),raw};return ok;
}
inline uint64_t packed(Failure f){return uint64_t(f.id)|(uint64_t(f.raw)<<32);}
inline Failure unpack(uint64_t v){return {uint32_t(v),uint32_t(v>>32)};}
inline const char*name(uint32_t id){switch(id){
 case None:return "None";
 case Token:return "Token";
 case Device:return "Device";
 case MemoryToken:return "MemoryToken";
 case Ppsmc:return "Ppsmc";
 case Uclk:return "Uclk";
 case MemoryPhase:return "MemoryPhase";
 case MemoryFault:return "MemoryFault";
 case Capability:return "Capability";
 case MemoryOwner:return "MemoryOwner";
 case DalOwner:return "DalOwner";
 case SharedDevice:return "SharedDevice";
 case SharedToken:return "SharedToken";
 case SharedGeneration:return "SharedGeneration";
 case SharedEpoch:return "SharedEpoch";
 case SharedHeld:return "SharedHeld";
 case SharedFault:return "SharedFault";
 case DisplayToken:return "DisplayToken";
 case DisplayBusy:return "DisplayBusy";
 case DmBusy:return "DmBusy";
 case Ring:return "Ring";
 case RingWptr:return "RingWptr";
 case RingRptr:return "RingRptr";
 case RingIdle:return "RingIdle";
 case MainOwner:return "MainOwner";
 case PresentationIdentity:return "PresentationIdentity";
 case PresentationEpoch:return "PresentationEpoch";
 case PresentationRequest:return "PresentationRequest";
 case SecondaryLease:return "SecondaryLease";
 case SecondaryIdentity:return "SecondaryIdentity";
 case SecondaryBuffers:return "SecondaryBuffers";
 case SecondarySlots:return "SecondarySlots";
 case SecondaryLink:return "SecondaryLink";
 case NativeGate:return "NativeGate";
 case DalGate:return "DalGate";
 case DalStopped:return "DalStopped";
 case Serial:return "Serial";
 case Transition:return "Transition";
 case ReadBounds:return "ReadBounds";
 case DeadRead:return "DeadRead";
 case ReaderValid:return "ReaderValid";
 case Pll:return "Pll";
 case DispDfs:return "DispDfs";
 case DppDfs:return "DppDfs";
 case Dentist:return "Dentist";
 case Dpref:return "Dpref";
 case Dcf:return "Dcf";
 case Dtb:return "Dtb";
 case Enable:return "Enable";
 case DtoDb:return "DtoDb";
 case Dto0:return "Dto0";
 case Dto1:return "Dto1";
 case Dto2:return "Dto2";
 case Dto3:return "Dto3";
 case Decode:return "Decode";
 case Vco:return "Vco";
 case DispClock:return "DispClock";
 case DppClock:return "DppClock";
 case DentistAgree:return "DentistAgree";
 case DentistDone:return "DentistDone";
 case ClockState:return "ClockState";
 case KnownMask:return "KnownMask";
 case HeldEnable:return "HeldEnable";
 case HeldDto0:return "HeldDto0";
 case HeldDto1:return "HeldDto1";
 case HeldDto2:return "HeldDto2";
 case HeldDto3:return "HeldDto3";
 case HeldDcf:return "HeldDcf";
 case Plan:return "Plan";
 case Layout:return "Layout";
 case Det0:return "Det0";
 case Det1:return "Det1";
 case Det2:return "Det2";
 case Det3:return "Det3";
 case Pipe1DtoRatio:return "Pipe1DtoRatio";
 case PixelPhase:return "PixelPhase";
 case PixelModulo:return "PixelModulo";
 case StrictOrdinary:return "StrictOrdinary";
 case StrictClose:return "StrictClose";
 case ReaderDrain:return "ReaderDrain";
 case NoSendProof:return "NoSendProof";
 case SendInterlock:return "SendInterlock";
 case Pipe1Restore:return "Pipe1Restore";
 case WatchdogIdentity:return "WatchdogIdentity";
 case FrameSample:return "FrameSample";
 case Prepare:return "Prepare";
 case WorkerDeadline:return "WorkerDeadline";
 case EmergencyRetained:return "EmergencyRetained";
 case MainTrialBusy:return "MainTrialBusy";
 case MainHoldAlive:return "MainHoldAlive";
 case MainWatchAlive:return "MainWatchAlive";
 case MainLaunching:return "MainLaunching";
 case MainTrialPhase:return "MainTrialPhase";
 case MainForward:return "MainForward";
 case MainOperation:return "MainOperation";
 case MainCachedOp:return "MainCachedOp";
 case MainCachedRc:return "MainCachedRc";
 case MainCachedResult:return "MainCachedResult";
 case MainLive:return "MainLive";
 case MainMoving:return "MainMoving";
 case MainLeaseTaken:return "MainLeaseTaken";
 case MainAbort:return "MainAbort";
 case MainRate:return "MainRate";
 case MainReturn:return "MainReturn";
 case MainHardwareReturn:return "MainHardwareReturn";
 case MainPrepared:return "MainPrepared";
 case MainFailed:return "MainFailed";
 case MainReturning:return "MainReturning";
 case MainDesktopScanOpen:return "MainDesktopScanOpen";
 case MainDesktopHdmiOpen:return "MainDesktopHdmiOpen";
 case MainDesktopProviderOpen:return "MainDesktopProviderOpen";
 case MainClockState:return "MainClockState";
 case MainClockFault:return "MainClockFault";
 case MainLeaseToken:return "MainLeaseToken";
 case MainTrialToken:return "MainTrialToken";
 case MainGeneration:return "MainGeneration";
 case MainEpoch:return "MainEpoch";
 case MainScanGeneration:return "MainScanGeneration";
 case MainHoldGeneration:return "MainHoldGeneration";
 case MainScanToken:return "MainScanToken";
 case MainClosing:return "MainClosing";
 case MainHeld:return "MainHeld";
 case MainPairLive:return "MainPairLive";
 case MainPrivateTable:return "MainPrivateTable";
 case MainPresentationLease:return "MainPresentationLease";
 case MainDalLease:return "MainDalLease";
 case PresentationSession:return "PresentationSession";
 case PresentationScanOwner:return "PresentationScanOwner";
 case PresentationProducerSession:return "PresentationProducerSession";
 case PresentationSlot:return "PresentationSlot";
 case PresentationTokenSession:return "PresentationTokenSession";
 case PresentationGeneration:return "PresentationGeneration";
 case PresentationEpochZero:return "PresentationEpochZero";
 case PresentationRequestZero:return "PresentationRequestZero";
 case PresentationProducerToken:return "PresentationProducerToken";
 case PresentationFault:return "PresentationFault";
 case PresentationFramebuffer:return "PresentationFramebuffer";
 case PresentationAcquired:return "PresentationAcquired";
 case PresentationReleased:return "PresentationReleased";
 case SecondaryAcquired:return "SecondaryAcquired";
 case SecondaryRevoked:return "SecondaryRevoked";
 case SecondaryRestoring:return "SecondaryRestoring";
 case SecondaryGeneration:return "SecondaryGeneration";
 case SecondaryInstance:return "SecondaryInstance";
 case SecondarySession:return "SecondarySession";
 case NativeSlot:return "NativeSlot";
 case NativeSession:return "NativeSession";
 case NativeOpen:return "NativeOpen";
 case NativeId:return "NativeId";
 case NativeHello:return "NativeHello";
 case NativeWs:return "NativeWs";
 case NativeClosing:return "NativeClosing";
 case NativeProvider:return "NativeProvider";
 case NativeScanOwner:return "NativeScanOwner";
 case NativeAttached:return "NativeAttached";
 case NativeRetained:return "NativeRetained";
 case NativeEpoch:return "NativeEpoch";
 case NativeTokenSession:return "NativeTokenSession";
 case NativeGeneration:return "NativeGeneration";
 case NativeRequest:return "NativeRequest";
 case NativePhase:return "NativePhase";
 case NativeFault:return "NativeFault";
 case NativeRecheck:return "NativeRecheck";
 case SecondaryBufA:return "SecondaryBufA";
 case SecondaryBufB:return "SecondaryBufB";
 case SecondaryWidth:return "SecondaryWidth";
 case SecondaryHeight:return "SecondaryHeight";
 case SecondaryPitch:return "SecondaryPitch";
 case SecondaryStage:return "SecondaryStage";
 case SecondaryMcA:return "SecondaryMcA";
 case SecondaryMcB:return "SecondaryMcB";
 case SecondaryPinned:return "SecondaryPinned";
 case SecondarySlot0Used:return "SecondarySlot0Used";
 case SecondarySlot0Mc:return "SecondarySlot0Mc";
 case SecondarySlot0Bytes:return "SecondarySlot0Bytes";
 case SecondarySlot1Used:return "SecondarySlot1Used";
 case SecondarySlot1Mc:return "SecondarySlot1Mc";
 case SecondarySlot1Bytes:return "SecondarySlot1Bytes";
 case SecondarySlot2Used:return "SecondarySlot2Used";
 case SecondarySlot2Mc:return "SecondarySlot2Mc";
 case SecondarySlot2Bytes:return "SecondarySlot2Bytes";
 case SecondaryLayout:return "SecondaryLayout";
 case SecondaryRateBusy:return "SecondaryRateBusy";
 case SecondaryResizing:return "SecondaryResizing";
 case SecondaryLiveSeq:return "SecondaryLiveSeq";
 case SecondaryUp:return "SecondaryUp";
 case SecondaryLinkLive:return "SecondaryLinkLive";
 case SecondaryRateMode:return "SecondaryRateMode";
 case PlanDcf750:return "PlanDcf750";
 case PlanOwners:return "PlanOwners";
 case PlanMain:return "PlanMain";
 case PlanNoSecondary:return "PlanNoSecondary";
 case PlanHdmi:return "PlanHdmi";
 case PlanRequired1:return "PlanRequired1";
 case PlanRequired2:return "PlanRequired2";
 case SecondaryGateOwner:return "SecondaryGateOwner";
 case SecondaryGateWord:return "SecondaryGateWord";
 case SecondaryToken:return "SecondaryToken";
 case ProducerSession:return "ProducerSession";
 case ProducerGeneration:return "ProducerGeneration";
 case ProducerEpoch:return "ProducerEpoch";
 case SecondaryContender:return "SecondaryContender";
 case CapabilityCurrent:return "CapabilityCurrent";
 case PrepareMode:return "PrepareMode";
 case PrepareWindow:return "PrepareWindow";
 case PrepareEpoch:return "PrepareEpoch";
 case PrepareGeneration:return "PrepareGeneration";
 case PrepareCapability:return "PrepareCapability";
 case PrepareStrict:return "PrepareStrict";
 case PreparePolicy:return "PreparePolicy";
 case PrepareDisplay:return "PrepareDisplay";
 case PrepareReader:return "PrepareReader";
 case PrepareHealth:return "PrepareHealth";
 case AdmissionRefused:return "AdmissionRefused";
 case StrictHealth:return "StrictHealth";
}return "Unknown";}
// No constructors, locks, allocation, or MMIO in the cross-context handoff.
// gate: 0 permits a first send, 1 recheck/abandon excludes it, 2 possibly sent,
// 3 closed, 4 worker recheck. A failure and the first send contend on the SAME CAS word.
struct Probe {
 uint64_t first=0,last=0,strict=0;
 uint32_t active=0,gate=0,sent=0,requests=0,handled=0,rechecks=0,abort=0,stop=0,outcome=0;
 void note(Failure f){if(!f.id)return;uint64_t z=0;
  __atomic_compare_exchange_n(&first,&z,packed(f),false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
  __atomic_store_n(&last,packed(f),__ATOMIC_RELEASE);
 }
 void defer(Failure f){note(f);uint32_t z=0;
  if(!__atomic_compare_exchange_n(&gate,&z,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)&&z==4u)
   __atomic_compare_exchange_n(&gate,&z,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
  __atomic_add_fetch(&requests,1u,__ATOMIC_ACQ_REL);
 }
 bool pending()const{return __atomic_load_n(&requests,__ATOMIC_ACQUIRE)!=__atomic_load_n(&handled,__ATOMIC_ACQUIRE);}
 bool arm(){uint32_t z=0;return __atomic_compare_exchange_n(&gate,&z,2u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
 bool unsent()const{return !__atomic_load_n(&sent,__ATOMIC_ACQUIRE)&&__atomic_load_n(&gate,__ATOMIC_ACQUIRE)!=2u;}
};
constexpr uint32_t Samples=3,SpacingUs=100;
constexpr uint64_t DryUs=2000000;
}
// VCN60-END
