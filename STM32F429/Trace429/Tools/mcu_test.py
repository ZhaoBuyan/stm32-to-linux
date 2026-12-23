"""Optional end-to-end F429 binary test. Install unicorn==2.1.4 separately.
Real kernel, ISR, queues, state machine, logger, AT client, HTTP server and OLED
renderer execute as ARM code. GPIO inputs, bus peers and terminal I/O are models.
"""
import argparse
import collections
import json
import struct
from replay import command
from cortex import ROOT, Cortex, TIM2, TIM5, SP, PC, LR, R0, R1, R2, R3

BASE = 0x1bfe000
LIMIT = 0x2000000
GPIOE_IN = 0x40021010
CORE_PERIPHERALS = {
    "HAL_SPI_Transmit","HAL_SPI_Receive","HAL_SPI_TransmitReceive",
    "HAL_I2C_Mem_Read","HAL_I2C_Mem_Write","HAL_I2C_IsDeviceReady",
    "light_sample","dht_read","HAL_UART_Transmit"
}


class Rig(Cortex):
    def __init__(self,board,storage=None):
        super().__init__(board)
        self.board=board
        self.storage=storage if storage is not None else bytearray(b"\xff"*(LIMIT-BASE))
        self.rx=[collections.deque() for _ in range(3)]
        self.debug=bytearray()
        self.request=bytearray()
        self.length=0
        self.service=False
        self.chip_id=0xef4019
        self.auth=None
        self.accel=(0,0,4096)
        self.light=130
        self.temp=230
        self.rh=550
        self.writes=0
        self.erases=0
        self.saw_imu=[]
        self.oled_frames=0
        self.rf=bytearray(64)
        self.rf[0x37]=0x92
        self.fifo=bytearray()
        self.op=None
        self.write_enabled=False
        self.offset=0
        for fn in CORE_PERIPHERALS:
            self.hook(fn,self.bus)

    def modem(self,data):
        if self.length:
            assert len(data)==self.length
            self.length=0
            self.request.extend(data)
            self.rx[2].extend(b"\r\nSEND OK\r\n")
            return
        assert data.startswith(b"AT") and data.endswith(b"\r\n"),data
        if data.startswith(b"AT+CIPSEND="):
            self.length=int(data.split(b",")[1])
            self.rx[2].extend(b"OK\r\n> ")
        else:
            if data==b"AT+CIPSERVER=1,80\r\n":
                self.service=True
            if data.startswith(b"AT+CIPCLOSE="):
                self.rx[2].extend(b"0,CLOSED\r\n")
            self.rx[2].extend(b"OK\r\n")

    def bus(self,cpu,pc,size,name):
        x,y,z,n=cpu.reg_read_batch([R0,R1,R2,R3])
        r=1
        if name=="HAL_SPI_Transmit":
            assert x==self.syms["hspi5"]
            self.flash_tx(bytes(self.bytes(y,z)))
            r=0
        elif name=="HAL_SPI_Receive":
            assert x==self.syms["hspi5"]
            self.put(y,self.flash_rx(z))
            r=0
        elif name=="HAL_SPI_TransmitReceive":
            assert x==self.syms["hspi1"] and n==2
            adr,val=self.bytes(y,2)
            self.put(z,bytes([0,self.reader(adr,val)]))
            r=0
        elif name=="HAL_I2C_Mem_Read":
            assert x==self.syms["hi2c1"] and y==0xd0
            ptr=self.u32(self.read(SP))
            if z==0x75:
                self.put(ptr,b"\x68")
            else:
                assert z==0x3b
                self.saw_imu.append(self.ms)
                self.put(ptr,struct.pack(">3h",*self.accel))
            r=0
        elif name=="HAL_I2C_Mem_Write":
            if x==self.syms["hi2c2"]:
                assert y in [0x78,0x7a] and z in [0,0x40]
                self.oled_frames+=z==0x40
            else:
                ptr=self.u32(self.read(SP))
                assert x==self.syms["hi2c1"] and y==0xd0
                if z==0x19:
                    assert self.bytes(ptr,4)==b"\x09\x03\x00\x10"
            r=0
        elif name=="HAL_I2C_IsDeviceReady":
            r=0
        elif name=="light_sample":
            r=self.light
        elif name=="dht_read":
            self.put(x,struct.pack("<h",self.temp))
            self.put(y,struct.pack("<h",self.rh))
        elif name=="HAL_UART_Transmit":
            data=self.bytes(y,z)
            if x==self.syms["huart1"]:
                self.debug.extend(data)
            elif x==self.syms["huart6"]:
                self.modem(data)
            else:
                raise ValueError("unexpected UART")
            r=0
        else:
            raise ValueError(name)
        self.write(R0,r)
        self.write(PC,self.read(LR))

    def move(self,dt):
        for _ in range(dt):
            self.tick()

    def screen(self):
        rows=self.bytes(self.syms["lines"],22*8)
        return [rows[i:i+22].split(b"\0")[0].decode() for i in range(0,len(rows),22)]

    def boot(self):
        self.run()
        assert self.u32("SystemCoreClock")==168000000
        assert self.u32(TIM2+0x28)==self.u32(TIM5+0x28)==83
        assert self.u32(TIM2+0x2c)==9999
        self.move(180)
        assert self.u32("uwTick")==180 and self.u32("xTickCount")==180
        assert self.u32("uxCurrentNumberOfTasks")==12
        assert self.u32("xMinimumEverFreeBytesRemaining")>=2048
        assert self.saw_imu and self.oled_frames>0
        assert b"Trace429 " in self.debug

    def flash_tx(self,b):
        if self.op==0x12:
            off=self.offset
            assert self.write_enabled and len(b)==256
            assert self.storage[off:off+256]==b"\xff"*256
            self.storage[off:off+256]=b
            self.write_enabled=False
            self.op=None
            self.writes+=1
            return
        self.op=b[0]
        if self.op in (0x13,0x12,0x21):
            assert len(b)==5
            off=int.from_bytes(b[1:],"big")-BASE
            assert 0<=off<=LIMIT-BASE-256 and off%256==0
            self.offset=off
            if self.op==0x21:
                assert off%4096==0 and self.write_enabled
                self.storage[off:off+4096]=b"\xff"*4096
                self.write_enabled=False
                self.erases+=1
        elif self.op==6:
            self.write_enabled=True
        else:
            assert self.op in (0x05,0x35,0x9f)

    def flash_rx(self,n):
        if self.op==0x9f:
            assert n==3
            return self.chip_id.to_bytes(3,"big")
        if self.op in (5,0x35):
            assert n==1
            return bytes([2 if self.op==5 and self.write_enabled else 0])
        assert self.op==0x13 and n==256
        return bytes(self.storage[self.offset:self.offset+n])

    @staticmethod
    def crc_a(data):
        crc=0x6363
        for byte in data:
            crc^=byte
            for _ in range(8):
                crc=(crc>>1)^(0x8408 if crc&1 else 0)
        return crc.to_bytes(2,"little")

    def reader(self,adr,value):
        r=(adr&0x7e)>>1
        if adr&0x80:
            if r==0x0a:
                return len(self.fifo)
            if r==0x09:
                return self.fifo.pop(0)
            return self.rf[r]
        self.rf[r]=value
        if r==0x0a and value&128:
            self.fifo.clear()
        elif r==0x09:
            self.fifo.append(value)
        elif r==0x0d and value&128:
            tx=bytes(self.fifo)
            self.fifo.clear()
            self.rf[4]=1
            if self.auth and tx==b"\x52":
                self.fifo.extend(b"\x04\0")
            elif self.auth and tx[0] in [0x93,0x95,0x97]:
                level=(tx[0]-0x93)//2
                uid=self.auth[level*3:]
                more=len(uid)>4
                sn=b"\x88"+uid[:3] if more else uid
                bcc=sn[0]^sn[1]^sn[2]^sn[3]
                if tx[1]==0x20:
                    self.fifo.extend(sn+bytes([bcc]))
                else:
                    assert tx[1]==0x70 and tx[2:7]==sn+bytes([bcc])
                    assert tx[7:]==self.crc_a(tx[:7])
                    sak=bytes([4 if more else 8])
                    self.fifo.extend(sak+self.crc_a(sak))
            elif tx[0]==0x50:
                assert tx[2:]==self.crc_a(tx[:2])
            if self.fifo:
                self.rf[4]=0x30
        return 0

    def tick(self):
        for queue,addr,number in zip(self.rx,[0x40011000,0x40004800,0x40011400],[37,39,71]):
            for _ in range(min(len(queue),9 if number!=39 else 1)):
                self.u32(addr+4,queue.popleft())
                self.u32(addr,0x20)
                self.enter(16+number)
                self.run()
                self.u32(addr,0)
        super().tick()

    def get(self,path):
        self.request.clear()
        b=("GET "+path+" HTTP/1.1\r\nHost: 192.168.4.1\r\n\r\n").encode()
        self.rx[2].extend(b"0,CONNECT\r\n+IPD,0,%d:"%len(b)+b)
        self.move(180)
        head,resp=bytes(self.request).split(b"\r\n\r\n",1)
        assert head.startswith(b"HTTP/1.0 200 OK"),(path,head)
        return json.loads(resp) if b"application/json" in head else resp

    def tap(self,uid,hold=175):
        self.auth=uid
        self.move(hold)
        self.auth=None
        self.move(430)

    def enroll(self,uid):
        self.u32(GPIOE_IN,0xffbf)
        self.move(1710)
        self.u32(GPIOE_IN,0xffff)
        self.move(80)
        self.tap(uid)


def nmea(body):
    acc=0
    for c in body.encode():
        acc^=c
    return ("$%s*%02X\r\n"%(body,acc)).encode()


ADMIN=b"0000"
BOX=b"ABCDXYZ"
GPS=nmea("GNRMC,121314,A,3113.8240,N,12128.4220,E,0.0,0.0,010126,,,A")


def run_board(board):
    d=Rig(board)
    try:
        d.boot()
        d.enroll(ADMIN)
        d.enroll(BOX)
        assert d.writes==2 and d.service
        assert d.get("/")==(ROOT/"Web/index.html").read_bytes()
        s=d.get("/api/live")
        assert s["bound"]==3 and s["phase"]==0
        assert s["board"]==("EBF" if board=="Stock" else "RevB")
        assert s["devices"]==247 and s["jedec"]==0xef4019
        d.tap(b"ZZZZ")
        assert d.get("/api/live")["msg"]==1
        d.tap(BOX)
        assert d.get("/api/live")["phase"]==1
        # Keeping the manager card on the reader through the end of the countdown
        # must not turn the same tap into a signature.
        d.tap(ADMIN,hold=5560)
        assert d.get("/api/live")["phase"]==4
        assert d.screen()[0]=="TRANSIT #1"
        # PH10..12 use opposite output polarity on the two targets.
        assert d.u32(0x40021c18)&0x1c00==(0x1400 if board=="Stock" else 0x800)
        d.rx[1].extend(GPS)
        d.move(250)
        s=d.get("/api/live")
        assert s["devices"]==255 and s["fix"]["valid"] and not s["fix"]["replay"]
        assert s["heapLow"]==d.u32("xMinimumEverFreeBytesRemaining")
        diag=d.get("/diagnostics.csv").decode().splitlines()
        assert len(diag)==5 and all(r.split(",")[19:21]==["1","0"] for r in diag[1:])
        assert s["fix"]["latE7"]==312304000
        d.move(100)
        d.accel=(0,0,10240)
        d.move(30)
        d.accel=(0,0,4096)
        d.move(250)
        assert d.u32(0x40021c18)&0x1c00==(0x1800 if board=="Stock" else 0x400)
        d.light=1800
        d.temp=435
        d.rh=880
        d.accel=(4096,0,0)
        d.move(4300)
        s=d.get("/api/live")
        assert s["order"]["counts"]==[1]*5 and s["order"]["missed"]==0, s
        assert s["fix"]["valid"]==0 and s["fix"]["latE7"] is None
        assert s["perf"]["load"][1][0] and s["perf"]["load"][2][0]
        assert not any(s["perf"][k] for k in ["rawLost","frameLost","imuErrors","storeErrors"])
        wave=d.get("/api/wave?order=1&event=1")
        assert len(wave["samples"])==301 and None not in wave["samples"]
        assert wave["samples"][100]==[0,0,2500]
        assert all(b-a==10 for a,b in zip(d.saw_imu,d.saw_imu[1:]))
        print("PASS",board,"boot, 12 tasks, enrollment, sealed transit, 5 event types, UART GPS/HTTP,",
              len(d.saw_imu),"virtual IMU reads,",d.writes,"NOR page writes,",
              d.u32("xMinimumEverFreeBytesRemaining"),"B minimum free RTOS heap",flush=True)
        # Reboot a fresh CPU; retain only the bytes on the virtual external flash.
        d=Rig(board,d.storage)
        d.boot()
        d.move(1450)
        s=d.get("/api/live")
        assert s["phase"]==7 and s["order"]["interruptions"]==1 and not s["order"]["signed"]
        old=s["order"]["elapsed"]
        events=d.get("/api/events?order=1&start=0")["items"]
        assert len(events)==5 and events[0]["fix"]["valid"]
        assert all(e["flags"]==10 for e in events[1:]),events
        d.tap(ADMIN)
        assert d.get("/api/live")["phase"]==4
        assert b"REPLAY "+GPS==command(0)
        d.rx[0].extend(command(0))
        d.move(150)
        fix=d.get("/api/live")["fix"]
        assert fix["replay"] and fix["valid"]
        d.rx[0].extend(command(20,lose=True))
        d.move(150)
        fix=d.get("/api/live")["fix"]
        assert fix["replay"] and not fix["valid"] and fix["latE7"] is None
        d.rx[0].extend(command(30))
        d.move(150)
        assert d.get("/api/live")["fix"]["valid"]
        d.rx[0].extend(b"LIVE\r\n")
        d.move(150)
        assert not d.get("/api/live")["fix"]["valid"]
        d.tap(ADMIN)
        s=d.get("/api/live")
        assert s["phase"]==6 and s["order"]["signed"] and s["order"]["elapsed"]>old
        assert s["order"]["total"]==5 and s["order"]["replay"]
        d.accel=(0,0,12288)
        d.move(300)
        assert d.get("/api/live")["order"]["total"]==5
        assert d.get("/api/wave?order=1&event=1")==wave
        assert len(d.get("/wave.csv?order=1&event=1").splitlines())==302
        d.rx[0].extend(b"STAT\r\n")
        d.move(40)
        assert b"raw_lost=0" in d.debug and b"replay=0" in d.debug
        d=Rig(board,d.storage)
        d.boot()
        d.move(1500)
        assert d.get("/api/live")["phase"]==0
        assert d.get("/api/orders")[0]["order"]==s["order"]
        assert d.get("/api/wave?order=1&event=1")==wave
        print("PASS",board,"two CPU resets, interruption, resume, replay label, signature, history and identical 301-point waveform")
        d=Rig(board)
        d.chip_id=0xef4018
        d.boot()
        d.enroll(ADMIN)
        s=d.get("/api/live")
        assert not(s["devices"]&32) and s["bound"]==0 and not d.writes and not d.erases
        print("PASS",board,"unrecognized Flash ID blocks enrollment, no programming or erase")
    except Exception:
        d.diag()
        print(d.screen(),d.debug[-320:])
        raise


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--target",choices=["Stock","RevB","both"],default="both")
    arg=parser.parse_args()
    for board in (["Stock","RevB"] if arg.target=="both" else [arg.target]):
        run_board(board)
