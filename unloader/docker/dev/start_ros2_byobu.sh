#!/bin/bash

# Start a new Byobu session
byobu new-session -d -s ros2_session

byobu send-keys -t ros2_session:0 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:0 "source /ws/install/setup.bash" C-m
# byobu send-keys -t ros2_session:0 "ros2 launch dishwasher_gazebo xarm6_moveit_gazebo.launch.py" C-m

byobu split-window -v -t ros2_session:0
byobu send-keys -t ros2_session:0.1 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:0.1 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:0.1 "sleep 20" C-m
# byobu send-keys -t ros2_session:0.1 "ros2 launch xarm_moveit_config xarm6_moveit_fake.launch.py add_vacuum_gripper:=true" C-m

byobu new-window -t ros2_session:1 -n 'perception'
byobu send-keys -t ros2_session:1 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:1 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:1 "ros2 launch realsense2_camera rs_launch.py config_file:=/ws/src/perception/config/realsense_config.yaml" C-m

byobu split-window -v -t ros2_session:1
byobu send-keys -t ros2_session:1.1 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:1.1 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:1.1 "ros2 run object_detection detector_node" C-m

byobu split-window -h -t ros2_session:1
byobu send-keys -t ros2_session:1.2 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:1.2 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:1.2 "ros2 run grasp_tracker grasp_tracker_node" C-m
# byobu send-keys -t ros2_session:1.2 "python3 src/perception/object_detection/scripts/export_trt.py -i ../ml_ws/output/inference_model.onnx -o src/perception/object_detection/models/rfdetr.engine" C-m
# byobu send-keys -t ros2_session:1.2 "python3 src/perception/object_detection/scripts/collect_data.py" C-m

byobu split-window -v -t ros2_session:1
byobu send-keys -t ros2_session:1.3 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:1.3 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:1.3 "ros2 run move_program arduino_action_control $ROBOT_IP" C-m

byobu new-window -t ros2_session:2 -n 'manipulation'
byobu send-keys -t ros2_session:2 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:2 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:2 "ros2 launch unloader_moveit_config unloader_driver.launch.py robot_ip:=$ROBOT_IP" C-m

byobu split-window -h -t ros2_session:2
byobu send-keys -t ros2_session:2.1 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:2.1 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:2.1 "ros2 launch unloader_moveit_config unloader_moveit_real.launch.py robot_ip:=$ROBOT_IP" C-m

# byobu split-window -h -t ros2_session:2
# byobu send-keys -t ros2_session:2.2 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
# byobu send-keys -t ros2_session:2.2 "source /ws/install/setup.bash" C-m
# byobu send-keys -t ros2_session:2.2 "ros2 run prompt_server prompt_server_node" C-m

byobu split-window -v -t ros2_session:2
byobu send-keys -t ros2_session:2.3 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:2.3 "source /ws/install/setup.bash" C-m
# byobu send-keys -t ros2_session:2.3 "ros2 launch manipulation_bt manipulation_bt.launch.py robot_ip:=$ROBOT_IP" C-m

byobu new-window -t ros2_session:3 -n 'training'
byobu send-keys -t ros2_session:3 "source /opt/ros/${ROS_DISTRO}/setup.bash" C-m
byobu send-keys -t ros2_session:3 "source /ws/install/setup.bash" C-m
byobu send-keys -t ros2_session:3 "cd /ml_ws" C-m

# Attach to the session
byobu attach-session -t ros2_session
