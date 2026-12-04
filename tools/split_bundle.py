#!/usr/bin/env python3
"""Split a bundle file containing '//// FILE: relative/path' markers into files.

Usage: split_bundle.py BUNDLE OUTDIR
"""
import os
import sys


def main():
    bundle, outdir = sys.argv[1], sys.argv[2]
    cur = None
    buf = []
    count = 0

    def flush():
        nonlocal count
        if cur is None:
            return
        path = os.path.join(outdir, cur)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write("".join(buf).lstrip("\n"))
        count += 1

    with open(bundle) as f:
        for line in f:
            if line.startswith("//// FILE: "):
                flush()
                cur = line[len("//// FILE: "):].strip()
                buf = []
            else:
                buf.append(line)
    flush()
    print(f"{bundle}: wrote {count} files")


if __name__ == "__main__":
    main()
