"""Compares a rendered picture with its reference: python scripts/ComparePictures.py <picture> <reference> [<difference.png>]

Fails (exit code 1) when more than MAX_CHANGED of the pixels differ by more than TOLERANCE in any channel.
Two runs on the same Mesa give the same bytes: the margin is for a new version of it. When a change of the
picture is intended, look at both and replace the reference with the picture of the run.
"""
import sys

import numpy as np
from PIL import Image

TOLERANCE = 12       # of 255
MAX_CHANGED = 0.002  # part of the picture


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    picture, reference = (np.asarray(Image.open(p).convert("RGB")).astype(np.int16) for p in sys.argv[1:3])
    if picture.shape != reference.shape:
        sys.exit(f"pictures: the size changed, {reference.shape[1::-1]} -> {picture.shape[1::-1]}")
    difference = np.abs(picture - reference)
    changed = (difference.max(axis=2) > TOLERANCE).mean()
    print(f"pictures: {changed:.3%} of the pixels changed (up to {MAX_CHANGED:.1%} allowed), "
          f"mean difference {difference.mean():.3f}, largest {difference.max()}")
    if len(sys.argv) > 3:
        Image.fromarray(np.clip(difference * 4, 0, 255).astype(np.uint8)).save(sys.argv[3])
    sys.exit(1 if changed > MAX_CHANGED else 0)


main()
