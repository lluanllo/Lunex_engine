# -*- coding: utf-8 -*-
"""
NVIDIA DLSS SDK (optional).

Downloads the headers, the NGX import library and the DLSS runtime DLLs of a pinned
release of https://github.com/NVIDIA/DLSS into vendor/DLSS. The folder is not committed:
the SDK is under the NVIDIA RTX SDKs license (vendor/DLSS/LICENSE.txt), which each
developer accepts by downloading it. premake5.lua defines LNX_HAS_DLSS when it finds it.

Run on its own (python scripts/DLSS.py) or from Setup.bat (scripts/setup/setup.py).
"""
import os
import sys
import urllib.request

DLSS_VERSION = 'v310.9.16'
DLSS_LOCAL_PATH = 'vendor/DLSS'
DLSS_RAW_URL = f'https://raw.githubusercontent.com/NVIDIA/DLSS/{DLSS_VERSION}'

HEADERS = [
    'nvsdk_ngx.h', 'nvsdk_ngx_defs.h', 'nvsdk_ngx_defs_dlssd.h', 'nvsdk_ngx_defs_vk.h',
    'nvsdk_ngx_helpers.h', 'nvsdk_ngx_helpers_d3d.h', 'nvsdk_ngx_helpers_cuda.h', 'nvsdk_ngx_helpers_dlssd.h', 'nvsdk_ngx_helpers_dlssd_vk.h',
    'nvsdk_ngx_helpers_vk.h', 'nvsdk_ngx_params.h', 'nvsdk_ngx_params_dlssd.h', 'nvsdk_ngx_vk.h',
]

# (repository path, local path)
FILES = [(f'include/{h}', f'include/{h}') for h in HEADERS] + [
    ('LICENSE.txt', 'LICENSE.txt'),
    ('lib/Windows_x86_64/x64/nvsdk_ngx_d.lib', 'lib/nvsdk_ngx_d.lib'),          # /MD
    ('lib/Windows_x86_64/x64/nvsdk_ngx_d_dbg.lib', 'lib/nvsdk_ngx_d_dbg.lib'),  # /MDd
    ('lib/Windows_x86_64/rel/nvngx_dlss.dll', 'bin/nvngx_dlss.dll'),            # super resolution
    ('lib/Windows_x86_64/rel/nvngx_dlssd.dll', 'bin/nvngx_dlssd.dll'),          # ray reconstruction
]


def IsInstalled():
    return all(os.path.isfile(os.path.join(DLSS_LOCAL_PATH, local)) for _, local in FILES)


def Download():
    print(f'Descargando NVIDIA DLSS SDK {DLSS_VERSION} en {DLSS_LOCAL_PATH}...')
    print('  El SDK esta bajo la licencia NVIDIA RTX SDKs (se guarda en vendor/DLSS/LICENSE.txt).')
    for remote, local in FILES:
        target = os.path.join(DLSS_LOCAL_PATH, local)
        if os.path.isfile(target):
            continue
        os.makedirs(os.path.dirname(target), exist_ok=True)
        print(f'  {remote}')
        request = urllib.request.Request(f'{DLSS_RAW_URL}/{remote}', headers={'User-Agent': 'Lunex-Setup'})
        with urllib.request.urlopen(request) as response, open(target + '.part', 'wb') as out:
            while True:
                chunk = response.read(1 << 20)
                if not chunk:
                    break
                out.write(chunk)
        os.replace(target + '.part', target)
    print('  DLSS SDK listo')


def CheckDLSSSDK():
    if IsInstalled():
        print(f'  DLSS SDK encontrado en {DLSS_LOCAL_PATH}')
        return True
    try:
        Download()
        return True
    except Exception as e:
        print(f'  No se pudo descargar el DLSS SDK ({e}); el motor compila sin DLSS')
        return False


if __name__ == '__main__':
    os.chdir(os.path.join(os.path.dirname(os.path.realpath(__file__)), '..'))
    sys.exit(0 if CheckDLSSSDK() else 1)
