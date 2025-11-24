#include "manipulation_bt/move_to_initial_position_node.hpp"
#include <moveit/robot_state/conversions.h>

BT::NodeStatus MoveToInitialPosition::tick()
{
    // Ensure gripper is OFF (best-effort, non-blocking)
    if (gripper_client_) {
        auto req = std::make_shared<std_srvs::srv::SetBool::Request>();
        req->data = false;
        // Fire-and-forget; do not wait here
        (void)gripper_client_->async_send_request(req);
    }
    // Ensure robot state is available before proceeding
    while (!move_group_->getCurrentState()) {
        RCLCPP_ERROR(logger_, "[MoveToInitialPosition] Robot state not available, waiting...");
        rclcpp::sleep_for(std::chrono::milliseconds(1000));
    }

    RCLCPP_INFO(logger_, "[MoveToInitialPosition] Moving to initial position");

    // Define joint names and positions
    std::vector<std::string> joint_names = {
        "joint1", "joint2", "joint3", "joint4", "joint5", "joint6"};
    std::vector<double> joint_positions = {
        -0.31939971446990967,
        -1.6842399835586548,
        -0.6702038645744324,
        0.20944015681743622,
        1.5707944631576538,
        -0.23562711477279663
    };
    
    // Build the target joint value map
    std::map<std::string, double> target_joint_values;
    for (size_t i = 0; i < joint_names.size(); ++i)
    {
        target_joint_values[joint_names[i]] = joint_positions[i];
    }

    RCLCPP_INFO(logger_, "[MoveToInitialPosition] Setting joint value target");

    move_group_->setStartStateToCurrentState();

    move_group_->setJointValueTarget(target_joint_values);

    // Plan and execute
    RCLCPP_INFO(logger_, "[MoveToInitialPosition] Planning to initial position");
    moveit::planning_interface::MoveGroupInterface::Plan plan;
    bool success = (move_group_->plan(plan) == moveit::core::MoveItErrorCode::SUCCESS);

    if (!success)
    {
        RCLCPP_ERROR(logger_, "[MoveToInitialPosition] Failed to plan to initial joint position.");
        return BT::NodeStatus::FAILURE;
    }

    RCLCPP_INFO(logger_, "[MoveToInitialPosition] Executing plan");
    if (plan.trajectory_.joint_trajectory.points.empty() || plan.trajectory_.joint_trajectory.joint_names.empty()) {
        RCLCPP_ERROR(logger_, "[MoveToInitialPosition] Plan has empty trajectory; skipping execute to avoid crash");
        return BT::NodeStatus::FAILURE;
    }
    moveit::core::MoveItErrorCode exec_status = moveit::core::MoveItErrorCode::FAILURE;
    try {
        exec_status = move_group_->execute(plan);
    } catch (const std::exception &e) {
        RCLCPP_ERROR(logger_, "[MoveToInitialPosition] Exception during execute: %s", e.what());
        return BT::NodeStatus::FAILURE;
    }

    if (exec_status == moveit::core::MoveItErrorCode::SUCCESS)
    {
        RCLCPP_INFO(logger_, "[MoveToInitialPosition] Moved to initial position.");
        return BT::NodeStatus::SUCCESS;
    }
    else
    {
        RCLCPP_ERROR(logger_, "[MoveToInitialPosition] Failed to move to initial position.");
        return BT::NodeStatus::FAILURE;
    }
}
