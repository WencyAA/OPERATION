cmake_minimum_required(VERSION 3.8)
project(move_program)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Find dependencies
find_package(ament_cmake REQUIRED)
find_package(ament_cmake_python REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rclpy REQUIRED)
find_package(tf2 REQUIRED)
find_package(tf2_ros REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(tf2_geometry_msgs REQUIRED)
find_package(std_srvs REQUIRED)
find_package(move_program_interfaces REQUIRED)

# Optional dependencies (for robot control - not needed for drawer_manager)
find_package(moveit_ros_planning_interface QUIET)
find_package(xarm_api QUIET) 
find_package(xarm_sdk QUIET)
find_package(xarm_msgs QUIET)
find_package(realsense2_camera_msgs QUIET)
find_package(serial QUIET)

# Only build C++ executables if dependencies are available
if(moveit_ros_planning_interface_FOUND AND xarm_sdk_FOUND)
  message(STATUS "Building C++ executables (robot control)")
  
  # Add executables
  add_executable(move_program src/move_program.cpp)
  add_executable(arduino_action_control src/arduino_action_control.cpp)

  # Include directories for move_program
  target_include_directories(move_program PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
  target_compile_features(move_program PUBLIC c_std_99 cxx_std_17)

  # Include directories for arduino_action_control
  target_include_directories(arduino_action_control PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
  target_compile_features(arduino_action_control PUBLIC c_std_99 cxx_std_17)

  # Link dependencies for move_program
  ament_target_dependencies(
    move_program
    "moveit_ros_planning_interface"
    "rclcpp"
    "tf2"
    "tf2_ros"
    "geometry_msgs"
    "tf2_geometry_msgs"
    "std_srvs"
    "xarm_api"
    "xarm_msgs"
    "xarm_sdk"
    "realsense2_camera_msgs"
  )

  # Link dependencies for arduino_action_control
  ament_target_dependencies(
    arduino_action_control
    "moveit_ros_planning_interface"
    "rclcpp"
    "tf2"
    "tf2_ros"
    "geometry_msgs"
    "tf2_geometry_msgs"
    "std_srvs"
    "xarm_api"
    "xarm_msgs"
    "xarm_sdk"
    "realsense2_camera_msgs"
  )

  # Install C++ targets
  install(TARGETS move_program arduino_action_control
    DESTINATION lib/${PROJECT_NAME})
else()
  message(WARNING "Skipping C++ executables - xarm dependencies not found")
  message(STATUS "Python scripts (including drawer_manager) will still be installed")
endif()

# Install the data folder
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/data
        DESTINATION share/${PROJECT_NAME}/
)

# Install Python scripts (these always work, no xarm needed)
install(PROGRAMS
  move_program/capture_pose.py
  move_program/bottle_detector.py
  move_program/grasp_planner.py
  move_program/xarm_teleop.py
  move_program/click_and_go.py
  move_program/conveyor_controller.py
  move_program/conveyor_motion_detector.py
  move_program/relay_bounding_box.py
  move_program/pick_plate.py
  move_program/drawer_manager.py
  DESTINATION lib/${PROJECT_NAME}
)

install(DIRECTORY
        config
        DESTINATION share/${PROJECT_NAME}/
)

# Install Python packages
ament_python_install_package(${PROJECT_NAME})

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  set(ament_cmake_cpplint_FOUND TRUE)
  set(ament_cmake_copyright_FOUND TRUE)
  ament_lint_auto_find_test_dependencies()
endif()

ament_package()
