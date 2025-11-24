#include <memory>
#include <rclcpp/rclcpp.hpp>
#include <moveit/move_group_interface/move_group_interface.h>
#include <tf2_geometry_msgs/tf2_geometry_msgs.h>
#include <tf2_ros/transform_listener.h>
#include <tf2_ros/buffer.h>
#include <tf2/LinearMath/Quaternion.h>
#include <std_srvs/srv/trigger.hpp>
#include <std_msgs/msg/int8.hpp>
#include <sensor_msgs/msg/joint_state.hpp>
#include <geometry_msgs/msg/pose_stamped.hpp>
#include <tf2_msgs/msg/tf_message.hpp>

class MoveProgramNode : public rclcpp::Node
{
public:
    MoveProgramNode()
        : Node("move_program_node"),
          tf_buffer_(std::make_shared<rclcpp::Clock>(RCL_ROS_TIME)),
          tf_listener_(tf_buffer_)
    {
        // Initialize MoveGroupInterface
        move_group_interface_ = std::make_shared<moveit::planning_interface::MoveGroupInterface>(std::make_shared<rclcpp::Node>(this->get_name()), "xarm6");

        // Subscription to /sim/tf/bottle for isaac sim testing
        bottle_pose_sub_ = this->create_subscription<tf2_msgs::msg::TFMessage>(
            "/sim/tf/bottle", 10, std::bind(&MoveProgramNode::bottle_pose_callback, this, std::placeholders::_1));

        // Subscription to /bottle_pose for reality
        real_bottle_pose_sub_ = this->create_subscription<geometry_msgs::msg::PoseStamped>(
            "/bottle_pose", 10, std::bind(&MoveProgramNode::real_bottle_pose_callback, this, std::placeholders::_1));

        // Subscription to /joint_states
        joint_state_sub_ = this->create_subscription<sensor_msgs::msg::JointState>(
            "/joint_states", 10, std::bind(&MoveProgramNode::joint_state_callback, this, std::placeholders::_1));

        // Service to trigger motion plan
        trigger_service_ = this->create_service<std_srvs::srv::Trigger>(
            "trigger_motion_plan", std::bind(&MoveProgramNode::trigger_service_callback, this, std::placeholders::_1, std::placeholders::_2));

        // Publisher for joint commands
        joint_command_publisher_ = this->create_publisher<sensor_msgs::msg::JointState>("/sim/joint_command", 10);

        RCLCPP_INFO(this->get_logger(), "Node initialization complete");
    }

private:
    void bottle_pose_callback(const tf2_msgs::msg::TFMessage::SharedPtr msg)
    {
        for (const auto &transform : msg->transforms)
        {
            if (transform.child_frame_id == "base_link")
            {
                bottle_pose_.header.frame_id = transform.header.frame_id;
                bottle_pose_.pose.position.x = transform.transform.translation.x;
                bottle_pose_.pose.position.y = transform.transform.translation.y;
                bottle_pose_.pose.position.z = transform.transform.translation.z;
                bottle_pose_.pose.orientation = transform.transform.rotation;
                break;
            }
        }
    }

    // Callback for /bottle_pose
    void real_bottle_pose_callback(const geometry_msgs::msg::PoseStamped::SharedPtr msg)
    {
        bottle_pose_ = *msg;
        RCLCPP_INFO(this->get_logger(), "Bottle pose set from /bottle_pose");
    }

    void joint_state_callback(const sensor_msgs::msg::JointState::SharedPtr msg)
    {
        latest_joint_state_ = msg;
        joint_command_publisher_->publish(*latest_joint_state_);
    }

    geometry_msgs::msg::Pose generate_grasp_pose_from_bottle_pose()
    {
        tf2::Quaternion tf2_quat;
        tf2_quat.setRPY(0, 3.14, 3.14 / 2);

        geometry_msgs::msg::Quaternion msg_quat = tf2::toMsg(tf2_quat);

        geometry_msgs::msg::Pose goal_pose;
        goal_pose.orientation = msg_quat;
        goal_pose.position.x = bottle_pose_.pose.position.x;
        goal_pose.position.y = bottle_pose_.pose.position.y;
        goal_pose.position.z = 0.2;

        return goal_pose;
    }

    void trigger_service_callback(const std::shared_ptr<std_srvs::srv::Trigger::Request> request,
                                  std::shared_ptr<std_srvs::srv::Trigger::Response> response)
    {
        if (bottle_pose_.header.frame_id.empty())
        {
            response->success = false;
            response->message = "Bottle pose not received yet.";
            return;
        }
        RCLCPP_INFO(this->get_logger(), "bottle pose: [%.2f, %.2f, %.2f]", bottle_pose_.pose.position.x, bottle_pose_.pose.position.y, bottle_pose_.pose.position.z);
        move_group_interface_->setPoseTarget(this->generate_grasp_pose_from_bottle_pose());

        moveit::planning_interface::MoveGroupInterface::Plan plan;
        bool success = static_cast<bool>(move_group_interface_->plan(plan));

        if (success)
        {
            move_group_interface_->execute(plan);
            publish_joint_commands(plan);
            response->success = true;
            response->message = "Plan executed successfully.";
        }
        else
        {
            response->success = false;
            response->message = "Failed to plan.";
        }
    }

    void publish_joint_commands(const moveit::planning_interface::MoveGroupInterface::Plan &plan)
    {
        sensor_msgs::msg::JointState joint_state_msg;

        for (const auto &point : plan.trajectory_.joint_trajectory.points)
        {
            joint_state_msg.header.stamp = this->now();
            joint_state_msg.name = plan.trajectory_.joint_trajectory.joint_names;
            joint_state_msg.position = point.positions;
            joint_state_msg.velocity = point.velocities;

            joint_command_publisher_->publish(joint_state_msg);
            rclcpp::sleep_for(std::chrono::milliseconds(100));  // Add a small delay between publishing messages
        }
    }

    rclcpp::Subscription<tf2_msgs::msg::TFMessage>::SharedPtr bottle_pose_sub_;
    rclcpp::Subscription<geometry_msgs::msg::PoseStamped>::SharedPtr real_bottle_pose_sub_;  // Separate subscription for /bottle_pose
    rclcpp::Subscription<sensor_msgs::msg::JointState>::SharedPtr joint_state_sub_;
    rclcpp::Service<std_srvs::srv::Trigger>::SharedPtr trigger_service_;
    rclcpp::Publisher<sensor_msgs::msg::JointState>::SharedPtr joint_command_publisher_;
    geometry_msgs::msg::PoseStamped bottle_pose_;
    std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_interface_;
    tf2_ros::Buffer tf_buffer_;
    tf2_ros::TransformListener tf_listener_;
    sensor_msgs::msg::JointState::SharedPtr latest_joint_state_;
};

int main(int argc, char *argv[])
{
    rclcpp::init(argc, argv);
    auto node = std::make_shared<MoveProgramNode>();
    rclcpp::spin(node);
    rclcpp::shutdown();
    return 0;
}
