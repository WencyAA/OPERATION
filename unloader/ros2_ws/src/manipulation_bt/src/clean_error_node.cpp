#include "manipulation_bt/clean_error_node.hpp"
#include <trajectory_msgs/msg/joint_trajectory_point.hpp>
#include <atomic>
#include <chrono>

using namespace std::chrono_literals;

BT::NodeStatus CleanError::tick()
{
    RCLCPP_INFO(logger_, "[CleanError] Attempting to clean error.");
    
    // Clean error
    auto clean_error_request = std::make_shared<xarm_msgs::srv::Call::Request>();
    auto result_future = clean_error_client_->async_send_request(clean_error_request);

    if (result_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready) {
        auto response = result_future.get();
        if (response->ret == 0) {
            RCLCPP_INFO(logger_, "[CleanError] Successfully cleaned error.");
        } else {
            RCLCPP_WARN(logger_, "[CleanError] Failed to clean error: code %d", response->ret);
            return BT::NodeStatus::FAILURE;
        }
    } else {
        RCLCPP_ERROR(logger_, "[CleanError] Timeout while waiting for clean_error service.");
        return BT::NodeStatus::FAILURE;
    }
    rclcpp::sleep_for(1s);

    // Set FT sensor enable
    auto request = std::make_shared<xarm_msgs::srv::SetInt16::Request>();
    request->data = 1;
    try {
        auto sync_future = set_ft_sensor_enable_client_->async_send_request(request);
        auto resp = sync_future.get();
        RCLCPP_INFO(logger_, "[CleanError] Set FT sensor enable: %d", resp->ret);
    } catch (const std::exception& e) {
        RCLCPP_ERROR(logger_, "[CleanError] Exception setting FT sensor enable: %s", e.what());
        return BT::NodeStatus::FAILURE;
    }
    rclcpp::sleep_for(1s);

    // Step 2: Set mode to 4 (velocity control mode)
    auto set_mode_request = std::make_shared<xarm_msgs::srv::SetInt16::Request>();
    set_mode_request->data = 4;
    auto set_mode_result_future = set_mode_client_->async_send_request(set_mode_request);

    if (set_mode_result_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready) {
        auto response = set_mode_result_future.get();
        if (response->ret == 0) {
            RCLCPP_INFO(logger_, "[CleanError] Successfully set mode.");
        } else {
            RCLCPP_WARN(logger_, "[CleanError] Failed to set mode: code %d", response->ret);
            return BT::NodeStatus::FAILURE;
        }
    } else {
        RCLCPP_ERROR(logger_, "[CleanError] Timeout while waiting for set_mode service.");
        return BT::NodeStatus::FAILURE;
    }
    rclcpp::sleep_for(1s);

    // Step 3: Set state to 0 (ready state)
    auto set_state_request = std::make_shared<xarm_msgs::srv::SetInt16::Request>();
    set_state_request->data = 0;
    auto set_state_result_future = set_state_client_->async_send_request(set_state_request);

    if (set_state_result_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready) {
        auto response = set_state_result_future.get();
        if (response->ret == 0) {
            RCLCPP_INFO(logger_, "[CleanError] Successfully set state.");
        } else {
            RCLCPP_WARN(logger_, "[CleanError] Failed to set state: code %d", response->ret);
            return BT::NodeStatus::FAILURE;
        }
    } else {
        RCLCPP_ERROR(logger_, "[CleanError] Timeout while waiting for set_state service.");
        return BT::NodeStatus::FAILURE;
    }

    RCLCPP_INFO(logger_, "[CleanError] Successfully reset robot after error.");

    // Wait until controller 'xarm6_traj_controller' is active
    try {
        const std::string target_controller = "xarm6_traj_controller";
        const auto wait_start = std::chrono::steady_clock::now();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (rclcpp::ok() && std::chrono::steady_clock::now() < deadline) {
        auto req = std::make_shared<controller_manager_msgs::srv::ListControllers::Request>();
        auto fut = list_controllers_client_->async_send_request(req);
        if (fut.wait_for(std::chrono::milliseconds(100)) == std::future_status::ready) {
            auto resp = fut.get();
            bool active = false;
            for (const auto &c : resp->controller) {
            if (c.name == target_controller && c.state == "active") {
                active = true;
                break;
            }
            }
            if (active) {
            const double waited_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - wait_start).count();
            RCLCPP_INFO(logger_, "[InitializeMoveIt] Controller %s is active after %.3fs", target_controller.c_str(), waited_s);
            break;
            }
        }
        rclcpp::sleep_for(std::chrono::milliseconds(100));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
        const double waited_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - wait_start).count();
        RCLCPP_INFO(logger_, "[InitializeMoveIt] Controller %s is not active after waiting %.3fs", target_controller.c_str(), waited_s);  
        }
    } catch (const std::exception &e) {
        RCLCPP_WARN(logger_, "[InitializeMoveIt] Exception while waiting for controller active: %s", e.what());
    }

    return BT::NodeStatus::SUCCESS;
} 