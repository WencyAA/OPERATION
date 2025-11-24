cmake_minimum_required(VERSION 3.8)
project(grasp_tracker)

add_compile_options(-std=c++17)
add_compile_options(-O3 -Wextra -Wdeprecated -fPIC)
set(CMAKE_CXX_STANDARD 17)

# if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
#   add_compile_options(-Wall -Wextra -Wpedantic)
# endif()

# Find dependencies
find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rclcpp_action REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(vision_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(cv_bridge REQUIRED)
find_package(message_filters REQUIRED)
find_package(tf2_ros REQUIRED)
find_package(tf2_eigen REQUIRED)
find_package(tf2_geometry_msgs REQUIRED)
find_package(visualization_msgs REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(rosidl_default_generators REQUIRED)

# Generate action interfaces
rosidl_generate_interfaces(${PROJECT_NAME}
  "action/GetGraspCandidates.action"
  "action/TrackGrasp.action"
  DEPENDENCIES geometry_msgs
)

# Find PCL
find_package(PCL REQUIRED COMPONENTS common io kdtree features segmentation)
find_package(pcl_conversions REQUIRED)
include_directories(${PCL_INCLUDE_DIRS})
link_directories(${PCL_LIBRARY_DIRS})
add_definitions(${PCL_DEFINITIONS})

# Find OpenCV
find_package(OpenCV REQUIRED)
include_directories(${OpenCV_INCLUDE_DIRS})

# Find Eigen
find_package(Eigen3 REQUIRED)
include_directories(${EIGEN3_INCLUDE_DIR})

# Enable TensorRT backend in third-party inference_core
set(ENABLE_TENSORRT ON)

add_subdirectory(third_party/foundationpose_cpp/easy_deploy_tool)
add_subdirectory(third_party/foundationpose_cpp/detection_6d_foundationpose)

# Create the executable (split modules)
add_executable(grasp_tracker_node
  src/main.cpp
  src/grasp_tracker_node.cpp
  src/fp_interface.cpp
  src/rgbd_ring.cpp
  src/fp_tracker.cpp
  src/motion_detector.cpp
  src/depth_ops.cpp
  src/candidates.cpp
  src/viz.cpp
)

# Link libraries
target_link_libraries(grasp_tracker_node
  ${PCL_LIBRARIES}
  ${OpenCV_LIBS}
  detection_6d_foundationpose
  trt_core
)

# Include directories
target_include_directories(grasp_tracker_node PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

# Link dependencies
ament_target_dependencies(grasp_tracker_node
  rclcpp
  rclcpp_action
  sensor_msgs
  vision_msgs
  geometry_msgs
  cv_bridge
  message_filters
  tf2_ros
  tf2_eigen
  tf2_geometry_msgs
  visualization_msgs
  ament_index_cpp
  PCL
  pcl_conversions
)

# Generate dependencies for the actions
rosidl_get_typesupport_target(cpp_typesupport_target
  ${PROJECT_NAME} "rosidl_typesupport_cpp")
target_link_libraries(grasp_tracker_node "${cpp_typesupport_target}")

# Install
install(TARGETS
  grasp_tracker_node
  DESTINATION lib/${PROJECT_NAME}
)

# Install launch files if any
install(DIRECTORY
  launch
  DESTINATION share/${PROJECT_NAME}
)

# Install config files if any
install(DIRECTORY
  config
  DESTINATION share/${PROJECT_NAME}
)

# Install runtime assets (meshes and models) to the share directory
install(DIRECTORY
  meshes
  models
  DESTINATION share/${PROJECT_NAME}
)

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  ament_lint_auto_find_test_dependencies()
endif()

ament_package()
