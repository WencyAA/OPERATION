#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <moveit/move_group_interface/move_group_interface.h>
#include <rclcpp/rclcpp.hpp>
#include <geometry_msgs/msg/pose.hpp>

class MoveToPose : public BT::SyncActionNode
{
public:
    MoveToPose(const std::string& name, const BT::NodeConfiguration& config,
               std::shared_ptr<rclcpp::Node> node,
               std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
        : BT::SyncActionNode(name, config), node_(node), logger_(rclcpp::get_logger("move_to_pose")), move_group_(move_group) {}
    
    ~MoveToPose() {
        // Clean up MoveGroup before destruction
        if (move_group_) {
            move_group_.reset();
        }
    }

    static BT::PortsList providedPorts()
    {
        return { BT::InputPort<std::string>("target_pose") };
    }

    BT::NodeStatus tick() override;

private:
    std::shared_ptr<rclcpp::Node> node_;
    rclcpp::Logger logger_;
    std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
};
