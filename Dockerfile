FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y \
    mingw-w64 \
    cmake \
    make \
    git \
    build-essential \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
