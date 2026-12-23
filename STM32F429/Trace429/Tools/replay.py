"""Send clearly marked indoor RMC playback only over the terminal DEBUG UART.
Without --port, print a preview and never open a device. No GPS-port mode.
"""
import argparse
from datetime import datetime, timedelta
from functools import reduce
from operator import xor
import sys
import time


def command(second, lose=False):
    stamp=datetime(2026,1,1,12,13,14)+timedelta(seconds=second)
    if lose:
        fields="V,,,,,,,"
        mode="N"
    else:
        # A short out-and-back synthetic track, ddmm.mmmm / dddmm.mmmm.
        step=30-abs(second%60-30)
        fields=f"A,3113.{8240+step:04d},N,12128.{4220+step*2:04d},E,0.0,0.0,"
        mode="A"
    msg=f"GNRMC,{stamp:%H%M%S},{fields}{stamp:%d%m%y},,,{mode}"
    check=reduce(xor,msg.encode("ascii"))
    return f"REPLAY \u0024{msg}*{check:02X}\r\n".encode("ascii")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port",help="USART1 115200 debug port, for example COM8")
    parser.add_argument("--seconds",type=int,default=90)
    parser.add_argument("--loss",action="store_true",help="simulate loss during seconds 20-29")
    args=parser.parse_args()
    if not 1<=args.seconds<=3600:
        parser.error("choose 1..3600 seconds")
    frames=(command(i,args.loss and 20<=i<30) for i in range(args.seconds))
    if not args.port:
        for data in frames:
            sys.stdout.buffer.write(data)
        sys.stdout.buffer.write(b"LIVE\r\n")
        return
    try:
        import serial
    except ImportError:
        raise SystemExit("A serial port needs pyserial. Run python -m pip install pyserial")
    with serial.Serial(args.port,115200,timeout=0.2,write_timeout=1) as link:
        print("Indoor REPLAY on",args.port,". Ctrl+C returns to LIVE.")
        try:
            for data in frames:
                start=time.monotonic()
                link.write(data)
                response=link.readline()
                print(data.decode().strip(),response.decode(errors="replace").strip())
                time.sleep(max(0,1-(time.monotonic()-start)))
        except KeyboardInterrupt:
            pass
        finally:
            link.write(b"LIVE\r\n")
            link.flush()


if __name__=="__main__":
    main()
