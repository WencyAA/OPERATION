#include "prompt_server/prompt_util.hpp"
#include <rclcpp_action/rclcpp_action.hpp>
#include <prompt_server/action/prompt.hpp>

namespace prompt_server {

using Prompt = prompt_server::action::Prompt;

bool promptUser(const std::shared_ptr<rclcpp::Node>& node,
                const std::string& prompt_text,
                int timeout_seconds,
                bool default_response)
{
  auto client = rclcpp_action::create_client<Prompt>(node, "prompt");

  if (!client->wait_for_action_server(std::chrono::seconds(2))) {
    RCLCPP_ERROR(node->get_logger(), "[promptUser] Prompt server not available");
    return default_response;
  }

  auto goal_msg = Prompt::Goal();
  goal_msg.prompt = prompt_text;

  auto goal_future = client->async_send_goal(goal_msg, rclcpp_action::Client<Prompt>::SendGoalOptions());
  if (timeout_seconds < 0) {
    goal_future.wait();
  } else {
    auto status = goal_future.wait_for(std::chrono::seconds(timeout_seconds));
    if (status != std::future_status::ready) {
      RCLCPP_WARN(node->get_logger(), "[promptUser] Timed out waiting for goal acceptance");
      return default_response;
    }
  }

  auto goal_handle = goal_future.get();
  if (!goal_handle) {
    RCLCPP_ERROR(node->get_logger(), "[promptUser] Goal rejected by server");
    return default_response;
  }

  auto result_future = client->async_get_result(goal_handle);
  if (timeout_seconds < 0) {
    result_future.wait();
  } else {
    auto status = result_future.wait_for(std::chrono::seconds(timeout_seconds));
    if (status != std::future_status::ready) {
      RCLCPP_ERROR(node->get_logger(), "[promptUser] Timed out waiting for action result");
      return default_response;
    }
  }

  auto wrapped_result = result_future.get();
  if (wrapped_result.code == rclcpp_action::ResultCode::SUCCEEDED) {
    RCLCPP_INFO(node->get_logger(), "[promptUser] Result: %s", wrapped_result.result->proceed ? "CONTINUE" : "RESET");
    return wrapped_result.result->proceed;
  }
  RCLCPP_ERROR(node->get_logger(), "[promptUser] Action failed or canceled");
  return default_response;
}

} // namespace prompt_server