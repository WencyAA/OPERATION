#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <moveit/move_group_interface/move_group_interface.h>
#include <rclcpp/rclcpp.hpp>
#include <geometry_msgs/msg/pose.hpp>
#include <geometry_msgs/msg/pose_stamped.hpp>
#include <vector>
#include <string>
#include <unordered_map>
#include <optional>

// Moves the TCP to a pre-place pose above a bin.
// Inputs:
//  - bin_id: which bin index to place to (0/1 expected by current logic)
//  - place_count: number of items already placed in this bin; influences X offset
class MoveToAboveBinPose : public BT::SyncActionNode {
public:
  MoveToAboveBinPose(const std::string& name,
                     const BT::NodeConfiguration& config,
                     std::shared_ptr<rclcpp::Node> node,
                     std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
      : BT::SyncActionNode(name, config), node_(std::move(node)), move_group_(std::move(move_group)),
        logger_(rclcpp::get_logger("move_to_above_bin_pose")) {
    loadObjectPositionsFromParams();
  }

  static BT::PortsList providedPorts() {
    return {
      // The picked object's class identifier
      BT::InputPort<std::string>("object_class"),
      // Option 1: an array of counts, one per bin
      BT::InputPort<std::vector<int>>("place_counts"),
      // Option 2: single count for backwards compatibility
      BT::InputPort<int>("place_count"),
      // Attached pose: TCP pose in object frame (T_obj_tcp)
      BT::InputPort<geometry_msgs::msg::Pose>("attached_pose"),
      // Output the chosen bin id for downstream nodes
      BT::OutputPort<int>("bin_id")
    };
  }

  BT::NodeStatus tick() override;

private:
  std::shared_ptr<rclcpp::Node> node_;
  std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
  rclcpp::Logger logger_;
  rclcpp::Publisher<geometry_msgs::msg::PoseStamped>::SharedPtr target_pose_pub_;
  std::unordered_map<std::string, int> class_to_bin_map_;
  bool map_initialized_{false};
  void ensureMappingInitialized();

  struct BinPosition {
    double x{0.0};
    double y{0.0};
  };
  std::unordered_map<std::string, BinPosition> object_positions_;
  std::vector<std::string> ordered_labels_;
  bool object_positions_loaded_{false};
  void loadObjectPositionsFromParams();
};

