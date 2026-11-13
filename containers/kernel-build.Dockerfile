# SPDX-License-Identifier: MIT
FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends \
    bc bison build-essential ca-certificates cpio file flex git kmod \
    libelf-dev libssl-dev pkg-config python3 rsync xz-utils \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /work
