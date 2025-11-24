#include "manipulation_bt/move_to_pose_node.hpp"
#include <sstream>
#include <sensor_msgs/msg/joint_state.hpp>

BT::NodeStatus MoveToPose::tick()
{
    // Ensure robot state is available before proceeding
    if (!move_group_->getCurrentState()) {
        RCLCPP_ERROR(logger_, "[MoveToPose] Robot state not available, waiting...");
        rclcpp::sleep_for(std::chrono::milliseconds(2000));
        if (!move_group_->getCurrentState()) {
            RCLCPP_ERROR(logger_, "[MoveToPose] Robot state still not available after waiting");
            return BT::NodeStatus::FAILURE;
        }
    }
    
    // For now, use a hardcoded pose for testing
    geometry_msgs::msg::Pose target_pose;
    target_pose.position.x = 0.2;
    target_pose.position.y = -0.03;
    target_pose.position.z = 0.56;
    target_pose.orientation.x = 0.9537;
    target_pose.orientation.y = 0.0;
    target_pose.orientation.z = 0.3007;
    target_pose.orientation.w = 0.0;
    
    RCLCPP_INFO(logger_, "[MoveToPose] Moving to hardcoded pose: x=%.2f, y=%.2f, z=%.2f", 
                target_pose.position.x, target_pose.position.y, target_pose.position.z);

    // Set the target pose
    move_group_->setPoseTarget(target_pose);
    
    // Check if target is reachable
    moveit::core::MoveItErrorCode reachable = move_group_->setPoseTarget(target_pose);
    if (reachable != moveit::core::MoveItErrorCode::SUCCESS) {
        RCLCPP_ERROR(logger_, "[MoveToPose] Target pose is not reachable: %d", reachable.val);
        return BT::NodeStatus::FAILURE;
    }
    
    // Plan to the target
    moveit::planning_interface::MoveGroupInterface::Plan plan;
    moveit::core::MoveItErrorCode plan_result = move_group_->plan(plan);
    
    RCLCPP_INFO(logger_, "[MoveToPose] Planning result: %d", plan_result.val);
    
    if (plan_result == moveit::core::MoveItErrorCode::SUCCESS)
    {
        RCLCPP_INFO(logger_, "[MoveToPose] Planning succeeded. Executing plan...");
        auto result = move_group_->move();
        if (result == moveit::core::MoveItErrorCode::SUCCESS)
        {
            RCLCPP_INFO(logger_, "[MoveToPose] Move to target pose succeeded.");
            return BT::NodeStatus::SUCCESS;
        }
        else
        {
            RCLCPP_ERROR(logger_, "[MoveToPose] Move execution failed: %d", result.val);
            return BT::NodeStatus::FAILURE;
        }
    }
    else
    {
        RCLCPP_ERROR(logger_, "[MoveToPose] Planning to target pose failed with error code: %d", plan_result.val);
    
        return BT::NodeStatus::FAILURE;
    }
}
