# Copyright (c) 2026 zk26
# SPDX-License-Identifier: GPL-2.0-or-later
# Modified for ikeback on 2026-12-07: align package metadata with the repository license.

import setuptools

with open("README.md", "r", encoding="utf-8") as fh:
    long_description = fh.read()

setuptools.setup(
    name="ikeback",
    version="0.1.0",
    author="zk26",
    description="ikeback WebAPI client",
    long_description=long_description,
    long_description_content_type="text/markdown",
    url="https://github.com/zk26/ikeback",
    license="GPL-2.0-or-later",
    packages=setuptools.find_packages(),
    classifiers=[
        "Programming Language :: Python :: 3",
        "License :: OSI Approved :: GNU General Public License v2 or later (GPLv2+)",
        "Operating System :: OS Independent",
    ],
    python_requires='>=3.2',
)
