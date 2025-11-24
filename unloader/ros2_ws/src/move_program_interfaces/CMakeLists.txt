cmake_minimum_required(VERSION 3.8)
project(move_program_interfaces)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# find dependencies
find_package(ament_cmake REQUIRED)
find_package(rosidl_default_generators REQUIRED)
find_package(action_msgs REQUIRED)
find_package(std_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(vision_msgs REQUIRED)

# Generate interfaces
rosidl_generate_interfaces(${PROJECT_NAME}
  "action/MoveToPoint.action"
  "action/JamConveyor.action"
  "action/ReleaseConveyor.action"
  "msg/DrawerStatus.msg"
  "msg/DrawerArrayStatus.msg"
  "msg/PlacementEvent.msg"
  DEPENDENCIES
  std_msgs
  geometry_msgs
  vision_msgs
  action_msgs
)

ament_package()
