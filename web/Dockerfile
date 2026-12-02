# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Multi-architecture (linux/amd64 & linux/arm64) personal & intranet self-hosted
# container image for VoxNexus OpenASR Web Studio.
#
# Build from repository root (recommended — includes built-in sample WAVs & SVG logos):
#   docker compose -f web/docker-compose.yml up --build -d
# Or standalone from web/:
#   docker build -t voxnexus-openasr-web -f web/Dockerfile .

FROM python:3.11-slim

ENV DEBIAN_FRONTEND=noninteractive \
    PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1 \
    VOXNEXUS_HOST=0.0.0.0 \
    VOXNEXUS_PORT=7860 \
    VOXNEXUS_MODELS_DIR=/models \
    VOXNEXUS_CACHE_DIR=/tmp/voxnexus_openasr_cache

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
       ca-certificates \
       curl \
       libsndfile1 \
       libgomp1 \
    && find /var/lib/apt/lists -type f -delete

RUN useradd -m -u 1000 -s /bin/bash voxnexus \
    && mkdir -p /app/web /app/assets /app/macos/VoxNexusOpenASR/Resources /models /tmp/voxnexus_openasr_cache \
    && chown -R voxnexus:voxnexus /app /models /tmp/voxnexus_openasr_cache

WORKDIR /app/web

COPY --chown=voxnexus:voxnexus web/requirements.txt /app/web/requirements.txt
RUN pip install --no-cache-dir --upgrade pip \
    && pip install --no-cache-dir -r /app/web/requirements.txt

COPY --chown=voxnexus:voxnexus assets/ /app/assets/
COPY --chown=voxnexus:voxnexus macos/VoxNexusOpenASR/Resources/ /app/macos/VoxNexusOpenASR/Resources/
COPY --chown=voxnexus:voxnexus web/ /app/web/

USER voxnexus
RUN bash /app/web/scripts/fetch-prebuilt-sdk.sh

EXPOSE 7860

CMD ["python3", "/app/web/app.py"]
