"""Running programs and downloading files (standard library only: the setup needs nothing installed with pip)."""
import os
import shutil
import subprocess
import urllib.request

import console


def run(args, cwd=None, check=True, quiet=False, env=None):
    """Runs a program; its output goes to the console unless quiet. Returns the exit code."""
    out = subprocess.DEVNULL if quiet else None
    code = subprocess.call(args, cwd=cwd, stdout=out, stderr=out if quiet else None, env=env)
    if check and code != 0:
        console.fail(f"fallo: {' '.join(str(a) for a in args)} (codigo {code})")
    return code


def output(args, cwd=None):
    """The text a program prints (empty when it cannot run)."""
    try:
        return subprocess.run(args, cwd=cwd, capture_output=True, text=True, errors="replace").stdout.strip()
    except OSError:
        return ""


def which(program, extra_dirs=()):
    """A program on the PATH, or in one of extra_dirs (programs installed by this run are not on its PATH yet)."""
    found = shutil.which(program)
    if found:
        return found
    for d in extra_dirs:
        for name in (program, program + ".exe"):
            candidate = os.path.join(d, name)
            if os.path.isfile(candidate):
                return candidate
    return None


def download(url, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    request = urllib.request.Request(url, headers={"User-Agent": "Lunex-Setup"})
    with urllib.request.urlopen(request) as response, open(target + ".part", "wb") as out:
        total = int(response.headers.get("content-length") or 0)
        done = 0
        while True:
            chunk = response.read(1 << 20)
            if not chunk:
                break
            out.write(chunk)
            done += len(chunk)
            if total:
                print(f"\r        {done * 100 // total:3d}%  ({done >> 20} / {total >> 20} MB)", end="", flush=True)
    if total:
        print()
    os.replace(target + ".part", target)
