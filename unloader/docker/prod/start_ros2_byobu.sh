#!/bin/bash

# Start a new Byobu session
byobu new-session -d -s ros2_session

# Window 1: xArm6 driver launch toi publish joint positions
# byobu new-window -t ros2_session:0 -n 'xarm_driver'
byobu send-keys -t ros2_session:0 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:0 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:0 "ros2 launch xarm_api xarm6_driver.launch.py robot_ip:=$ROBOT_IP" C-m

# Window 2: Joy node and teleop
byobu new-window -t ros2_session:1 -n 'joy_node_and_teleop'
byobu send-keys -t ros2_session:1 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:1 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:1 "ros2 run joy joy_node --ros-args --params-file joy_config.yaml" C-m

# Split the window horizontally
byobu split-window -h -t ros2_session:1
byobu send-keys -t ros2_session:1.1 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:1.1 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:1.1 "ros2 run move_program xarm_teleop.py" C-m

# Window 3: Gripper control
byobu new-window -t ros2_session:2 -n 'gripper_control'
byobu send-keys -t ros2_session:2 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:2 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:2 "ros2 run move_program gripper_control $ROBOT_IP" C-m

# Window 4: Realsense
byobu new-window -t ros2_session:3 -n 'realsense'
byobu send-keys -t ros2_session:3 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:3 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:3 "ros2 launch realsense2_camera rs_launch.py config_file:=/ws/src/moveit_pick_place/config/realsense_config.yaml camera_name:=camera" C-m

# Split the window horizontally
byobu split-window -h -t ros2_session:3
byobu send-keys -t ros2_session:3.1 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:3.1 "source /ws/install/setup.bash" C-m


# Window 5: Static transform
byobu new-window -t ros2_session:4 -n 'static transform for camera'
byobu send-keys -t ros2_session:4 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:4 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:4 "ros2 run tf2_ros static_transform_publisher 0.06746 -0.0175 0.0237 0 -1.5708 3.1415 link_eef camera_link" C-m

# Window 6: Pick and Place
byobu new-window -t ros2_session:5 -n 'grasp_poses'
byobu send-keys -t ros2_session:5 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:5 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:5 "ros2 launch moveit_pick_place robot_moveit_real.launch.py robot_ip:=$ROBOT_IP" C-m

byobu split-window -v -t ros2_session:5
byobu send-keys -t ros2_session:5.1 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:5.1 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:5.1 "ros2 run moveit_pick_place grasp_node" C-m

byobu split-window -h -t ros2_session:5
byobu send-keys -t ros2_session:5.2 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:5.2 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:5.2 "ros2 launch moveit_pick_place pick_place.launch.py" C-m

# Window 10: Terminal UI
byobu new-window -t ros2_session:6 -n 'ui'
byobu send-keys -t ros2_session:6 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:6 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:6 "ros2 run moveit_pick_place prompt_server_node" C-m

# Attach to the session
byobu attach-session -t ros2_session
