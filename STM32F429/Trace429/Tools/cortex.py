"""Small Cortex-M4 test harness. Uses the normal linked firmware without patching it.

Unicorn runs ARM instructions. We deliver interrupts between task slices,
synthesize the hardware exception frames and advance a virtual millisecond
only when the scheduler reaches idle. This is a functional test, not a
cycle-accurate measurement of latency, jitter, power, or external circuits.
"""
from pathlib import Path
import shutil
import struct
import subprocess

import unicorn as u
from unicorn import arm_const as a

ROOT = Path(__file__).resolve().parents[1]
FLASH, SRAM, SCS = 0x08000000, 0x20000000, 0xE000E000
TIM2, TIM5, TIM6 = 0x40000000, 0x40000C00, 0x40001000
RCC, AIRCR, ICSR = 0x40023800, SCS+0xD0C, SCS+0xD04
SP, PC, LR = a.UC_ARM_REG_SP, a.UC_ARM_REG_PC, a.UC_ARM_REG_LR
PSP, IPSR, CONTROL = a.UC_ARM_REG_PSP, a.UC_ARM_REG_IPSR, a.UC_ARM_REG_CONTROL
R0, R1, R2, R3 = (getattr(a, "UC_ARM_REG_R"+str(n)) for n in range(4))
FRAME = (R0, R1, R2, R3, a.UC_ARM_REG_R12, LR, PC, a.UC_ARM_REG_XPSR)
FP = tuple(getattr(a, "UC_ARM_REG_S"+str(i)) for i in range(16))+(a.UC_ARM_REG_FPSCR,)


def symbols(elf):
    nm = shutil.which("arm-none-eabi-nm")
    hint = ROOT/"Build/arm-gnu-bin.txt"
    if not nm and hint.is_file():
        nm = shutil.which("arm-none-eabi-nm", path=hint.read_text("utf-8-sig").strip())
    if not nm:
        raise SystemExit("Add Arm GNU to PATH and build both targets first.")
    text = subprocess.check_output([nm, "-n", elf.relative_to(ROOT)], cwd=ROOT).decode()
    return {parts[2]:int(parts[0],16) for line in text.splitlines()
            if len(parts:=line.split())==3 and parts[0][0].isdigit()}


class Cortex:
    def __init__(self, board):
        target = "Trace429_"+board
        self.syms = symbols(ROOT/"Build"/board/(target+".elf"))
        code = (ROOT/"Firmware"/(target+".bin")).read_bytes()
        assert code == (ROOT/"Build"/board/(target+".bin")).read_bytes()
        self.cpu = m = u.Uc(u.UC_ARCH_ARM, u.UC_MODE_THUMB|u.UC_MODE_MCLASS)
        m.ctl_set_cpu_model(a.UC_CPU_ARM_CORTEX_M4)
        self.read = m.reg_read
        self.write = m.reg_write
        self.bytes = m.mem_read
        self.put = m.mem_write
        for base,size in [(0,0x100000), (FLASH,0x100000), (SRAM,0x30000),
                          (0x40000000,0x80000), (0x42470000,4096), (SCS,0x2000),
                          (0x1fff7000,0x1000), (0x50060000,0x1000)]:
            m.mem_map(base, size)
        self.put(FLASH,code)
        self.put(0,code)
        self.u32(0x1fff7a10,0x12345678)
        self.u32(0x50060804,1)  # RNG DRDY, deterministic test data only
        self.u32(0x50060808,0x18428312)
        self.u32(RCC,0x83)
        self.u32(SCS+0xD00,0x410FC241)
        self.u32(SCS+0xD08,FLASH)
        self.u32(0x40021010,0xffff)  # GPIOE pull-ups
        self.ms=0
        self.pending=False
        self.irq=0
        self.reason=None
        self.switches=0
        self.write(a.UC_ARM_REG_MSP,self.u32(FLASH))
        self.write(PC,self.u32(FLASH+4))
        m.hook_add(u.UC_HOOK_INTR,self._exception)
        m.hook_add(u.UC_HOOK_MEM_WRITE,self._bitband,begin=0x42470000,end=0x42470fff)
        m.hook_add(u.UC_HOOK_MEM_READ,self._register,begin=RCC,end=RCC+8)
        m.hook_add(u.UC_HOOK_MEM_READ,self._register,begin=SCS+0x400,end=SCS+0x4ef)
        m.hook_add(u.UC_HOOK_MEM_WRITE,self._yield,begin=ICSR,end=ICSR)
        # Let the real idle task reclaim the boot thread's stack before advancing.
        idle=self.syms["prvIdleTask"]
        m.hook_add(u.UC_HOOK_BLOCK,self._idle,begin=idle,end=idle+18)
        for name in ["Error_Handler","Default_Handler","terminal_fault","HardFault_Handler",
                     "vApplicationMallocFailedHook","vApplicationStackOverflowHook"]:
            self.hook(name,self._fatal)

    def u32(self,addr,value=None):
        if isinstance(addr,str):
            addr=self.syms[addr]
        if value is None:
            return int.from_bytes(self.bytes(addr,4),"little")
        self.put(addr,struct.pack("<I",value&0xffffffff))

    def hook(self,name,fn):
        addr=self.syms[name]
        self.cpu.hook_add(u.UC_HOOK_CODE,fn,user_data=name,begin=addr,end=addr)

    def _fatal(self,cpu,pc,size,name):
        raise RuntimeError(name)

    def _bitband(self,cpu,kind,addr,size,value,data):
        reg=RCC+((addr-0x42470000)//128)*4
        mask=1<<((addr%128)//4)
        self.u32(reg,(self.u32(reg)&~mask)|(mask if value else 0))

    def _register(self,cpu,kind,addr,size,value,data):
        if addr==RCC:
            v=self.u32(addr)
            self.u32(addr,v | ((v & 0x05010001)<<1))  # oscillator ready
        elif addr==RCC+8:
            v=self.u32(addr)
            self.u32(addr,(v&~12)|((v&3)<<2))         # SYSCLK switch done
        elif addr>=SCS+0x400 and size==1:
            self.put(addr,bytes([self.bytes(addr,1)[0]&0xf0]))  # 4 NVIC bits

    def _exception(self,cpu,number,data):
        if number not in (2,8):
            raise RuntimeError("unexpected CPU exception "+str(number))
        self.reason="svc" if number==2 else "return"
        cpu.emu_stop()

    def _idle(self,cpu,pc,size,data):
        if not self.pending and not self.irq and not self.u32("uxDeletedTasksWaitingCleanUp"):
            self.reason="idle"
            cpu.emu_stop()

    def _yield(self,cpu,kind,addr,size,value,data):
        if value&0x10000000:
            self.pending=True
            if not self.irq:
                # ICSR is a write-only doorbell. Move past this store, then
                # deliver the exception when the kernel's BASEPRI mask clears.
                pc=self.read(PC)
                wide=int.from_bytes(self.bytes(pc,2),"little")>=0xe800
                self.after_store=pc+(4 if wide else 2)
                self.reason="yield"
                cpu.emu_stop()

    def enter(self,n):
        assert not self.irq
        self.irq=n
        thread = bool(self.read(CONTROL)&2)
        fp = bool(self.read(CONTROL)&4)
        values = list(self.cpu.reg_read_batch(FRAME))
        sp = self.read(SP)
        align = sp&4
        values[7] |= (1<<24) | (align<<7)
        if fp:
            values.extend(self.cpu.reg_read_batch(FP))
            values.append(0)
        sp -= len(values)*4+align
        self.put(sp,struct.pack("<%dI"%len(values),*values))
        self.write(SP,sp)
        self.write(IPSR,n)
        self.write(CONTROL,0)
        self.write(LR,(0xfffffffd if thread else 0xfffffff9)-(16 if fp else 0))
        self.write(PC,self.u32(FLASH+4*n))
        self.u32(ICSR,n)
        if n==14:
            self.switches+=1
            self.pending=False

    def leave(self):
        exc=self.read(PC)|1
        if exc not in [0xfffffffd,0xffffffed]:
            raise RuntimeError("bad EXC_RETURN "+hex(exc))
        fp=not exc&16
        sp=self.read(PSP)
        values=struct.unpack("<8I",self.bytes(sp,32))
        self.write(IPSR,0)
        self.write(CONTROL,6 if fp else 2)
        self.write(PSP,sp+32+((values[7]>>7)&4)+(72 if fp else 0))
        if fp:
            self.cpu.reg_write_batch(list(zip(FP,struct.unpack("<17I",self.bytes(sp+32,68)))))
        self.cpu.reg_write_batch(list(zip(FRAME,values)))
        self.irq=0
        self.u32(ICSR,0)

    def run(self):
        for _ in range(3000):
            if self.pending and not self.irq:
                for _ in range(120):
                    if not self.read(a.UC_ARM_REG_BASEPRI) and not self.read(a.UC_ARM_REG_PRIMASK):
                        break
                    self.cpu.emu_start(self.read(PC)|1,0,count=1)
                else:
                    raise RuntimeError("PendSV stayed masked")
                self.enter(14)
            self.reason=None
            self.cpu.emu_start(self.read(PC)|1,0,count=3000000)
            if self.reason=="idle":
                return
            if self.reason=="svc":
                self.enter(11)
            elif self.reason=="yield":
                self.write(PC,self.after_store|1)
            elif self.reason=="return":
                self.leave()
            else:
                raise RuntimeError("No return to idle within instruction budget")
        raise RuntimeError("No return to idle within switch budget")

    def tick(self):
        self.ms+=1
        self.u32(TIM5+0x24,self.ms*1000)
        self.u32(TIM6+0x10,1)
        self.enter(16+54)
        self.run()
        self.enter(15)
        self.run()
        if self.u32(TIM2)&1:
            phase=(self.u32(TIM2+0x24)+1000)%10000
            self.u32(TIM2+0x24,phase)
            if not phase:
                self.u32(TIM2+0x10,1)
                self.enter(16+28)
                self.run()

    def diag(self):
        pc=self.read(PC)
        loc=max(((v,n) for n,v in self.syms.items() if v<=pc),default=(0,"unknown"))
        print("t=%d irq=%d reason=%s pc=0x%x <%s+%d> lr=0x%x sp=0x%x psp=0x%x basepri=%d" %
              (self.ms,self.irq,self.reason,pc,loc[1],pc-loc[0],self.read(LR),self.read(SP),
               self.read(PSP),self.read(a.UC_ARM_REG_BASEPRI)))
        for name in ["SystemCoreClock","uwTick","xTickCount","uxCurrentNumberOfTasks",
                     "xMinimumEverFreeBytesRemaining","sequence"]:
            print(name,self.u32(name),end="  ")
        print()
