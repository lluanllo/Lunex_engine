"""Output of the setup: numbered steps, and what went right or wrong (ASCII only: any console shows it)."""
import sys

_step = [0, 0]


def begin(total):
    _step[1] = total


def step(title):
    _step[0] += 1
    print(f"\n[{_step[0]}/{_step[1]}] {title}", flush=True)


def ok(text):
    print(f"  OK    {text}", flush=True)


def info(text):
    print(f"        {text}", flush=True)


def warn(text):
    print(f"  AVISO {text}", flush=True)


class SetupError(Exception):
    """A step that cannot go on: the message says what to do."""


def fail(text):
    raise SetupError(text)


def banner(text):
    line = "=" * 64
    print(f"{line}\n  {text}\n{line}", flush=True)


def flush():
    sys.stdout.flush()
