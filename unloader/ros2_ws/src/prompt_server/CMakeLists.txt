cmake_minimum_required(VERSION 3.8)
project(prompt_server)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rclcpp_action REQUIRED)
find_package(rosidl_default_generators REQUIRED)
find_package(Curses REQUIRED)

# Generate actions
rosidl_generate_interfaces(${PROJECT_NAME}
  "action/Prompt.action"
)

ament_export_dependencies(rosidl_default_runtime)

add_library(prompt_util SHARED src/prompt_util.cpp)
ament_target_dependencies(prompt_util rclcpp rclcpp_action)

add_executable(prompt_server_node src/prompt_server_node.cpp)
ament_target_dependencies(prompt_server_node rclcpp rclcpp_action)

# Link action typesupport (cpp)
rosidl_get_typesupport_target(cpp_typesupport_target
  ${PROJECT_NAME} "rosidl_typesupport_cpp")
target_link_libraries(prompt_server_node "${cpp_typesupport_target}")

target_link_libraries(prompt_util "${cpp_typesupport_target}")

# Link ncurses for prompt server UI
if(CURSES_FOUND)
  target_link_libraries(prompt_server_node ${CURSES_LIBRARIES})
  target_include_directories(prompt_server_node PRIVATE ${CURSES_INCLUDE_DIR})
endif()

# Export headers
target_include_directories(prompt_util PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)

install(TARGETS
  prompt_server_node
  RUNTIME DESTINATION lib/${PROJECT_NAME}
)

install(TARGETS
  prompt_util
  EXPORT export_prompt_server
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib
)

install(DIRECTORY include/
  DESTINATION include)

# Export targets so downstream can link imported target 'prompt_util'
ament_export_targets(export_prompt_server HAS_LIBRARY_TARGET)

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  ament_lint_auto_find_test_dependencies()
endif()

ament_export_include_directories(include)
ament_export_libraries(prompt_util)
ament_package()