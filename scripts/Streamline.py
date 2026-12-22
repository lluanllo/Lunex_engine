# -*- coding: utf-8 -*-
"""
NVIDIA Streamline SDK (optional): DLSS Frame Generation and Reflex.

Downloads a pinned release of https://github.com/NVIDIA-RTX/Streamline and keeps only what
the engine uses in vendor/Streamline: the headers and the signed runtime DLLs of DLSS Frame
Generation, Reflex and PC Latency. The folder is not committed: the SDK is under the NVIDIA
RTX SDKs license (vendor/Streamline/license.txt), which each developer accepts by downloading
it. premake5.lua defines LNX_HAS_STREAMLINE when it finds it.

Run on its own (python scripts/Streamline.py [--zip already-downloaded.zip]) or from Setup.bat.
"""
import os
import shutil
import sys
import urllib.request
import zipfile

SL_VERSION = 'v2.14.16'
SL_LOCAL_PATH = 'vendor/Streamline'
SL_URL = f'https://github.com/NVIDIA-RTX/Streamline/releases/download/{SL_VERSION}/streamline-sdk-{SL_VERSION}.zip'

# Production (signed, no watermark) DLLs the runtime loads; the engine loads sl.interposer.dll itself
DLLS = [
    'sl.interposer.dll', 'sl.common.dll', 'sl.dlss_g.dll', 'sl.reflex.dll', 'sl.pcl.dll',
    'nvngx_dlssg.dll', 'NvLowLatencyVk.dll',
]
LICENSES = ['license.txt', 'bin/x64/reflex.license.txt']


def IsInstalled():
    return (os.path.isfile(os.path.join(SL_LOCAL_PATH, 'include', 'sl.h')) and
            all(os.path.isfile(os.path.join(SL_LOCAL_PATH, 'bin', d)) for d in DLLS) and
            os.path.isfile(os.path.join(SL_LOCAL_PATH, 'VERSION')) and
            open(os.path.join(SL_LOCAL_PATH, 'VERSION')).read().strip() == SL_VERSION)


def Fetch(target):
    print(f'  {SL_URL}')
    request = urllib.request.Request(SL_URL, headers={'User-Agent': 'Lunex-Setup'})
    with urllib.request.urlopen(request) as response, open(target + '.part', 'wb') as out:
        total = int(response.headers.get('Content-Length') or 0)
        done = 0
        while True:
            chunk = response.read(1 << 20)
            if not chunk:
                break
            out.write(chunk)
            done += len(chunk)
            if total:
                print(f'\r  {done >> 20} / {total >> 20} MB', end='', flush=True)
        print()
    os.replace(target + '.part', target)


def Extract(archive):
    if os.path.isdir(SL_LOCAL_PATH):
        shutil.rmtree(SL_LOCAL_PATH)
    os.makedirs(os.path.join(SL_LOCAL_PATH, 'include'))
    os.makedirs(os.path.join(SL_LOCAL_PATH, 'bin'))
    with zipfile.ZipFile(archive) as z:
        names = z.namelist()
        # The archive may or may not have a top folder
        root = ''
        if not any(n.startswith('include/') for n in names):
            root = names[0].split('/')[0] + '/'
        for name in names:
            rel = name[len(root):] if name.startswith(root) else name
            if rel.startswith('include/') and rel.endswith('.h') and rel.count('/') == 1:
                out = os.path.join(SL_LOCAL_PATH, 'include', os.path.basename(rel))
            elif rel.startswith('bin/x64/') and rel.count('/') == 2 and os.path.basename(rel) in DLLS:
                out = os.path.join(SL_LOCAL_PATH, 'bin', os.path.basename(rel))
            elif rel in LICENSES:
                out = os.path.join(SL_LOCAL_PATH, os.path.basename(rel))
            else:
                continue
            with z.open(name) as src, open(out, 'wb') as dst:
                shutil.copyfileobj(src, dst)
    missing = [d for d in DLLS if not os.path.isfile(os.path.join(SL_LOCAL_PATH, 'bin', d))]
    if missing:
        raise RuntimeError('faltan en el paquete: ' + ', '.join(missing))
    with open(os.path.join(SL_LOCAL_PATH, 'VERSION'), 'w') as f:
        f.write(SL_VERSION + '\n')


def CheckStreamlineSDK(archive=None):
    if IsInstalled():
        print(f'  Streamline SDK encontrado en {SL_LOCAL_PATH}')
        return True
    try:
        print(f'Preparando NVIDIA Streamline {SL_VERSION} (DLSS Frame Generation) en {SL_LOCAL_PATH}...')
        print('  El SDK esta bajo la licencia NVIDIA RTX SDKs (se guarda en vendor/Streamline/license.txt).')
        downloaded = None
        if not archive:
            os.makedirs('vendor', exist_ok=True)
            downloaded = archive = os.path.join('vendor', f'streamline-{SL_VERSION}.zip')
            Fetch(archive)
        Extract(archive)
        if downloaded:
            os.remove(downloaded)
        print('  Streamline SDK listo')
        return True
    except Exception as e:
        print(f'  No se pudo preparar Streamline ({e}); el motor compila sin Frame Generation')
        return False


if __name__ == '__main__':
    zip_arg = None
    if '--zip' in sys.argv:
        zip_arg = os.path.abspath(sys.argv[sys.argv.index('--zip') + 1])
    os.chdir(os.path.join(os.path.dirname(os.path.realpath(__file__)), '..'))
    sys.exit(0 if CheckStreamlineSDK(zip_arg) else 1)
