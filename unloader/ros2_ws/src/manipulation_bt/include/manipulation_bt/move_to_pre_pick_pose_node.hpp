#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <geometry_msgs/msg/pose_array.hpp>
#include <geometry_msgs/msg/pose.hpp>
#include <geometry_msgs/msg/vector3.hpp>
#include <moveit/move_group_interface/move_group_interface.h>
#include <rclcpp/rclcpp.hpp>
#include <moveit_msgs/msg/display_trajectory.hpp>
#include <moveit_msgs/msg/planning_scene.hpp>

class MoveToPrePickPose : public BT::SyncActionNode {
public:
  MoveToPrePickPose(const std::string& name,
                    const BT::NodeConfiguration& config,
                    std::shared_ptr<rclcpp::Node> node,
                    std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
      : BT::SyncActionNode(name, config), node_(node), move_group_(move_group),
        logger_(rclcpp::get_logger("move_to_pre_pick_pose")) {}

  static BT::PortsList providedPorts() {
    return {
      BT::InputPort<geometry_msgs::msg::PoseArray>("poses"),
      BT::InputPort<bool>("prompt_user"),
      BT::InputPort<bool>("publish_trajectory"),
      BT::InputPort<bool>("moving"),
      BT::InputPort<geometry_msgs::msg::Pose>("bbox_pose"),
      BT::InputPort<geometry_msgs::msg::Vector3>("bbox_dimensions"),
      BT::OutputPort<int>("pose_index")
    };
  }

  BT::NodeStatus tick() override;

private:
  std::shared_ptr<rclcpp::Node> node_;
  std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
  rclcpp::Logger logger_;
  rclcpp::Publisher<moveit_msgs::msg::DisplayTrajectory>::SharedPtr display_pub_;
  rclcpp::Publisher<moveit_msgs::msg::PlanningScene>::SharedPtr planning_scene_pub_;
};