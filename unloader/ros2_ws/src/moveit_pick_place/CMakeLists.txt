cmake_minimum_required(VERSION 3.8)
project(moveit_pick_place)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# find dependencies
find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(moveit_ros_planning_interface REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(visualization_msgs REQUIRED)
find_package(vision_msgs REQUIRED)
find_package(cv_bridge REQUIRED)
find_package(OpenCV REQUIRED)
find_package(PCL REQUIRED COMPONENTS common io kdtree features segmentation)
find_package(pcl_conversions REQUIRED)
find_package(tf2 REQUIRED)
find_package(tf2_ros REQUIRED)
find_package(tf2_eigen REQUIRED)
find_package(tf2_geometry_msgs REQUIRED)
find_package(rosidl_default_generators REQUIRED)
# find_package(rosidl_typesupport_cpp REQUIRED)
find_package(action_msgs REQUIRED)
find_package(Curses REQUIRED)
find_package(xarm_msgs REQUIRED)


rosidl_generate_interfaces(${PROJECT_NAME}
  "action/GenerateGrasps.action"
  "action/Prompt.action"
  DEPENDENCIES geometry_msgs vision_msgs
)
include_directories(
  include
  ${OpenCV_INCLUDE_DIRS}
  ${PCL_INCLUDE_DIRS}
)

add_executable(grasp_node src/grasp_node.cpp)

ament_target_dependencies(grasp_node
  rclcpp
  rclcpp_action
  sensor_msgs
  geometry_msgs
  visualization_msgs
  vision_msgs
  cv_bridge
  OpenCV
  PCL
  pcl_conversions
  tf2_geometry_msgs
)

rosidl_get_typesupport_target(cpp_typesupport_target ${PROJECT_NAME} "rosidl_typesupport_cpp")
target_link_libraries(grasp_node
  ${rclcpp_LIBRARIES}
  ${sensor_msgs_LIBRARIES}
  ${tf2_LIBRARIES}
  ${tf2_geometry_msgs_LIBRARIES}
  ${cpp_typesupport_target}
  tf2::tf2
  tf2_ros::tf2_ros
  tf2_eigen::tf2_eigen
)


add_executable(pick_place_node src/pick_place_node.cpp)

ament_target_dependencies(pick_place_node 
  rclcpp
  rclcpp_action
  moveit_ros_planning_interface
  std_msgs
  xarm_msgs
  vision_msgs
)

rosidl_get_typesupport_target(cpp_typesupport_target ${PROJECT_NAME} "rosidl_typesupport_cpp")
target_link_libraries(pick_place_node ${cpp_typesupport_target})

add_executable(prompt_server_node src/prompt_server_node.cpp)
ament_target_dependencies(prompt_server_node
  rclcpp
  rclcpp_action
)
target_link_libraries(prompt_server_node ${CURSES_LIBRARIES} ${cpp_typesupport_target})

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

install(TARGETS
        pick_place_node
        grasp_node
        prompt_server_node
        DESTINATION lib/${PROJECT_NAME})

install(DIRECTORY
        launch
        config
        DESTINATION share/${PROJECT_NAME}/
)

ament_export_dependencies(rosidl_default_runtime)

ament_package()
