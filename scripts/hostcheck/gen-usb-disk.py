"""Build small FAT test media and extract the production DOS command/parser."""
import os
import struct
from pathlib import Path

out = Path('build/usb-disk'); out.mkdir(parents=True, exist_ok=True)

def image(bits, partitioned=False):
    sectors, cluster, reserved, fat, entries = {
        12: (2880, 1, 1, 9, 224),
        16: (32768, 2, 1, 64, 512),
        32: (131072, 1, 32, 1024, 0),
    }[bits]
    start = 2048 if partitioned else 0
    data = bytearray((sectors + start) * 512)
    boot = memoryview(data)[start * 512:(start + 1) * 512]
    boot[:11] = b'\xeb\x3c\x90BMDTEST '
    struct.pack_into('<HBHBHHBHHHII', boot, 11, 512, cluster, reserved,
                     2, entries, sectors if sectors < 65536 else 0, 0xF8,
                     fat if bits != 32 else 0, 32, 64, start,
                     sectors if sectors >= 65536 else 0)
    boot[510:512] = b'\x55\xaa'
    boot[82 if bits == 32 else 54:(82 if bits == 32 else 54) + 8] = f'FAT{bits:<5}'.encode()
    if bits == 32:
        struct.pack_into('<IHHIHH', boot, 36, fat, 0, 0, 2, 1, 6)
        fsinfo = (start + 1) * 512
        for offset, value in [(0, 0x41615252), (484, 0x61417272),
                              (488, 0xFFFFFFFF), (492, 3), (508, 0xAA550000)]:
            struct.pack_into('<I', data, fsinfo + offset, value)
    for copy in range(2):
        pos = (start + reserved + copy * fat) * 512
        initial = {12: b'\xf8\xff\xff', 16: b'\xf8\xff\xff\xff',
                   32: bytes.fromhex('f8ffff0f ffffff0f ffffff0f')}[bits]
        data[pos:pos + len(initial)] = initial
    if partitioned:
        # A non-FAT first entry verifies FatFs searches for a usable FAT partition.
        struct.pack_into('<B3sB3sII', data, 446, 0, b'\0' * 3, 0x83, b'\0' * 3, 1, 1024)
        struct.pack_into('<B3sB3sII', data, 462, 0, b'\0' * 3,
                         0x0C if bits == 32 else 0x06, b'\0' * 3, start, sectors)
        data[510:512] = b'\x55\xaa'
    (out / f'fat{bits}{"-mbr" if partitioned else ""}.img').write_bytes(data)

for bits in (12, 16, 32):
    image(bits)
for bits in (16, 32):
    image(bits, True)

core = Path(os.environ.get('DOSBOX_DIR', 'third_party/dosbox-core'))
header = (core / 'include/programs.h').read_text()
start = header.index('class CommandLine {')
declaration = header[start:header.index('\n};', start) + 3]
source = (core / 'src/misc/setup.cpp').read_text()
def function(signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2] + '\n'
methods = ''.join(function(signature) for signature in [
    'CommandLine::CommandLine(char const * const name,char const * const cmdline)',
    'CommandLine::CommandLine(int argc,char const * const argv[])',
    'void CommandLine::FillVector(',
    'bool CommandLine::FindExist(', 'bool CommandLine::FindString(',
    'bool CommandLine::FindCommand(', 'bool CommandLine::FindEntry(',
    'unsigned int CommandLine::GetCount(',
])
(out / 'command-line.inc').write_text(declaration + '\n' + methods)
source = Path('src/dosbox-stub/usb_disk_mount.cpp').read_text()
(out / 'dos-mount.inc').write_text(source[source.index('class UsbDiskDrive final'):])
source = (core / 'src/dos/dos_programs.cpp').read_text()
assert source.index('control->SecureMode()') < source.index('BareUsbDiskMountCommand(this)')
assert 'case 3: return "Close all open files on USB drive' in source
assert 'case 4: return "Could not flush USB drive' in source
