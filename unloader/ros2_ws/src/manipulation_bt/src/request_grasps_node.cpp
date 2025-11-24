#include "manipulation_bt/request_grasps_node.hpp"

using namespace std::chrono_literals;

BT::NodeStatus RequestGrasps::tick() {
  RCLCPP_INFO(node_->get_logger(), "[RequestGrasps] Waiting for get_grasp_candidates action server...");
  if (!client_->wait_for_action_server(std::chrono::seconds(2))) {
    RCLCPP_ERROR(node_->get_logger(), "[RequestGrasps] get_grasp_candidates action server not available");
    return BT::NodeStatus::FAILURE;
  }

  auto goal_msg = GetGraspCandidates::Goal();
  RCLCPP_INFO(node_->get_logger(), "[RequestGrasps] Sending goal to get_grasp_candidates");

  // Send goal and wait for goal handle using background executor
  auto goal_future = client_->async_send_goal(goal_msg);
  if (goal_future.wait_for(5s) != std::future_status::ready) {
    RCLCPP_ERROR(node_->get_logger(), "[RequestGrasps] Timed out waiting for goal response");
    return BT::NodeStatus::FAILURE;
  }
  auto goal_handle = goal_future.get();
  if (!goal_handle) {
    RCLCPP_ERROR(node_->get_logger(), "[RequestGrasps] Goal was rejected by server");
    return BT::NodeStatus::FAILURE;
  }

  // Wait for result
  RCLCPP_INFO(node_->get_logger(), "[RequestGrasps] Waiting for result...");
  auto result_future = client_->async_get_result(goal_handle);
  if (result_future.wait_for(10s) != std::future_status::ready) {
    RCLCPP_ERROR(node_->get_logger(), "[RequestGrasps] Timed out waiting for action result");
    return BT::NodeStatus::FAILURE;
  }
  auto wrapped_result = result_future.get();
  if (wrapped_result.code != rclcpp_action::ResultCode::SUCCEEDED) {
    RCLCPP_ERROR(node_->get_logger(), "[RequestGrasps] Action result not successful (code=%d)", static_cast<int>(wrapped_result.code));
    return BT::NodeStatus::FAILURE;
  }

  const auto& poses = wrapped_result.result->poses;
  const bool moving = wrapped_result.result->moving;
  const std::string object_class = wrapped_result.result->class_id;
  const auto bbox_pose = wrapped_result.result->bbox_pose;
  const auto bbox_dims = wrapped_result.result->bbox_dimensions;
  RCLCPP_INFO(node_->get_logger(), "[RequestGrasps] Received %zu grasp poses (moving=%s)", poses.poses.size(), moving ? "true" : "false");

  setOutput("poses", poses);
  setOutput("moving", moving);
  setOutput("object_class", object_class);
  setOutput("bbox_pose", bbox_pose);
  setOutput("bbox_dimensions", bbox_dims);
  RCLCPP_INFO(node_->get_logger(), "[RequestGrasps] Output poses and moving set. Succeeding node.");
  return BT::NodeStatus::SUCCESS;
}