"""Wrap a Telink firmware .bin (with CRC, from the firmware Makefile) into a Zigbee OTA file,
and write/update a Zigbee2MQTT local OTA index next to it.

usage: python make_ota.py FIRMWARE.bin OUT.ota [INDEX.json] [--as MANUF:TYPE] [--ver HEXVERSION]

--as overrides the manufacturer code / image type in the OTA header only (hex), for a device whose
running firmware still asks for another identity (e.g. --as 1141:0201 for builds before v9).

Manufacturer code, image type and file version are read from the .bin header (offsets 0x12, 0x14, 0x02),
so they always match what the running firmware reports.
"""
import hashlib, json, os, struct, sys, zlib

args = sys.argv[1:]
as_id = None
ver_override = None
if '--ver' in args:
    i = args.index('--ver'); ver_override = int(args[i + 1], 16); del args[i:i + 2]
if '--as' in args:
    i = args.index('--as'); as_id = args[i + 1]; del args[i:i + 2]
src, out = args[0], args[1]
index = args[2] if len(args) > 2 else None
img = open(src, 'rb').read()

size = struct.unpack_from('<I', img, 0x18)[0]
assert size == len(img), 'size at 0x18 != file size: build with the CRC step (tl_check_fw2)'
chk = bytearray(img[:-4]); chk[8] = 0x4B
assert (zlib.crc32(bytes(chk)) ^ 0xFFFFFFFF) == struct.unpack_from('<I', img, len(img) - 4)[0], 'CRC mismatch'

file_ver = struct.unpack_from('<I', img, 0x02)[0]
if ver_override is not None:
    file_ver = ver_override
manuf, img_type = struct.unpack_from('<HH', img, 0x12)
manuf_from_img_is_stock = (struct.unpack_from('<I', img, 0x02)[0] >> 24) < 0x40 and manuf == 0x124F
if as_id:
    manuf, img_type = (int(x, 16) for x in as_id.split(':'))
hdr_str = (b'GL-C-011P stock' if manuf_from_img_is_stock else b'GL-C-011P custom').ljust(32, b'\0')
hdr_len = 56
total = hdr_len + 6 + len(img)
hdr = struct.pack('<IHHHHHIH32sI', 0x0BEEF11E, 0x0100, hdr_len, 0, manuf, img_type, file_ver, 0x0002, hdr_str, total)
assert len(hdr) == hdr_len
data = hdr + struct.pack('<HI', 0x0000, len(img)) + img
open(out, 'wb').write(data)
print('wrote %s: %d bytes, manuf 0x%04x, imageType 0x%04x, fileVersion 0x%08x' % (out, len(data), manuf, img_type, file_ver))

if index:
    entry = {
        'fileName': os.path.basename(out),
        'fileVersion': file_ver,
        'fileSize': len(data),
        'url': os.path.basename(out),
        'imageType': img_type,
        'manufacturerCode': manuf,
        'sha512': hashlib.sha512(data).hexdigest(),
        'otaHeaderString': hdr_str.rstrip(b'\0').decode(),
        'modelId': 'GL-C-011P-2CCT',
    }
    entries = json.load(open(index)) if os.path.exists(index) else []
    entries = [e for e in entries if e.get('fileName') != entry['fileName']]
    entries.append(entry)
    json.dump(entries, open(index, 'w'), indent=2)
    print('index:', index)
