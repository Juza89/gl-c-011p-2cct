"""Robust read-only flash reader for a TLSR825x running pvvx's floader (TlsrComProg825x).

Needs the loader to be already running in the chip's RAM (start it once with
TlsrComProg.py ... rf 0 0x1000 x.bin). Uses only CMD_RBF (read block); never
writes, erases or touches the status register.

Unlike TlsrComProg.ReadBlockFlash it never stores a block that failed CRC,
retries each block, and uses a sane serial timeout.

usage: tlsr_read.py PORT START SIZE OUTFILE [--block 256] [--retries 8] [--baud 230400]
"""
import argparse, struct, sys, time, os
import serial

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'TlsrComProg825x'))
from TlsrComProg import crc_blk, crc_chk, CMD_RBF  # noqa: E402


def read_block(s, addr, n, retries):
    req = crc_blk(struct.pack('<BBHH', CMD_RBF[0], addr & 0xff, (addr >> 8) & 0xffff, n))
    last = ''
    for attempt in range(retries):
        s.reset_input_buffer()
        s.write(req)
        data = s.read(n + 6)
        if len(data) == n + 6 and data[0] == CMD_RBF[0] and crc_chk(data):
            return data[4:n + 4], attempt
        last = 'len %d/%d, cmd %s, crc %s' % (len(data), n + 6, data[:1].hex(), crc_chk(data) if data else '-')
        time.sleep(0.05)
    raise IOError('block 0x%06x failed after %d tries (%s)' % (addr, retries, last))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('port'); ap.add_argument('start', type=lambda x: int(x, 0))
    ap.add_argument('size', type=lambda x: int(x, 0)); ap.add_argument('outfile')
    ap.add_argument('--block', type=int, default=256)
    ap.add_argument('--retries', type=int, default=8)
    ap.add_argument('--baud', type=int, default=230400)
    a = ap.parse_args()
    s = serial.Serial(a.port, a.baud, timeout=0.5)
    s.rts = False; s.dtr = False
    out = bytearray(); retried = []
    addr, end = a.start, a.start + a.size
    t0 = time.time()
    try:
        while addr < end:
            n = min(a.block, end - addr)
            blk, att = read_block(s, addr, n, a.retries)
            if att: retried.append((addr, att))
            out += blk; addr += n
            if (addr & 0x3fff) == 0:
                print('\r0x%06x' % addr, end='', flush=True)
    except IOError as e:
        print('\nERROR:', e)
        with open(a.outfile + '.partial', 'wb') as f: f.write(out)
        print('good data up to 0x%06x saved to %s.partial' % (addr, a.outfile))
        sys.exit(1)
    with open(a.outfile, 'wb') as f: f.write(out)
    print('\nOK %d bytes in %.1f s -> %s' % (len(out), time.time() - t0, a.outfile))
    print('blocks needing retries: %d %s' % (len(retried), ['0x%06x x%d' % r for r in retried[:20]]))


if __name__ == '__main__':
    main()
