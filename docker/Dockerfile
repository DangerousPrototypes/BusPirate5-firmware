# maintainer @wyattearp
FROM debian:trixie-slim

SHELL ["/bin/bash", "-c"]

RUN apt-get update \
    && apt-get install --yes --no-install-recommends \
        ca-certificates \
        python3 \
        cmake \
        build-essential \
        git \
        gcc-arm-none-eabi \
        libnewlib-arm-none-eabi \
        libstdc++-arm-none-eabi-newlib \
        sudo \
        gdb-multiarch \
        openocd \
        tio \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/* /tmp/* /var/tmp/* \
    && git config --system --add safe.directory '*'

# Builds picotool inside the SDK so the CMake files work offline
# https://github.com/raspberrypi/pico-sdk/pull/1820#issuecomment-2291371915
# If the SDK version changes, update the tag here and the picotool_DIR below.
RUN git clone --branch 2.1.0 --recurse-submodules https://github.com/raspberrypi/pico-sdk.git /opt/pico-sdk \
    && mkdir -p /opt/pico-sdk/build \
    && cd /opt/pico-sdk/build \
    && cmake ../ \
    && make picotoolBuild \
    && cmake --install .

ENV picotool_DIR=/opt/pico-sdk/build/_deps/picotool/
ENV PICO_SDK_PATH=/opt/pico-sdk/

# modified from here
# https://code.visualstudio.com/remote/advancedcontainers/add-nonroot-user#_creating-a-nonroot-user
ARG USERNAME=build
ARG USER_UID=1000
ARG USER_GID=1000

RUN groupadd --gid "${USER_GID}" "${USERNAME}" \
    && useradd --uid "${USER_UID}" --gid "${USER_GID}" -m "${USERNAME}" -G dialout -s /usr/bin/bash \
    && echo "${USERNAME} ALL = (root) NOPASSWD:ALL" > /etc/sudoers.d/"${USERNAME}" \
    && chmod 0440 /etc/sudoers.d/"${USERNAME}"

USER $USERNAME

COPY entrypoint.sh /.

ENTRYPOINT [ "/entrypoint.sh" ]
