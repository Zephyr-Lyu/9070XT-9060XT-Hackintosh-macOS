"""Boot-only HDMI-D1080p60 preparation, before Metal/AGDC publication.

prepare(host, guard, cli_path) contract:
  host: command(args, timeout=..., live_stderr=...), verify_helper(name),
        log(text), now(), sleep(seconds).
  guard: the startup runner's deadline + no-user-session check.
The caller first verifies installed files/loaded704+Aux009/bootargs, claims the
boot once, creates n48m-off, and starts Aux009. No rollback or WS signal here.
The private CLI additionally enforces the held marker/session before each call.
"""
import hashlib
from pathlib import Path
import plistlib
import re

EDID_SHA = '879fe4517eea09e39583a451fff465680e82ecc26e961c63129e54f835d85d8e'
DEFAULT_CLI = Path('/usr/local/navi48/desktop/navi48test')
WHITELIST = {
    ('accel','ddcread','3','0'), ('accel','ddcread','3','1'),
    ('accel','dmubsend','pclk','otg2-on'), ('accel','dmubsend','phyd','enable'),
    ('accel','dmubsend','digd','setup'), ('accel','fbpublish','2'),
    *(('accel','disp2',op,'2') for op in ('status','timing','connect','plane','show','crc','fbhold')),
}

class Refused(RuntimeError):
    pass

def require(ok, reason):
    if not ok:
        raise Refused('HDMI1080: ' + reason)

def exactly(pattern, text, reason):
    matches = re.findall(pattern, text, re.M)
    require(len(matches)==1, reason)
    return matches[0]

def registry(host, cls, depth=2):
    out=host.command(['/usr/sbin/ioreg','-a','-r','-c',cls,'-d',str(depth),'-l'], timeout=10)
    # ioreg exits successfully with no stdout when the class has no matches.
    # host.command has already checked exit status; command failures and
    # nonempty malformed plist output must still propagate as failures.
    if isinstance(out,(str,bytes)) and not out.strip():
        return []
    try:
        value=plistlib.loads(out.encode() if isinstance(out,str) else out)
    except Exception as e:
        raise Refused('HDMI1080: invalid registry plist for '+cls) from e
    require(isinstance(value,list) and all(isinstance(x,dict) for x in value),'registry shape '+cls)
    return value

def edid_valid(data, base=False):
    require(isinstance(data,bytes) and len(data)==128 and sum(data)%256==0,'EDID length/checksum')
    if base:
        require(data[:8]==b'\x00\xff\xff\xff\xff\xff\xff\x00','EDID base header')
        require(hashlib.sha256(data).hexdigest()==EDID_SHA,'target is not the pinned GB-2717FF HDMI monitor')
        require(data[126]==1,'target EDID extension count changed')
    return data

def parse_edid(text, block):
    exactly(r'^accel ddcread: line 3 block '+str(block)+r'$',text,'EDID command identity')
    exactly(r'^\s*status\s*: 0 \(OK\)\s*$',text,'EDID status')
    rows=re.findall(r'^\s*([0-9a-f]{3}):((?: [0-9a-f]{2}){16})\s*$',text,re.M)
    require([int(off,16) for off,_ in rows]==list(range(0,128,16)),'EDID byte rows missing/duplicate')
    data=bytes.fromhex(' '.join(values for _,values in rows))
    return edid_valid(data,base=block==0)

def clean_output(text):
    # Avoid generic "refused"/"rollback" words appearing in explanatory success text.
    require(not re.search(r'FAILED \(|REFUSED:|\*\*\* (?:DP DISTURBED|VM FAULT|NOT COUNTING)|treat the DP as unchecked|STOP:|ABORT:|stopped / refused at|wait timed out at|not compared \(a status3 read failed\)',text),'CLI reported a failure or incomplete DP check')

def dp_watch(text):
    exactly(r'^\s*DP plane watch \([^\n]+\): all 15 registers unchanged \(row 14 is the kext\x27s rule\)\s*$',text,'complete DP watch missing')

def status_valid(text, after=False):
    exactly(r'^accel disp2 status \(instance 2: OTG2 / DIG3\): status 0 \(OK\)$',text,'instance2 status missing')
    exactly(r'^\s*DP side: OTG0 COUNTING \(frames \d+ -> \d+ in 50 ms\) ; DIG1_DIG_BE_CNTL (?:0x[0-9a-f]+|0+)\s*$',text,'primary DP is not counting')
    if not after:
        require('plane is HELD' not in text,'existing held HDMI plane')
    else:
        exactly(r'^\s*OTG2 COUNTING \(frames \d+ -> \d+ in 50 ms\), master 1 ; DPG2 off ; DIG3 FE ON, source OTG2, mode 2, FIFO on, FIFO error 0 ; BE mode 2, clock 1, enable 1, FE source 0x8 ; mapper link 3 ; OTG2 PHYPLL source 3\s*$',text,'HDMI timing/link status rejected')

def plane_health(text, held=False):
    exactly(r'^\s*HUBP2_DCHUBP_CNTL\s*: (?:0x[0-9a-f]+|0+)\s+underflow\(30:28\) 0\s+SEG_ALLOC_ERR 0\s+TIMEOUT\(23:20\) (?:0|0x0)\s+BLANK_EN 0\s+NO_OUTSTANDING_REQ [01]\s+VTG_SEL 2\s*$',text,'HDMI HUBP health')
    exactly(r'^\s*ODM2_OPTC_INPUT_GLOBAL\s*: (?:0x[0-9a-f]+|0+)\s+underflow occurred\(10\) 0\s+occurred-current\(13\) [01]\s+\(stale (?:0|(?:0x[0-9a-f]+|0+))\)\s*$',text,'HDMI ODM health')
    exactly(r'^\s*DCN_VM_FAULT_STATUS\s*: (?:0+|0x0+)\s*$',text,'display VM fault')
    early,a,b=exactly(r'^\s*EARLIEST_INUSE\s*: ((?:0x[0-9a-f]+|0+))\s+\(A ((?:0x[0-9a-f]+|0+)), B ((?:0x[0-9a-f]+|0+))\) -> = A\s*$',text,'HDMI front buffer A')
    require(int(early,16)==int(a,16)>0 and int(b,16)>0 and a!=b,'HDMI buffer address identity')
    exactly(r'^\s*FLIP_CONTROL\s*: (?:0x[0-9a-f]+|0+)\s+FLIP_PENDING 0\s*$',text,'pending HDMI flip')
    exactly(r'^\s*MPCC2_STATUS[^\n]+DIG3_FIFO_CTRL0 (?:0x[0-9a-f]+|0+) \(error 29:28 0\)\s*$',text,'HDMI FIFO errors')
    stage='6' if held else '3'
    exactly(r'^\s*plane\s*: stage '+stage+r' \([^\n]+\), latched buffer A, buffers kept\s*$',text,'HDMI plane state')

def crc_value(text):
    plane_health(text)
    rg,b=exactly(r'^\s*OTG2 CRC\s*: RG ((?:0x[0-9a-f]+|0+))\s+B ((?:0x[0-9a-f]+|0+))\s*$',text,'HDMI CRC missing')
    pair=(int(rg,16),int(b,16))
    require(any(pair),'all-zero HDMI pattern CRC')
    return pair

def published_valid(text):
    exactly(r'^accel fbpublish 2: status 0 \(OK:[^\n]+\)$',text,'framebuffer publication status')
    nub_id=exactly(r'^\s*nub registry entry ID\s*: ([1-9][0-9]*)\s+\(Navi48DisplayNub, Navi48DisplayIndex 1, attached to the GPU\x27s IOPCIDevice\)\s*$',text,'published secondary identity')
    exactly(r'^\s*mode\s*: 1920x1080, refresh 0x3c0000 \(16.16 = 60.000 Hz\), pixel clock 148500000 Hz, EDID 256 bytes\s*$',text,'published1080p60 geometry')
    exactly(r'^\s*aperture \(CPU\)\s*: (?:0x[0-9a-f]+|0+), 8294400 bytes \(BAR0 \+ buffer A\x27s offset\)\s+MC A (?:0x[0-9a-f]+|0+)\s+MC B (?:0x[0-9a-f]+|0+)\s*$',text,'published aperture length')
    exactly(r'^\s*EDID / registry / BAR0\s*: block 0 checksum 1, header 1, block 1 checksum 1 ; RDNA4FB EDID,DDC<line> present 1, block 0 equals it 1 ; aperture ok 1 ; DDC status 0\s*$',text,'publication EDID/aperture checks')
    exactly(r'^\s*live gates\s*: EARLIEST_INUSE (?:0x[0-9a-f]+|0+)\s+HUBP<inst>_DCHUBP_CNTL (?:0x[0-9a-f]+|0+)\s+FLIP_CONTROL (?:0x[0-9a-f]+|0+)\s+DCN_VM_FAULT_STATUS (?:0+|0x0+)\s+hold verdict (?:0+|0x0+) \(0 = buffer A is the front buffer, healthy\)\s*$',text,'publication live gates')
    return int(nub_id)

def secondary_matches(nubs, fbs, nub_id, primary_id):
    if len(nubs)!=1 or len(fbs)!=2: return False
    nub=nubs[0]
    if nub.get('IORegistryEntryID')!=nub_id or nub.get('Navi48DisplayIndex')!=1: return False
    children=[x for x in nub.get('IORegistryEntryChildren',[]) if x.get('IOObjectClass')=='Navi48Framebuffer']
    if len(children)!=1: return False
    secondary_id=children[0].get('IORegistryEntryID')
    if type(secondary_id)!=int or secondary_id<=0 or secondary_id==primary_id: return False
    return {x.get('IORegistryEntryID') for x in fbs}=={primary_id,secondary_id} and sum(x.get('IOObjectClass')=='Navi48Framebuffer' for x in fbs)==1

def prepare(host, guard, cli_path=DEFAULT_CLI):
    cli=Path(cli_path)
    require(cli.is_absolute(),'CLI path must be absolute')
    guard()
    for cls in ('Navi48MetalNub','Navi48Accelerator','Navi48DisplayNub','Navi48Framebuffer'):
        require(registry(host,cls)==[], 'existing GPU/display object before HDMI preparation: '+cls)
    agdc=registry(host,'AppleGraphicsDeviceControl')
    require(not any(x.get('IORegistryEntryName')=='Navi48AGDC' for x in agdc),'existing native AGDC before HDMI preparation')
    fbs=registry(host,'IOFramebuffer')
    require(len(fbs)==1 and fbs[0].get('IOObjectClass') in ('RDNA4FB','AMDRDNA4FB'),'exactly one known primary framebuffer required')
    primary_id=fbs[0].get('IORegistryEntryID')
    require(type(primary_id)==int and primary_id>0,'primary framebuffer identity')
    cached=edid_valid(fbs[0].get('EDID,DDC3'),base=True)
    def call(*args):
        require(args in WHITELIST,'command outside1080p HDMI allowlist')
        guard(); host.verify_helper('navi48test'); guard()
        host.log('HDMI1080 '+ ' '.join(args))
        out=host.command([str(cli),*args],timeout=20,live_stderr=True)
        host.log(out); clean_output(out)
        return out
    first=parse_edid(call('accel','ddcread','3','0'),0)
    require(first==cached,'fresh EDID differs from cached target')
    parse_edid(call('accel','ddcread','3','1'),1)
    status_valid(call('accel','disp2','status','2'))
    for args in (('accel','dmubsend','pclk','otg2-on'),('accel','disp2','timing','2'),
                 ('accel','dmubsend','phyd','enable'),('accel','dmubsend','digd','setup'),
                 ('accel','disp2','connect','2'),('accel','disp2','plane','2'),('accel','disp2','show','2')):
        out=call(*args);dp_watch(out)
        if args[1]=='dmubsend':
            exactly(r'^\s*status\s*: 0 \(OK\)\s*$',out,'DMUB template status')
            exactly(r'^\s*command sent\s*: yes \(WPTR moved\)\s*$',out,'DMUB command not sent')
            require('reached the new WPTR' in out,'DMUB completion missing')
        else:
            exactly(r'^accel disp2 '+args[2]+r' 2: status 0 \(OK\)$',out,'display operation status')
    status_valid(call('accel','disp2','status','2'),after=True)
    # CRC sampling programs OTG2 CRC registers; this is an intentional diagnostic
    # part of preparing the requested secondary output, not a passive read.
    crcs=[]
    for _ in range(2):
        out=call('accel','disp2','crc','2');dp_watch(out)
        exactly(r'^accel disp2 crc 2: status 0 \(OK\)$',out,'CRC operation status')
        crcs.append(crc_value(out))
    require(crcs[0]==crcs[1],'secondary pattern CRC changed before hold')
    held=call('accel','disp2','fbhold','2');dp_watch(held)
    exactly(r'^accel disp2 fbhold 2: status 0 \(OK\)$',held,'hold status')
    plane_health(held,held=True)
    nub_id=published_valid(call('accel','fbpublish','2'))
    until=host.now()+8
    while True:
        guard()
        nubs=registry(host,'Navi48DisplayNub')
        fbs=registry(host,'IOFramebuffer')
        if secondary_matches(nubs,fbs,nub_id,primary_id): break
        require(host.now()<until,'secondary framebuffer did not register within8seconds')
        host.sleep(0.5)
    result={'target':'GB-2717FF','instance':2,'display_index':1,'width':1920,'height':1080,'refresh_hz':60,
            'nub_id':nub_id,'primary_framebuffer_id':primary_id,'framebuffers':2,'crc':list(crcs[0]),'edid_sha256':EDID_SHA}
    host.log('HDMI1080 prepared; one secondary framebuffer registered before Metal publication')
    return result
