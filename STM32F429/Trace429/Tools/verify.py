"""Offline consistency check across the Carrier PCB, CubeMX, Keil, web page, HEX and BIN.
Requires Python 3.9 or newer. Does not alter the projects or contact a device.
"""
import csv
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys

import build
import keil

ROOT = build.ROOT
HW = ROOT.parents[1]/"硬件设计"/"02_设计工程"/"物流追溯终端_F429"
# PCB signal -> (pin, CubeMX function, connector contact, optional HAL label)
SIGNALS = {
    "IMU_SCL": ("PB6","I2C1_SCL","J1.3"),
    "IMU_SDA": ("PB7","I2C1_SDA","J1.4"),
    "IMU_INT": ("PI1","GPIO_Input","J1.5","IMU_INT"),
    "DHT_DATA": ("PE2","GPXTI2","J2.3","DHT"),
    "LUX_ADC": ("PB0","ADCx_IN8","J3.3"),
    "ENC_A": ("PE4","GPIO_Input","J4.3","ENC_A"),
    "ENC_B": ("PE5","GPIO_Input","J4.4","ENC_B"),
    "ENC_SW": ("PE6","GPIO_Input","J4.5","ENC_SW"),
    "RF_SCK": ("PB3","SPI1_SCK","J5.3"),
    "RF_MOSI": ("PB5","SPI1_MOSI","J5.4"),
    "RF_MISO": ("PB4","SPI1_MISO","J5.5"),
    "RF_CS": ("PA4","GPIO_Output","J5.6","RF_CS"),
    "RF_RST": ("PH14","GPIO_Output","J5.7","RF_RST"),
    "GPS_TX": ("PB10","USART3_TX","J6.3"),
    "GPS_RX": ("PB11","USART3_RX","J6.4"),
    "WIFI_TX": ("PC6","USART6_TX","J7.3"),
    "WIFI_RX": ("PC7","USART6_RX","J7.4"),
    "DISP_SCL": ("PH4","I2C2_SCL","J8.3"),
    "DISP_SDA": ("PH5","I2C2_SDA","J8.4"),
    "LED_R": ("PH10","GPIO_Output","J9.3","LED_R"),
    "LED_G": ("PH11","GPIO_Output","J9.4","LED_G"),
    "LED_B": ("PH12","GPIO_Output","J9.5","LED_B"),
    "BUZ_EN": ("PI11","GPIO_Output","J10.3","BUZZER"),
}
INTERNAL = {"PF6":"GPIO_Output","PF7":"SPI5_SCK","PF8":"SPI5_MISO","PF9":"SPI5_MOSI",
            "PA9":"USART1_TX","PA10":"USART1_RX","PA13":"SYS_JTMS-SWDIO","PA14":"SYS_JTCK-SWCLK"}


def board():
    sheet=HW/"设计资料"/"BTB引脚分配_RevB.csv"
    with sheet.open(encoding="utf-8-sig",newline="") as stream:
        pins=list(csv.reader(stream))[1:]
    assert len(pins)==160
    assert {(p[0],int(p[1])) for p in pins}=={(n,i) for n in ["CN1","CN2"] for i in range(1,81)}
    assert sum(p[3]=="GND" for p in pins)==15
    assert {(n[0],int(n[1])) for n in pins if n[3]=="VBUS_5V"}=={("CN2",k) for k in range(75,81)}
    assert sum(p[3]=="NC" for p in pins)==116
    connected=[row for row in pins if row[4]]
    assert {r[3] for r in connected}==set(SIGNALS) and len(connected)==len(SIGNALS)
    kv=dict(s.split("=",1) for s in Path("Trace429.ioc").read_text(encoding="utf8").splitlines()
            if "=" in s and not s.startswith("#"))
    header=Path("Core/Inc/main.h").read_text(encoding="utf8")
    for row in connected:
        pin,mode,contact,*label=SIGNALS[row[3]]
        assert row[2]==row[6]==pin and row[4].split()[0]==contact,row
        assert kv[pin+".Signal"]==mode,(pin,mode)
        if label:
            sym=label[0]
            assert kv[pin+".GPIO_Label"]==sym
            assert f"#define {sym}_Pin GPIO_PIN_{pin[2:]}\n" in header
            assert f"#define {sym}_GPIO_Port GPIO{pin[1]}\n" in header
    for pin,function in INTERNAL.items():
        assert kv[pin+".Signal"]==function,(pin,function)
    for key,value in {"RCC.HSE_VALUE":25000000,"RCC.SYSCLKFreq_VALUE":168000000,
                      "TIM2.Prescaler":83,"TIM2.Period":9999,"TIM5.Prescaler":83,
                      "TIM5.Period":4294967295,"I2C1.ClockSpeed":400000,
                      "USART1.BaudRate":115200,"USART3.BaudRate":9600,"USART6.BaudRate":115200,
                      "ProjectManager.DeviceId":"STM32F429IGTx","NVIC.TimeBaseIP":"TIM6"}.items():
        assert kv[key]==str(value),key
    subprocess.run([sys.executable,"-X","utf8",sheet.parent/"check_board.py"],check=True)
    print("PASS 160 BTB pins, 23 interface signals, 8 core pins, clocks, ADC and UART routing")


def check_hex(body, data):
    address=0
    image={}
    closed=False
    entry=None
    for line in body.splitlines():
        assert not closed and line.startswith(":")
        packet=bytes.fromhex(line[1:])
        assert len(packet)==packet[0]+5 and not sum(packet)%256, line
        addr=int.from_bytes(packet[1:3],"big")
        kind=packet[3]
        chunk=packet[4:-1]
        if kind==0:
            for off,byte in enumerate(chunk,address+addr):
                assert off not in image and 0x08000000<=off<0x08100000
                image[off]=byte
        elif kind==4:
            assert len(chunk)==2
            address=int.from_bytes(chunk,"big")<<16
        elif kind==5:
            entry=int.from_bytes(chunk,"big")
        elif kind==1:
            closed=True
        else:
            raise ValueError("Unknown HEX record type "+str(kind))
    first=0x08000000
    assert closed and min(image)==first and max(image)==first+len(data)-1
    assert bytes(image.get(first+i,0) for i in range(len(data)))==data
    assert entry==struct.unpack_from("<I", data,4)[0]


def images():
    html=Path("Web/index.html").read_bytes()
    assert html.count(b"<!-- OFFLINE_FIXTURE -->")==1 and b"window.TRACE_FIXTURE=" not in html
    digests=set()
    for name,tag in [("Stock",b"Wildfire V2"),("RevB",b"Trace429 B")]:
        base=Path("Firmware")/("Trace429_"+name)
        path=base.with_suffix(".bin")
        data=path.read_bytes()
        build.check_vectors(path,html)
        assert tag in data and b"window.TRACE_FIXTURE=" not in data
        check_hex(base.with_suffix(".hex").read_text(encoding="ascii"),data)
        digest=hashlib.sha256(data).hexdigest()
        print("PASS",name,"HEX checksums, addresses, BIN, handlers, target and HTML",len(data),digest)
        digests.add(digest)
    assert len(digests)==2


def main():
    if not __debug__:
        raise SystemExit("Do not use -O for tests")
    os.chdir(ROOT)
    keil.verify()
    keil.verify(keil.NATIVE)
    board()
    images()


if __name__=="__main__":
    main()
