"""Offline checks for the Mosaico v1.2 flash layout, linked features and configured API."""
from pathlib import Path
import hashlib
import json
import os
import re
import struct
import sys

root = Path(__file__).resolve().parents[1]
board = os.environ.get('MYBOT_BOARD', 'mosaico')
if board != 'mosaico':
    sys.exit('This hardware test is for the Mosaico build only')
folder = root / 'build' / board
cfg = (folder / 'sdkconfig').read_text().splitlines()
for k in ('IDF_TARGET="esp32s31"', 'ESPTOOLPY_FLASHSIZE_16MB=y', 'SPIRAM_MODE_OCT=y',
          'ESP_VIDEO_ENABLE_DVP_VIDEO_DEVICE=y', 'TINYUSB_CDC_ENABLED=y',
          'CAMERA_SC101IOT_AUTO_DETECT_DVP_INTERFACE_SENSOR=y',
          'CAMERA_OV3640_AUTO_DETECT_DVP_INTERFACE_SENSOR=y'):
    assert 'CONFIG_'+k in cfg, k

linked = (folder / 'mybot_device.map').read_text()
for fn in ('sc101iot_detect','ov3640_detect','jpeg_encoder_process','jpeg_dec_process','agora_rtc_send_audio_data',
           'pet_render','pet_touch','frame_preview','desk_meter','board_mic_muted',
           'agent_state_parse','pet_signal','agora_rtm_subscribe',
           'agora_rtc_send_video_data','agora_rtc_join_channel_with_user_account','agora_rtm_login'):
    assert re.search(r'^'+fn+r'\s+',linked,re.M), fn
# Cloud 3A needs the unprocessed MIC signal paired with the ES8311 DAC reference.
assert not re.search(r'^(?:aec_process|mosaico_local_aec_create)\s+', linked, re.M), 'Local AEC linked'
sdk = root / 'boards' / board / 'components' / 'agora_rtc'
def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
assert digest(sdk/'include/agora_rtc_api.h') == '29b1c21cbe416ee703eaa197ce623469619b1ed68cd3e9c66cb3abe2fafec7db'
assert digest(sdk/'lib/riscv32/libagora-rtc-sdk.a') == '573a00d58ad19cc0b66fc1e41f17e23ada34b77fe5c7a8c3e8fa8729f73fb6c5'
pkg = root / 'release' / f'{board}.bin'
image = pkg.read_bytes()
assert digest(pkg) == pkg.with_suffix('.bin.sha256').read_text().split()[0]
config = json.loads((folder / 'config' / 'sdkconfig.json').read_text())
base = config['MYBOT_STUDIO_BASE_URL'].rstrip('/')
if base:
    assert base.startswith('https://') and base.encode() + b'\x00' in image, 'API root mismatch'
    assert b'/devices/%s/conversations/%s/vision/heartbeat' in image
else:
    assert b'Set MYBOT_STUDIO_BASE_URL in menuconfig and rebuild' in image, 'Missing setup warning'
assert b'"cloud_aec":' in image and b'"ai_qos":' in image
assert b'rx_slots=mic,dac_ref' in image
# Check the actual IDF 6.1 jpeg_encode_cfg_t in the S31 app. Its fields
# start with height, width, source FourCC, sampling FourCC, quality (LE).
# IDF 6.1 names both 4:2:2 enum values YVYU. The S31 DMA input is UYVY with
# pixel_reverse=false. Check the enum values here and actual pixels on the board.
height, width = (640, 480) if 'CONFIG_MOSAICO_ROTATE_CCW=y' in cfg else (480, 640)
quality = int(next(k.split('=')[1] for k in cfg if k.startswith('CONFIG_MOSAICO_JPEG_QUALITY=')))
profile = struct.pack('<II4s4sI', height, width, b'YVYU', b'YVYU', quality)
assert profile in (folder / 'mybot_device.bin').read_bytes(), 'Missing IDF YUV422 -> JPEG 4:2:2 profile'
segments = re.findall(r'^(0x[0-9a-fA-F]+)\s+(\S+)',(folder/'flash_args').read_text(),re.M)
assert [int(s[0],16) for s in segments] == [0x2000,0x8000,0xd000,0x20000]
for addr, filename in segments:
    start = int(addr,16)
    payload = (folder / filename).read_bytes()
    assert not (start < 0xd000 and start+len(payload)>0x9000), 'NVS overlap'
    assert image[start:start+len(payload)] == payload, filename
assert len(image)-0x20000 <= 0x500000
app = root / 'release' / f'{board}-app.bin'
assert digest(app) == app.with_suffix('.bin.sha256').read_text().split()[0]
assert app.read_bytes() == (folder/'mybot_device.bin').read_bytes()
art=(root/'boards/mosaico/components/board/display/companion.bin').read_bytes()
assert struct.unpack_from('<II',art,32) == (0x314b5053,len(art))
assert art in app.read_bytes()
# The on-device font is a subset. A new translation must ship with all of its glyphs.
catalog = (root/'components/board_api/include/ui_strings.def').read_text(encoding='utf-8')
required = {ord(c) for line in catalog.splitlines() if line.startswith('UI_STRING(')
            for c in line if ord(c) > 127}
for level in range(3):
    offset, count = struct.unpack_from('<II', art, level * 8)
    present = {struct.unpack_from('<H', art, offset + i * 12)[0] for i in range(count)}
    missing = (required | set(range(32, 127))) - present
    assert not missing, f'Missing UI glyphs at size {level}: {sorted(missing)}'
for label in ('English', '简体中文', "Let's chat", '聊一聊', "Let's look", '一起看'):
    assert label.encode() + b'\0' in image, f'Missing label: {label}'
assert b'MyBot-AC2F19' not in app.read_bytes()
print('OK: S31, both H2 sensors, JPEG 4:2:2, RTSA, cloud 3A, AI QoS, partition offsets, image SHA-256')
print('Agent Studio API:', 'configured' if base else 'not configured (setup screen only)')
