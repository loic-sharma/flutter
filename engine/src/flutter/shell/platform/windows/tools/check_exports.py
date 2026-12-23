#!/usr/bin/env python3
# Copyright 2013 The Flutter Authors. All rights reserved.
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

"""Checks that a built flutter_windows.dll matches the baseline export set."""

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True

_DUMPBIN_HEADER_RE = re.compile(r"^\s*ordinal\s+hint\s+RVA\s+name\s*$")
_DUMPBIN_EXPORT_RE = re.compile(r"^\s*\d+\s+[0-9A-Fa-f]+\s+(?:[0-9A-Fa-f]+\s+)?([^\s=(]+)")
_VSWHERE_PATH = (r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")


def find_dumpbin(explicit_path=None):
  """Finds dumpbin.exe via explicit path, PATH, or vswhere.exe."""
  if explicit_path:
    if os.path.isfile(explicit_path):
      return explicit_path
    raise FileNotFoundError(f"dumpbin.exe not found at {explicit_path}")

  on_path = shutil.which("dumpbin") or shutil.which("dumpbin.exe")
  if on_path:
    return on_path

  if os.path.isfile(_VSWHERE_PATH):
    try:
      install_path = subprocess.check_output(
          [
              _VSWHERE_PATH,
              "-latest",
              "-products",
              "*",
              "-requires",
              "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
              "-property",
              "installationPath",
          ],
          text=True,
          stderr=subprocess.DEVNULL,
      ).strip()
    except subprocess.CalledProcessError:
      install_path = ""

    if install_path:
      patterns = [
          os.path.join(
              install_path,
              "VC",
              "Tools",
              "MSVC",
              "*",
              "bin",
              "HostX64",
              "x64",
              "dumpbin.exe",
          ),
          os.path.join(
              install_path,
              "VC",
              "Tools",
              "MSVC",
              "*",
              "bin",
              "Hostx64",
              "x64",
              "dumpbin.exe",
          ),
          os.path.join(
              install_path,
              "VC",
              "Tools",
              "MSVC",
              "*",
              "bin",
              "Hostx86",
              "x86",
              "dumpbin.exe",
          ),
      ]
      candidates = []
      for pattern in patterns:
        candidates.extend(glob.glob(pattern))
      if candidates:
        candidates.sort()
        return candidates[-1]

  raise FileNotFoundError(
      "Could not locate dumpbin.exe via PATH or vswhere.exe. "
      "Pass --dumpbin <path> explicitly."
  )


def run_dumpbin(dll_path, dumpbin_path=None):
  """Invokes dumpbin /EXPORTS on dll_path and returns stdout text."""
  if not os.path.isfile(dll_path):
    raise FileNotFoundError(f"DLL not found: {dll_path}")
  exe = find_dumpbin(dumpbin_path)
  result = subprocess.run(
      [exe, "/EXPORTS", dll_path],
      capture_output=True,
      text=True,
      check=False,
  )
  if result.returncode != 0:
    raise RuntimeError(
        f"dumpbin /EXPORTS failed with exit code {result.returncode}:\n"
        f"{result.stdout}\n{result.stderr}"
    )
  return result.stdout


def parse_dumpbin_exports(text):
  """Parses symbol names from raw `dumpbin /EXPORTS` output."""
  symbols = set()
  in_table = False
  for line in text.splitlines():
    if _DUMPBIN_HEADER_RE.match(line):
      in_table = True
      continue
    if not in_table:
      continue
    stripped = line.strip()
    if not stripped:
      continue
    if stripped.startswith("Summary"):
      break
    match = _DUMPBIN_EXPORT_RE.match(line)
    if match:
      sym = match.group(1)
      if sym != "[NONAME]":
        symbols.add(sym)
  return symbols


def parse_exports_text(text):
  """Parses either raw `dumpbin /EXPORTS` output or a canonical symbol list."""
  if any(_DUMPBIN_HEADER_RE.match(line) for line in text.splitlines()):
    return parse_dumpbin_exports(text)

  symbols = set()
  for line in text.splitlines():
    stripped = line.strip()
    if not stripped or stripped.startswith("#"):
      continue
    symbols.add(stripped)
  return symbols


def main(argv=None):
  default_baseline = os.path.join(
      os.path.dirname(os.path.abspath(__file__)), "baseline_exports.txt"
  )
  parser = argparse.ArgumentParser(
      description="Verify DLL export parity against baseline_exports.txt."
  )
  parser.add_argument(
      "--baseline",
      default=default_baseline,
      help=f"Path to baseline exports snapshot (default: {default_baseline}).",
  )
  source_group = parser.add_mutually_exclusive_group(required=True)
  source_group.add_argument(
      "--dll",
      help="Path to flutter_windows.dll to inspect with dumpbin /EXPORTS.",
  )
  source_group.add_argument(
      "--dumpbin-output",
      help="Path to pre-captured `dumpbin /EXPORTS` output file.",
  )
  parser.add_argument(
      "--dumpbin",
      default=None,
      help="Optional explicit path to dumpbin.exe.",
  )
  args = parser.parse_args(argv)

  with open(args.baseline, "r", encoding="utf-8") as f:
    baseline_symbols = parse_exports_text(f.read())

  if not baseline_symbols:
    print(f"ERROR: Baseline file contains 0 symbols: {args.baseline}", file=sys.stderr)
    return 2

  if args.dll:
    actual_text = run_dumpbin(args.dll, args.dumpbin)
  else:
    with open(args.dumpbin_output, "r", encoding="utf-8") as f:
      actual_text = f.read()

  actual_symbols = parse_exports_text(actual_text)

  missing = sorted(baseline_symbols - actual_symbols)
  extra = sorted(actual_symbols - baseline_symbols)

  if not missing and not extra:
    print(f"OK: Export parity verified ({len(actual_symbols)} symbols match "
          f"{args.baseline}).")
    return 0

  print(
      f"ERROR: Export parity mismatch against {args.baseline} "
      f"(baseline={len(baseline_symbols)}, actual={len(actual_symbols)}):",
      file=sys.stderr,
  )
  if missing:
    print(f"\nMissing symbols ({len(missing)}):", file=sys.stderr)
    for sym in missing:
      print(f"  - {sym}", file=sys.stderr)
  if extra:
    print(f"\nExtra symbols ({len(extra)}):", file=sys.stderr)
    for sym in extra:
      print(f"  + {sym}", file=sys.stderr)
  return 1


if __name__ == "__main__":
  sys.exit(main())
