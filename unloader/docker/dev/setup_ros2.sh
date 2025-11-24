#!/bin/bash
# This script sets up ROS2 dependencies and runs byobu to start the ros service

# Store the current user in a variable
USERNAME=$(whoami)

sudo chown -R $USERNAME /ws/
sudo chown -R $USERNAME /ml_ws/

# Add ROS setup commands to .bashrc
echo "source /opt/ros/$ROS_DISTRO/setup.bash" >> /home/$USERNAME/.bashrc
echo "source /ws/install/setup.bash" >> /home/$USERNAME/.bashrc

# Source the .bashrc to apply changes for the current session
source /home/$USERNAME/.bashrc

# Start the ROS2 environment in docker s
/start_ros2_byobu.sh
