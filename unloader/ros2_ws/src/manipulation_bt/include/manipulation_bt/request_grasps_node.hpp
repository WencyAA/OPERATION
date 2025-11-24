#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <geometry_msgs/msg/pose_array.hpp>
#include <geometry_msgs/msg/pose.hpp>
#include <geometry_msgs/msg/vector3.hpp>
#include <rclcpp/rclcpp.hpp>
#include <rclcpp_action/rclcpp_action.hpp>
#include <grasp_tracker/action/get_grasp_candidates.hpp>

class RequestGrasps : public BT::SyncActionNode {
public:
  using GetGraspCandidates = grasp_tracker::action::GetGraspCandidates;
  using GoalHandle = rclcpp_action::ClientGoalHandle<GetGraspCandidates>;

  RequestGrasps(const std::string& name, const BT::NodeConfiguration& config,
                std::shared_ptr<rclcpp::Node> node)
      : BT::SyncActionNode(name, config), node_(node) {
    client_ = rclcpp_action::create_client<GetGraspCandidates>(node_, "get_grasp_candidates");
  }

  static BT::PortsList providedPorts() {
    return {
      BT::OutputPort<geometry_msgs::msg::PoseArray>("poses"),
      BT::OutputPort<bool>("moving"),
      BT::OutputPort<std::string>("object_class"),
      BT::OutputPort<geometry_msgs::msg::Pose>("bbox_pose"),
      BT::OutputPort<geometry_msgs::msg::Vector3>("bbox_dimensions")
    };
  }

  BT::NodeStatus tick() override;

private:
  std::shared_ptr<rclcpp::Node> node_;
  rclcpp_action::Client<GetGraspCandidates>::SharedPtr client_;
};