cmake_minimum_required(VERSION 3.22)
project(object_detection)

# ── Build settings ────────────────────────────────────────────────────────────
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)         # TensorRT prefers this
# Uncomment if you want explicit GPU arch targeting (e.g. Ampere SM 86 & 87)
# set(CMAKE_CUDA_ARCHITECTURES 86 87)

# ── ROS and OpenCV deps ───────────────────────────────────────────────────────
find_package(ament_cmake          REQUIRED)
find_package(rclcpp               REQUIRED)
find_package(sensor_msgs          REQUIRED)
find_package(vision_msgs          REQUIRED)
find_package(cv_bridge            REQUIRED)
find_package(OpenCV               REQUIRED)
find_package(ament_index_cpp      REQUIRED)

# ── TensorRT & CUDA (system libraries) ────────────────────────────────────────
find_path(TENSORRT_INCLUDE_DIR NvInfer.h
          PATHS /usr/include /usr/local/include /usr/include/x86_64-linux-gnu)
find_library(TENSORRT_LIB         nvinfer)
find_library(TENSORRT_PLUGIN_LIB  nvinfer_plugin)
find_package(CUDAToolkit REQUIRED)   # gives CUDA::cudart
find_package(yaml-cpp REQUIRED)

if (NOT TENSORRT_INCLUDE_DIR OR NOT TENSORRT_LIB)
  message(FATAL_ERROR "TensorRT headers or libs not found ─ check installation.")
endif()

include_directories(
  include                       # if you add headers later
  ${TENSORRT_INCLUDE_DIR}
  ${OpenCV_INCLUDE_DIRS}
)

# ── Target ────────────────────────────────────────────────────────────────────
add_executable(detector_node src/detector_node.cpp)

ament_target_dependencies(detector_node
  rclcpp sensor_msgs vision_msgs cv_bridge ament_index_cpp yaml-cpp)

target_link_libraries(detector_node
  ${OpenCV_LIBRARIES}
  CUDA::cudart
  ${TENSORRT_LIB}
  ${TENSORRT_PLUGIN_LIB}
  yaml-cpp
)

# ── Install rules ────────────────────────────────────────────────────────────
install(TARGETS detector_node
        DESTINATION lib/${PROJECT_NAME})

# Put your launch files, YAML params, and .plan engines beside the package
install(DIRECTORY models
        DESTINATION share/${PROJECT_NAME})

ament_package()
