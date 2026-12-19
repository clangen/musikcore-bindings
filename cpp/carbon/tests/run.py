import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

def chunk(tag, data):
    return tag + struct.pack('<I', len(data)) + data + bytes(len(data) % 2)

with tempfile.TemporaryDirectory(prefix='musikcube-carbon-') as root:
    music = Path(root) / 'Music'
    music.mkdir()
    tone = b''.join(struct.pack('<h', int(24000 * math.sin(2 * math.pi * 440 * n / 8000))) for n in range(8 * 8000))
    for i in range(150):
        tags = [(b'INAM', f'Song {i:03}'), (b'IART', f'Artist {i:03}'),
                (b'IPRD', f'Album {i // 10}'), (b'IGNR', 'Jazz' if i % 2 else 'Rock')]
        if i == 0:
            tags = tags[:1]  # title only, with no genre, artist or album
        info = b'INFO' + b''.join(chunk(key, value.encode() + b'\0') for key, value in tags)
        fmt = struct.pack('<HHIIHH', 1, 1, 8000, 16000, 2, 16)
        wav = b'WAVE' + chunk(b'fmt ', fmt) + chunk(b'LIST', info) + chunk(b'data', tone if i == 123 else bytes(1600))
        (music / f'{i:03}.wav').write_bytes(chunk(b'RIFF', wav))
    # exercise the long server settings form without opening any listening sockets.
    settings = Path(root) / 'musikcube'
    settings.mkdir()
    (settings / 'plugin_remoteserver.json').write_text(
        '{"http_server_enabled":false,"websocket_server_enabled":false,"password":"example"}')
    built = Path(sys.argv[1]).resolve()
    executable = Path(root) / built.name
    shutil.copy2(built, executable)
    (Path(root) / 'resources').symlink_to(built.parent / 'resources')
    plugins = Path(root) / 'musikcore' / 'plugins'
    plugins.mkdir(parents=True)
    for name in ('nullout', 'ffmpegdecoder', 'taglibreader', 'supereqdsp', 'gmedecoder',
                 'openmptdecoder', 'httpdatastream', 'projectm', 'server'):
        filename = f'lib{name}.dylib'
        (plugins / filename).symlink_to(built.parent / 'musikcore' / 'plugins' / filename)
    for name in ('musikcube-projectm', 'projectM'):
        (plugins / name).symlink_to(built.parent / 'musikcore' / 'plugins' / name)
    subprocess.run([str(executable), str(music)], env={**os.environ, 'XDG_CONFIG_HOME': root},
                   check=True, timeout=50)
