cmake_minimum_required(VERSION 3.8)
project(manipulation_bt)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# find dependencies
find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rclcpp_action REQUIRED)
find_package(std_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(trajectory_msgs REQUIRED)
find_package(std_srvs REQUIRED)
find_package(behaviortree_cpp_v3 REQUIRED)
find_package(moveit_ros_planning_interface REQUIRED)
find_package(moveit_ros_planning REQUIRED)
find_package(moveit_core REQUIRED)
find_package(moveit_servo REQUIRED)
find_package(ament_index_cpp REQUIRED)
#find_package(grasp_tracker REQUIRED)
#find_package(prompt_server REQUIRED)
find_package(xarm_msgs REQUIRED)
find_package(tf2_ros REQUIRED)
find_package(controller_manager_msgs REQUIRED)
# 🆕 NEW: Add this line
find_package(move_program_interfaces REQUIRED)

# Create the executable
add_executable(manipulation_bt_node
  src/manipulation_bt_node.cpp
  src/move_to_pose_node.cpp
  src/move_to_initial_position_node.cpp
  #src/request_grasps_node.cpp
  #src/move_to_pre_pick_pose_node.cpp
  src/initialize_moveit_node.cpp
  #src/servo_pick_node.cpp
  src/clean_error_node.cpp
  src/retreat_node.cpp
  src/move_to_above_bin_pose_node.cpp
  src/descend_to_bin_node.cpp)

# Include directories
target_include_directories(manipulation_bt_node PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

# Link dependencies
ament_target_dependencies(manipulation_bt_node
  rclcpp
  rclcpp_action
  std_msgs
  moveit_ros_planning_interface
  moveit_ros_planning
  moveit_servo
  geometry_msgs
  trajectory_msgs
  std_srvs
  behaviortree_cpp_v3
  ament_index_cpp
  #grasp_tracker
  #prompt_server
  xarm_msgs
  controller_manager_msgs
  tf2_ros
  # 🆕 NEW: Add this line
  move_program_interfaces
)

# Install
install(TARGETS
  manipulation_bt_node
  DESTINATION lib/${PROJECT_NAME}
)

# Install behavior tree files
install(DIRECTORY
  launch
  behavior_trees
  config
  DESTINATION share/${PROJECT_NAME}
)

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  # the following line skips the linter which checks for copyrights
  # comment the line when a copyright and license is added to all source files
  set(ament_cmake_copyright_FOUND TRUE)
  # the following line skips cpplint (only works in a git repo)
  # comment the line when this package is in a git repo and when
  # a copyright and license is added to all source files
  set(ament_cmake_cpplint_FOUND TRUE)
  ament_lint_auto_find_test_dependencies()
endif()

ament_package()