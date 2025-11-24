#pragma once

#include <string>
#include <memory>
#include <rclcpp/rclcpp.hpp>

namespace prompt_server {

// Returns true to proceed, false to reset (or default_response on failure/timeout)
bool promptUser(const std::shared_ptr<rclcpp::Node>& node,
                const std::string& prompt_text,
                int timeout_seconds = -1,
                bool default_response = false);

} // namespace prompt_server