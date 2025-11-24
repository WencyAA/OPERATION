#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <moveit/move_group_interface/move_group_interface.h>
#include <rclcpp/rclcpp.hpp>
#include <std_srvs/srv/set_bool.hpp>

class MoveToInitialPosition : public BT::SyncActionNode
{
public:
  MoveToInitialPosition(
      const std::string &name,
      const BT::NodeConfiguration &config,
      std::shared_ptr<rclcpp::Node> node,
      std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
      : BT::SyncActionNode(name, config), node_(node), logger_(rclcpp::get_logger("move_to_initial_position")), move_group_(move_group) {
        gripper_client_ = node_->create_client<std_srvs::srv::SetBool>("gripper_control");
      }
  
  ~MoveToInitialPosition() {
      // Clean up MoveGroup before destruction
      if (move_group_) {
          move_group_.reset();
      }
  }

  static BT::PortsList providedPorts()
  {
    return {};
  }

  BT::NodeStatus tick() override;

private:
  std::shared_ptr<rclcpp::Node> node_;
  rclcpp::Logger logger_;
  std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
  rclcpp::Client<std_srvs::srv::SetBool>::SharedPtr gripper_client_;
};
