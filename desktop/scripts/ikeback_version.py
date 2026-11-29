#!/usr/bin/env python3

import argparse
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
VERSION_PATTERN = re.compile(r"^(\d+)\.(\d+)\.(\d+)$")


def read_text(path):
	with path.open("r", encoding="utf-8", newline="") as source:
		return source.read()


def write_text(path, text):
	with path.open("w", encoding="utf-8", newline="") as target:
		target.write(text)


def replace_once(pattern, replacement, text, path):
	updated, count = re.subn(pattern, replacement, text, count=1)
	if count != 1:
		raise SystemExit(f"Cannot update version declaration in {path}")
	return updated


def current_version():
	path = ROOT / "desktop/CMakeLists.txt"
	text = read_text(path)
	parts = []
	for part in ("MAJOR", "MINOR", "PATCH"):
		match = re.search(rf"(?m)^[ \t]*set\(VERSION_{part}[ \t]+(\d+)\)", text)
		if not match:
			raise SystemExit(f"Cannot read VERSION_{part} from {path}")
		parts.append(int(match.group(1)))
	return tuple(parts)


def set_version(version):
	old_version = current_version()
	old_text = ".".join(str(part) for part in old_version)
	new_text = ".".join(str(part) for part in version)
	if old_text == new_text:
		return []

	updates = []

	cmake = ROOT / "desktop/CMakeLists.txt"
	text = read_text(cmake)
	for part, value in zip(("MAJOR", "MINOR", "PATCH"), version):
		text = replace_once(rf"(?m)^([ \t]*set\(VERSION_{part}[ \t]+)\d+\)",
							rf"\g<1>{value})", text, cmake)
	text = replace_once(r"(?m)^([ \t]*# )\d+\.\d+\.\d+( is the current official ikeback release baseline\.)",
						rf"\g<1>{new_text}\g<2>", text, cmake)
	updates.append((cmake, text))

	gradle = ROOT / "mobile/app/build.gradle.kts"
	text = read_text(gradle)
	code_match = re.search(r"(?m)^([ \t]*versionCode[ \t]*=[ \t]*)(\d+)", text)
	if not code_match:
		raise SystemExit(f"Cannot read versionCode from {gradle}")
	code = int(code_match.group(2)) + 1
	text = replace_once(r"(?m)^([ \t]*versionCode[ \t]*=[ \t]*)\d+", rf"\g<1>{code}", text, gradle)
	text = replace_once(r"(?m)^([ \t]*versionName[ \t]*=[ \t]*)\"[^\"]+\"",
						rf'\g<1>"{new_text}"', text, gradle)
	updates.append((gradle, text))

	for relative in (
		".github/workflows/ikeback-release.yml",
		"desktop/scripts/ikeback-installer.nsi",
	):
		path = ROOT / relative
		text = read_text(path)
		if old_text not in text:
			raise SystemExit(f"Cannot find version {old_text} in {path}")
		updates.append((path, text.replace(old_text, new_text)))

	for path, text in updates:
		write_text(path, text)

	return [path for path, text in updates]


def main():
	parser = argparse.ArgumentParser(description="Read or update the canonical ikeback release version.")
	group = parser.add_mutually_exclusive_group()
	group.add_argument("--bump", choices=("major", "minor", "patch"))
	group.add_argument("--set", dest="version")
	parser.add_argument("command", nargs="?", choices=("current",), default="current")
	args = parser.parse_args()

	version = current_version()
	if args.bump:
		major, minor, patch = version
		if args.bump == "major":
			version = (major + 1, 0, 0)
		elif args.bump == "minor":
			version = (major, minor + 1, 0)
		else:
			version = (major, minor, patch + 1)
	elif args.version:
		match = VERSION_PATTERN.fullmatch(args.version)
		if not match:
			parser.error("--set requires a version such as 5.3.4")
		version = tuple(int(part) for part in match.groups())

	if args.bump or args.version:
		for path in set_version(version):
			print(path.relative_to(ROOT).as_posix())
	print(".".join(str(part) for part in version))


if __name__ == "__main__":
	main()
