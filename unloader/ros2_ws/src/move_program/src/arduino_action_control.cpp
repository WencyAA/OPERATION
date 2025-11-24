#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/joy.hpp>
#include <std_msgs/msg/int32.hpp>  // Include message type for publishing the analog value
#include <std_msgs/msg/bool.hpp>   // Include message type for publishing the gripper state
#include <std_srvs/srv/set_bool.hpp>  // Include service type for gripper control
#include "xarm/wrapper/xarm_api.h"
#include <serial/serial.h>  // Include serial communication library
#include <cstdlib>          // For std::getenv()
#include <chrono>
#include <thread>

class JoyListener : public rclcpp::Node
{
public:
    JoyListener() 
        : Node("joy_listener"), gripper_state_(false)  // Initialize gripper state to "off"
    {
        // Retrieve the robot IP from the environment variable
        const char* robot_ip = std::getenv("ROBOT_IP");
        if (!robot_ip) {
            RCLCPP_ERROR(this->get_logger(), "Environment variable ROBOT_IP is not set");
            rclcpp::shutdown();
            return;
        }

        RCLCPP_INFO(this->get_logger(), "Using robot IP: %s", robot_ip);
        arm_ = std::make_unique<XArmAPI>(robot_ip);

        // Declare ROS2 parameter for choosing the gripper type
        this->declare_parameter<bool>("use_suction_gripper", true);

        // Attempt to initialize serial communication
        rescan_serial_port();

        // Create a publisher for the analog value topic
        // THIS SHOULD DETERMINE THE ACTUAL GRIPPER STATE
        analog_publisher_ = this->create_publisher<std_msgs::msg::Int32>("/suction_cup_analog_value", 10);

        // Create a publisher for the gripper state topic
        gripper_state_publisher_ = this->create_publisher<std_msgs::msg::Bool>("/gripper_action", 10);

        // Subscribe to the /joy topic
        subscription_ = this->create_subscription<sensor_msgs::msg::Joy>(
            "joy", 10, std::bind(&JoyListener::listener_callback, this, std::placeholders::_1));

        // Create a timer to periodically read from the serial port
        timer_ = this->create_wall_timer(
            std::chrono::milliseconds(500),
            std::bind(&JoyListener::read_serial_data, this));

        // Create a service for activating/releasing the gripper
        gripper_service_ = this->create_service<std_srvs::srv::SetBool>(
            "gripper_control",
            std::bind(&JoyListener::gripper_service_callback, this, std::placeholders::_1, std::placeholders::_2));

        // Create a service for stopping the bar control
        // This service can be used to start/stop the bar control if needed
        // It is not directly related to the gripper but included for completeness
        stop_bar_service_ = this->create_service<std_srvs::srv::SetBool>(
            "stop_bar_control",
            std::bind(&JoyListener::stop_bar_service_callback, this,
                        std::placeholders::_1, std::placeholders::_2));
    }

private:
    void listener_callback(const sensor_msgs::msg::Joy::SharedPtr msg)
    {
        // Check if the suction cup gripper is being used (based on the ROS2 param)
        bool use_suction_gripper;
        this->get_parameter("use_suction_gripper", use_suction_gripper);

        if (msg->buttons[0] == 1)  // Button 1 for opening
        {
            activate_gripper(use_suction_gripper, false);
        }

        if (msg->buttons[1] == 1)  // Button 2 for closing
        {
            activate_gripper(use_suction_gripper, true);
        }
    }

    // Function to activate or release the gripper
    void activate_gripper(bool use_suction_gripper, bool activate)
    {
        if (use_suction_gripper) {
            if (activate) {
                RCLCPP_INFO(this->get_logger(), "Triggering Suction Cup Gripper");
                send_serial_command("GRIP");
            } else {
                RCLCPP_INFO(this->get_logger(), "Releasing Suction Cup Gripper");
                send_serial_command("RELEASE");
            }
        } else {
            if (activate) {
                RCLCPP_INFO(this->get_logger(), "Closing Two-Finger Gripper");
                arm_->set_gripper_position(0, true);  // Adjust the value as needed
            } else {
                RCLCPP_INFO(this->get_logger(), "Opening Two-Finger Gripper");
                arm_->set_gripper_position(800, true);  // Adjust the value as needed
            }
        }

        // Update and publish the gripper state
        gripper_state_ = activate;  // Set gripper state based on activation
        publish_gripper_state();
    }

    // Publish the current gripper state
    void publish_gripper_state()
    {
        auto state_msg = std_msgs::msg::Bool();
        state_msg.data = gripper_state_;
        gripper_state_publisher_->publish(state_msg);

        RCLCPP_INFO(this->get_logger(), "Published Gripper State: %s", gripper_state_ ? "ON" : "OFF");
    }

    // Service callback to activate or release the gripper
    void gripper_service_callback(
        const std::shared_ptr<std_srvs::srv::SetBool::Request> request,
        std::shared_ptr<std_srvs::srv::SetBool::Response> response)
    {
        bool use_suction_gripper;
        this->get_parameter("use_suction_gripper", use_suction_gripper);

        activate_gripper(use_suction_gripper, request->data);
        response->success = true;
        response->message = request->data ? "Gripper activated" : "Gripper released";
    }

    // Service callback to control the stop bar (pause/resume conveyor)
    void stop_bar_service_callback(
        const std::shared_ptr<std_srvs::srv::SetBool::Request> request,
        std::shared_ptr<std_srvs::srv::SetBool::Response> response)
    {
        if (request->data) {
            RCLCPP_INFO(this->get_logger(), "Engaging stop bar (pause conveyor)");
            send_serial_command("ENGAGE_STOP");
        } else {
            RCLCPP_INFO(this->get_logger(), "Disengaging stop bar (resume conveyor)");
            send_serial_command("DISENGAGE_STOP");
        }
        stop_bar_state_ = request->data;
        response->success = true;
        response->message = request->data ? "Stop bar engaged" : "Stop bar disengaged";
    }

    // Function to send a command over serial to the Arduino
    void send_serial_command(const std::string& command)
    {
        if (serial_port_.isOpen()) {
            std::string formatted_command = command + "\n";
            serial_port_.write(formatted_command);  // Send the formatted command
        } else {
            RCLCPP_ERROR(this->get_logger(), "Serial port not open, cannot send command");
        }
    }

    // Function to rescan and open the serial port
    void rescan_serial_port()
    {
        std::string port = "/dev/ttyACM0";
        RCLCPP_INFO(this->get_logger(), "Attempting to open serial port: %s", port.c_str());

        while (true) {
            try {
                serial_port_.setPort(port);
                serial_port_.setBaudrate(9600);
                serial_port_.open();

                if (serial_port_.isOpen()) {
                    RCLCPP_INFO(this->get_logger(), "Serial port %s opened successfully", port.c_str());
                    break;  // Exit the loop once the port is successfully opened
                } else {
                    RCLCPP_WARN(this->get_logger(), "Failed to open serial port %s, rescanning...", port.c_str());
                }

            } catch (serial::IOException& e) {
                RCLCPP_ERROR(this->get_logger(), "IOException: Unable to open serial port %s", port.c_str());
            }

            // Wait for 2 seconds before trying again
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }

    // Function to read analog data from the Arduino via serial and publish to the topic
    void read_serial_data()
    {
        if (serial_port_.isOpen()) {
            try {
                if (serial_port_.available()) {
                    std::string line = serial_port_.readline(1024, "\n");
                    int analog_value = std::stoi(line);

                    // Create and publish the analog value message
                    auto message = std_msgs::msg::Int32();
                    message.data = analog_value;
                    analog_publisher_->publish(message);

                    RCLCPP_INFO(this->get_logger(), "Published Analog Value: %d", analog_value);
                }
            } catch (std::exception& e) {
                RCLCPP_ERROR(this->get_logger(), "Error reading from serial: %s", e.what());
            }
        }
    }

    rclcpp::Subscription<sensor_msgs::msg::Joy>::SharedPtr subscription_;
    rclcpp::Publisher<std_msgs::msg::Int32>::SharedPtr analog_publisher_;  // Publisher for analog value
    rclcpp::Publisher<std_msgs::msg::Bool>::SharedPtr gripper_state_publisher_;  // Publisher for gripper state
    rclcpp::Service<std_srvs::srv::SetBool>::SharedPtr gripper_service_;  // Service for gripper control
    // Service for stop bar control - engaging or disengaging the stop bar at the end of the flight type dishwasher
    rclcpp::Service<std_srvs::srv::SetBool>::SharedPtr stop_bar_service_;
    std::unique_ptr<XArmAPI> arm_;
    serial::Serial serial_port_;  // Serial port for communication with Arduino
    rclcpp::TimerBase::SharedPtr timer_;  // Timer for periodic serial reading
    bool gripper_state_;  // Current state of the gripper (ON/OFF)
    bool stop_bar_state_ = false; // Initialize the stop bar state to false (not activated)
};

int main(int argc, char **argv)
{
    rclcpp::init(argc, argv);
    auto node = std::make_shared<JoyListener>();
    rclcpp::spin(node);
    rclcpp::shutdown();
    return 0;
}
