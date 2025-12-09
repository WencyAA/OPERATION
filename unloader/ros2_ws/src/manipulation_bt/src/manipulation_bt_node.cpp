#include <rclcpp/rclcpp.hpp>
#include <behaviortree_cpp_v3/bt_factory.h>
#include <ament_index_cpp/get_package_share_directory.hpp>
#include "manipulation_bt/move_to_pose_node.hpp"
#include "manipulation_bt/move_to_initial_position_node.hpp"
//#include "manipulation_bt/request_grasps_node.hpp"
//#include "manipulation_bt/move_to_pre_pick_pose_node.hpp"
#include "manipulation_bt/initialize_moveit_node.hpp"
//#include "manipulation_bt/servo_pick_node.hpp"
#include "manipulation_bt/clean_error_node.hpp"
#include "manipulation_bt/retreat_node.hpp"
#include "manipulation_bt/move_to_above_bin_pose_node.hpp"
#include "manipulation_bt/descend_to_bin_node.hpp"
#include <fstream>
#include <filesystem>
#include <behaviortree_cpp_v3/loggers/bt_cout_logger.h>
#include <behaviortree_cpp_v3/loggers/bt_file_logger.h>
#include <rclcpp/executors/multi_threaded_executor.hpp>
#include <thread>

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);

  // Create a shared node for all behavior tree nodes, allowing parameters from YAML
  rclcpp::NodeOptions node_options;
  node_options.allow_undeclared_parameters(true);
  node_options.automatically_declare_parameters_from_overrides(true);
  auto shared_node = rclcpp::Node::make_shared("manipulation_bt_node", node_options);
  
  // Get the tree_file parameter if provided (from launch/YAML), else use default
  std::string tree_file;
  if (!shared_node->get_parameter("tree_file", tree_file)) {
    tree_file = "demo.xml";
  }
  
  RCLCPP_INFO(rclcpp::get_logger("manipulation_bt"), "Selected behavior tree file: %s", tree_file.c_str());
  
  // Create a shared move group interface
  auto shared_move_group = std::make_shared<moveit::planning_interface::MoveGroupInterface>(shared_node, "xarm6");
  
  BT::BehaviorTreeFactory factory;
  
  // Register nodes with custom builders that pass both node and move_group
  factory.registerBuilder<MoveToPose>(
      "MoveToPose",
      [&shared_node, &shared_move_group](const std::string& name, const BT::NodeConfiguration& config) {
          return std::make_unique<MoveToPose>(name, config, shared_node, shared_move_group);
      });
      
  factory.registerBuilder<MoveToInitialPosition>(
      "MoveToInitialPosition",
      [&shared_node, &shared_move_group](const std::string& name, const BT::NodeConfiguration& config) {
          return std::make_unique<MoveToInitialPosition>(name, config, shared_node, shared_move_group);
      });

  //factory.registerBuilder<RequestGrasps>(
    //  "RequestGrasps",
    //  [&shared_node](const std::string& name, const BT::NodeConfiguration& config) {
    //      return std::make_unique<RequestGrasps>(name, config, shared_node);
    //  });

  //factory.registerBuilder<MoveToPrePickPose>(
    //  "MoveToPrePickPose",
      //[&shared_node, &shared_move_group](const std::string& name, const BT::NodeConfiguration& config) {
        //  return std::make_unique<MoveToPrePickPose>(name, config, shared_node, shared_move_group);
      //});

  factory.registerBuilder<InitializeMoveIt>(
      "InitializeMoveIt",
      [&shared_node, &shared_move_group](const std::string& name, const BT::NodeConfiguration& config) {
          return std::make_unique<InitializeMoveIt>(name, config, shared_node, shared_move_group);
      });

  //factory.registerBuilder<ServoPick>(
    //  "ServoPick",
      //[&shared_node, &shared_move_group](const std::string& name, const BT::NodeConfiguration& config) {
        //  return std::make_unique<ServoPick>(name, config, shared_node, shared_move_group);
      //});

  factory.registerBuilder<CleanError>(
      "CleanError",
      [&shared_node](const std::string& name, const BT::NodeConfiguration& config) {
          return std::make_unique<CleanError>(name, config, shared_node);
      });

  factory.registerBuilder<Retreat>(
      "Retreat",
      [&shared_node, &shared_move_group](const std::string& name, const BT::NodeConfiguration& config) {
          return std::make_unique<Retreat>(name, config, shared_node, shared_move_group);
      });

  factory.registerBuilder<MoveToAboveBinPose>(
      "MoveToAboveBinPose",
      [&shared_node, &shared_move_group](const std::string& name, const BT::NodeConfiguration& config) {
          return std::make_unique<MoveToAboveBinPose>(name, config, shared_node, shared_move_group);
      });

 factory.registerBuilder<manipulation_bt::DescendToBin>(
      "DescendToBin",
      [&shared_node, &shared_move_group](const std::string& name, const BT::NodeConfiguration& config) {
          return std::make_unique<manipulation_bt::DescendToBin>(name, config, shared_node, shared_move_group);
      });

  // Load tree from file
  std::string package_path = ament_index_cpp::get_package_share_directory("manipulation_bt");
  std::string tree_path = package_path + "/behavior_trees/" + tree_file;
  
  RCLCPP_INFO(rclcpp::get_logger("manipulation_bt"), "Loading behavior tree from: %s", tree_path.c_str());
  
  // Check if the tree file exists
  std::ifstream file_check(tree_path);
  if (!file_check.good()) {
    RCLCPP_ERROR(rclcpp::get_logger("manipulation_bt"), "Behavior tree file not found: %s", tree_path.c_str());
    RCLCPP_ERROR(rclcpp::get_logger("manipulation_bt"), "Available trees in behavior_trees directory:");
    std::string behavior_trees_dir = package_path + "/behavior_trees/";
    for (const auto& entry : std::filesystem::directory_iterator(behavior_trees_dir)) {
      if (entry.path().extension() == ".xml") {
        RCLCPP_ERROR(rclcpp::get_logger("manipulation_bt"), "  - %s", entry.path().filename().c_str());
      }
    }
    rclcpp::shutdown();
    return 1;
  }
  file_check.close();
  
  auto tree = factory.createTreeFromFile(tree_path);

  // Attach loggers
  BT::StdCoutLogger logger_cout(tree);
  BT::FileLogger logger_file(tree, "/tmp/bt_trace.fbl");
  
  RCLCPP_INFO(rclcpp::get_logger("manipulation_bt"), "Behavior tree loaded successfully");

  // Spin a MultiThreadedExecutor in the background to service ROS communications
  rclcpp::executors::MultiThreadedExecutor exec;
  exec.add_node(shared_node);
  std::thread spinner([&exec]() { exec.spin(); });

  // Execute the behavior tree once
  RCLCPP_INFO(rclcpp::get_logger("manipulation_bt"), "Executing behavior tree once...");
  auto result = tree.tickRoot();
  
  RCLCPP_INFO(rclcpp::get_logger("manipulation_bt"), "Behavior tree execution completed with result: %d", static_cast<int>(result));
  
  // Clean up before shutdown
  RCLCPP_INFO(rclcpp::get_logger("manipulation_bt"), "Cleaning up...");
  exec.cancel();
  if (spinner.joinable()) spinner.join();
  
  // Give some time for cleanup
  rclcpp::sleep_for(std::chrono::milliseconds(100));
  
  rclcpp::shutdown();
  return 0;
}
