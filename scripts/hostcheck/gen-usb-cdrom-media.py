"""Extract the production USB optical transport and DOS media refresh for tests."""
import os
from pathlib import Path

def function(source, signature):
    start = source.index(signature)
    opening = source.index('{', start)
    level = 1
    end = opening + 1
    while level:
        level += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'

circle = Path(os.environ.get('CIRCLEHOME', 'third_party/circle-stdlib/libs/circle'))
source = (circle / 'lib/usb/usbmassdevice.cpp').read_text()
definitions = source[source.index('// USB Mass Storage Bulk-Only Transport'):source.index('CNumberPool CUSBBulkOnlyMassStorageDevice::s_DeviceNumberPool')]
methods = ''.join(function(source, signature) for signature in [
    'boolean CUSBBulkOnlyMassStorageDevice::OpticalSense',
    'unsigned CUSBBulkOnlyMassStorageDevice::GetOpticalBlockCount',
    'boolean CUSBBulkOnlyMassStorageDevice::ReadOpticalBlocks',
    'int CUSBBulkOnlyMassStorageDevice::OpticalTransfer',
    'boolean CUSBBulkOnlyMassStorageDevice::ClearOpticalHalt',
    'int CUSBBulkOnlyMassStorageDevice::Command',
])
Path('build/usb-cdrom-transport-types.inc').write_text(definitions)
Path('build/usb-cdrom-transport.inc').write_text(methods)
core = Path(os.environ.get('DOSBOX_DIR', 'third_party/dosbox-core'))
source = (core / 'src/dos/drive_iso.cpp').read_text()
Path('build/usb-cdrom-refresh.inc').write_text(function(source, 'bool isoDrive::RefreshUsbMedia'))
source = (core / 'src/dos/cdrom_image.cpp').read_text()
Path('build/usb-cdrom-image.inc').write_text(''.join(function(source, signature) for signature in [
    'void CDROM_Interface_Image::InitNewMedia',
    'bool CDROM_Interface_Image::GetMediaTrayStatus',
    'bool CDROM_Interface_Image::GetAudioTracks',
    'int CDROM_Interface_Image::GetTrack',
]))
