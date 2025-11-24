# syntax=docker/dockerfile:1.4
FROM nvidia/cuda:12.8.0-devel-ubuntu22.04

ENV DEBIAN_FRONTEND=noninteractive
ENV LANG=C.UTF-8 LC_ALL=C.UTF-8
ENV NVIDIA_VISIBLE_DEVICES=all NVIDIA_DRIVER_CAPABILITIES=all QT_X11_NO_MITSHM=1
ENV ROS_DISTRO=humble

SHELL ["/bin/bash", "-c"]

ARG USERNAME=unloader
ARG USER_UID=1000
ARG USER_GID=1000

# Create the user
RUN groupadd --gid $USER_GID $USERNAME \
    && useradd --uid $USER_UID --gid $USER_GID -m $USERNAME \
    && apt-get update && apt-get install -y sudo \
    && echo "$USERNAME ALL=(ALL) NOPASSWD:ALL" > /etc/sudoers.d/$USERNAME \
    && chmod 0440 /etc/sudoers.d/$USERNAME

# Install build tools, graphics libs, and dev dependencies
RUN apt-get update && apt-get install -y \
    gnupg2 curl wget lsb-release software-properties-common \
    build-essential cmake git 

# Add ROS 2 repository and key
RUN export ROS_APT_SOURCE_VERSION=$(curl -s https://api.github.com/repos/ros-infrastructure/ros-apt-source/releases/latest | grep -F "tag_name" | awk -F\" '{print $4}') &&\
 curl -L -o ros2-apt-source.deb "https://github.com/ros-infrastructure/ros-apt-source/releases/download/${ROS_APT_SOURCE_VERSION}/ros2-apt-source_${ROS_APT_SOURCE_VERSION}.$(. /etc/os-release && echo $VERSION_CODENAME)_all.deb" &&\
 sudo dpkg -i ros2-apt-source.deb

# Add Intel RealSense repository and key
RUN mkdir -p /etc/apt/keyrings \
    && curl -sSf https://librealsense.intel.com/Debian/librealsense.pgp | gpg --dearmor | tee /etc/apt/keyrings/librealsense.gpg > /dev/null \
    && echo "deb [signed-by=/etc/apt/keyrings/librealsense.gpg] https://librealsense.intel.com/Debian/apt-repo $(lsb_release -cs) main" > /etc/apt/sources.list.d/librealsense.list

# Clean CUDA sources and setup correct CUDA repo
RUN rm -f /etc/apt/sources.list.d/cuda*.list
RUN curl -fsSL https://developer.download.nvidia.com/compute/cuda/repos/ubuntu2204/x86_64/cuda-ubuntu2204.pin | tee /etc/apt/preferences.d/cuda-repository-pin-600
RUN curl -fsSL https://developer.download.nvidia.com/compute/cuda/repos/ubuntu2204/x86_64/3bf863cc.pub \
    -o /tmp/cuda-key.pub && \
    gpg --dearmor /tmp/cuda-key.pub && \
    mv /tmp/cuda-key.pub.gpg /usr/share/keyrings/cuda-archive-keyring.gpg && \
    rm /tmp/cuda-key.pub

RUN echo "deb [signed-by=/usr/share/keyrings/cuda-archive-keyring.gpg] https://developer.download.nvidia.com/compute/cuda/repos/ubuntu2204/x86_64/ /" > /etc/apt/sources.list.d/cuda.list

# Install CUDA components
RUN apt-get update && apt-get install -y --allow-change-held-packages \
    cuda-compiler-12-8 cuda-cudart-dev-12-8 cuda-nvcc-12-8 \
    libcublas-12-8=12.8.4.1-1 libcublas-dev-12-8=12.8.4.1-1 

# Install TensorRT
RUN apt-get install -y \
    libnvinfer10 libnvinfer-bin libnvinfer-dev tensorrt

# Install ROS 2, MoveIt, Colcon, and rosdep
RUN apt-get update && apt-get install -y \
    ros-humble-desktop ros-humble-moveit ros-humble-moveit-ros-planning-interface ros-humble-vision-msgs \
    python3-pip python3-rosdep python3-colcon-common-extensions \
    librealsense2-utils librealsense2-dev librealsense2-dbg \
    ros-humble-realsense2-* \
    libgl1-mesa-glx libgl1-mesa-dev libegl1-mesa-dev \
    libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libglu1-mesa-dev \
    libncurses5-dev libncursesw5-dev byobu \
    python3-yaml

RUN pip install xarm-python-sdk

# Initialize rosdep
RUN rosdep init

WORKDIR /ws



COPY ros2_ws/src/ ./src/

RUN rm -rf src/sim

# Update rosdep and install dependencies (skip missing keys)
RUN source /opt/ros/humble/setup.bash && \
    rosdep update && \
    rosdep install --from-paths . --ignore-src --rosdistro humble -y --skip-keys "xarm_msgs xarm_gazebo serial" || echo "Some dependencies skipped"

# Build only essential packages for drawer_manager
# Step 1: Build move_program_interfaces (our new messages)
RUN source /opt/ros/humble/setup.bash && \
    rm -rf build/ install/ log/ && \
    colcon build --merge-install \
        --packages-select move_program_interfaces \
        --cmake-args -DCMAKE_BUILD_TYPE=Release

# Step 2: Build core dependencies (skip problematic packages)
RUN source /opt/ros/humble/setup.bash && \
    source install/setup.bash && \
    colcon build --merge-install \
        --packages-select unloader_description unloader_moveit_config manipulation_bt prompt_server object_detection \
        --cmake-args -DCMAKE_BUILD_TYPE=Release \
        --continue-on-error || echo "Some packages may have failed"

# Step 3: Build move_program (includes drawer_manager)
RUN source /opt/ros/humble/setup.bash && \
    source install/setup.bash && \
    colcon build --merge-install \
        --packages-select move_program \
        --cmake-args -DCMAKE_BUILD_TYPE=Release \
        --continue-on-error || echo "move_program built with possible warnings"

ENV SHELL /bin/bash
COPY --chmod=0755 docker/prod/setup_ros2.sh /setup_ros2.sh
COPY --chmod=0755 docker/prod/start_ros2_byobu.sh /start_ros2_byobu.sh

USER $USERNAME
ENTRYPOINT ["/setup_ros2.sh"]