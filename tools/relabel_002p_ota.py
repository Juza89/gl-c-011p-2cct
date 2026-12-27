"""Prepare a community-shared GL-C-002P update file so that the custom firmware (v11 or later) accepts it over the air.

The file comes from the Zigbee2MQTT firmware collection, https://github.com/Koenkk/zigbee-OTA, where
volunteers upload update files. It isn't known to be published by Gledopto itself.

Tested once, over v11, on one GL-C-011P. See the guide "Modifying the firmware", section 13.

The custom firmware calls itself version 0x40......, so Zigbee2MQTT treats every Gledopto file as a downgrade. This
script raises the version number in the file's outer header only. The firmware inside is unchanged
and still reports its own version (0x25013001) once it runs.

It accepts one file only, checked by its SHA-256: GL-C-002P_V20551203_20240125.ota

usage: python relabel_002p_ota.py GL-C-002P_V20551203_20240125.ota OUT.ota
"""
import hashlib, struct, sys

KNOWN_SHA256 = '143665420e1b8f4d9507ac6045152bda7366adbabb8aa25ee53bab548417278a'
NEW_VERSION = 0x41000000    # above every version of the custom firmware (0x40......)
VERSION_OFFSET = 14         # file version field in the Zigbee OTA header

if len(sys.argv) != 3:
    sys.exit(__doc__)
src, out = sys.argv[1:]

with open(src, 'rb') as f:
    data = bytearray(f.read())
if hashlib.sha256(data).hexdigest() != KNOWN_SHA256:
    sys.exit('ERROR: this is not the expected GL-C-002P_V20551203_20240125.ota. Nothing was written.')

struct.pack_into('<I', data, VERSION_OFFSET, NEW_VERSION)
with open(out, 'wb') as f:
    f.write(data)
print('wrote %s: %d bytes, header version 0x%08x, firmware inside unchanged' % (out, len(data), NEW_VERSION))
