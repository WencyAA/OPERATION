# syntax=docker/dockerfile:1.4
FROM unloading-prod:latest

USER root

# Install Gazebo
RUN apt update && apt-get install ros-humble-ros-gz -y

# Install dependencies
RUN pip install torch>=2.0.1 torchvision>=0.15.2 --index-url https://download.pytorch.org/whl/cu128

# RUN pip install faster-coco-eval>=1.6.6 PyYAML tensorboard scipy pycocotools onnx onnxruntime-gpu

RUN pip install rfdetr[onnxexport] numpy==1.26.4

WORKDIR /ws

COPY ros2_ws/src src

RUN apt-get update && apt-get install -y --no-install-recommends \
    ros-humble-rmw-cyclonedds-cpp \
    ros-humble-cyclonedds

RUN apt-get update && apt-get install -y \
    libgoogle-glog-dev

RUN curl -LO https://github.com/CVCUDA/CV-CUDA/releases/download/v0.15.0-beta/cvcuda-lib-0.15.0-cuda12-x86_64-linux.deb && \
    curl -LO https://github.com/CVCUDA/CV-CUDA/releases/download/v0.15.0-beta/cvcuda-dev-0.15.0-cuda12-x86_64-linux.deb && \
    apt install ./cvcuda-lib-0.15.0-cuda12-x86_64-linux.deb ./cvcuda-dev-0.15.0-cuda12-x86_64-linux.deb

RUN source /opt/ros/humble/setup.bash && \
    rosdep update && \
    rosdep install --from-paths . --ignore-src --rosdistro humble -y && \
    rm -rf /var/lib/apt/lists/*

# RUN source /opt/ros/humble/setup.bash && \
#     rm -rf build/ install/ log/ && \
#     colcon build --symlink-install --packages-select xarm_description xarm_msgs xarm_sdk && \
#     colcon build --symlink-install

ENV SHELL /bin/bash
COPY --chmod=0755 docker/dev/setup_ros2.sh /setup_ros2.sh
COPY --chmod=0755 docker/dev/start_ros2_byobu.sh /start_ros2_byobu.sh


USER unloader
ENTRYPOINT ["/setup_ros2.sh"]
# CMD ["bash"]