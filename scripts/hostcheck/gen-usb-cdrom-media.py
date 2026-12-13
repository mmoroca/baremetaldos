"""Extract the production USB optical transport and DOS media refresh for tests."""
import os
import re
from pathlib import Path

def function(source, signature):
    start = re.search(re.escape(signature) + r'\s*\(', source).start()
    opening = source.index('{', start)
    # These methods close at column zero. Counting raw braces breaks on the
    # mutually exclusive big-/little-endian branches in the mixer callback.
    end = source.index('\n}', opening) + 2
    return source[start:end] + '\n'

circle = Path(os.environ.get('CIRCLEHOME', 'third_party/circle-stdlib/libs/circle'))
source = (circle / 'lib/usb/usbmassdevice.cpp').read_text()
definitions = source[source.index('// USB Mass Storage Bulk-Only Transport'):source.index('CNumberPool CUSBBulkOnlyMassStorageDevice::s_DeviceNumberPool')]
methods = ''.join(function(source, signature) for signature in [
    'boolean CUSBBulkOnlyMassStorageDevice::OpticalSense',
    'boolean CUSBBulkOnlyMassStorageDevice::OpticalReady',
    'int CUSBBulkOnlyMassStorageDevice::ReadOpticalTOC',
    'boolean CUSBBulkOnlyMassStorageDevice::ReadOpticalAudio',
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
Path('build/usb-cdrom-audio.inc').write_text(''.join(function(source, signature) for signature in [
    'CDROM_Interface_Image::~CDROM_Interface_Image',
    'void CDROM_Interface_Image::InitNewMedia',
    'bool CDROM_Interface_Image::SetDevice',
    'bool CDROM_Interface_Image::PlayAudioSector',
    'bool CDROM_Interface_Image::PauseAudio',
    'bool CDROM_Interface_Image::StopAudio',
    'bool CDROM_Interface_Image::GetAudioStatus',
    'bool CDROM_Interface_Image::GetAudioTracks',
    'bool CDROM_Interface_Image::GetAudioTrackInfo',
    'int CDROM_Interface_Image::GetTrack',
    'bool CDROM_Interface_Image::ReadSector',
    'void CDROM_Interface_Image::CDAudioCallBack',
    'void CDROM_Interface_Image::ChannelControl',
    'void CDROM_Interface_Image::ClearTracks',
    'bool CDROM_Interface_Image::HasDataTrack',
]))
source = Path('src/dosbox-stub/usb_cdplay.cpp').read_text()
Path('build/usb-cdplay.inc').write_text(source[source.index('class UsbCdplay final'):])

source = (core / 'src/dos/dos_programs.cpp').read_text()
Path('build/mount-directory.inc').write_text(function(source, 'static bool StatMountPath'))
