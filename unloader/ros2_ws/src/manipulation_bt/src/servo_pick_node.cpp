#include "manipulation_bt/servo_pick_node.hpp"
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>
#include <tf2_eigen/tf2_eigen.hpp>
#include <rclcpp/clock.hpp>
#include <rclcpp_action/exceptions.hpp>
// For Cartesian path planning and time parameterization
#include <moveit_msgs/msg/robot_trajectory.hpp>
#include <moveit/robot_trajectory/robot_trajectory.h>
#include <moveit/trajectory_processing/iterative_time_parameterization.h>
#include <chrono>
#include <limits>
#include <vector>

using namespace std::chrono_literals;

static geometry_msgs::msg::TwistStamped make_twist(const std::array<double,6>& v, const std::string& frame) {
  geometry_msgs::msg::TwistStamped t;
  t.header.stamp = rclcpp::Clock().now();
  t.header.frame_id = frame;
  t.twist.linear.x = v[0];
  t.twist.linear.y = v[1];
  t.twist.linear.z = v[2];
  t.twist.angular.x = v[3];
  t.twist.angular.y = v[4];
  t.twist.angular.z = v[5];
  return t;
}

BT::NodeStatus ServoPick::tick() {
  // -------- Profiling setup --------
  using clock_t = std::chrono::steady_clock;
  const auto prof_tick_start = clock_t::now();
  size_t prof_loop_iters = 0;
  double prof_accum_loop_ms = 0.0;
  double prof_min_loop_ms = std::numeric_limits<double>::infinity();
  double prof_max_loop_ms = 0.0;
  double prof_accum_tf_ms = 0.0;
  double prof_accum_cmd_ms = 0.0;
  double prof_accum_pub_ms = 0.0;
  size_t prof_tf_failures = 0;
  size_t prof_servo_fallbacks = 0;
  size_t prof_cartesian_execs = 0;
  double prof_start_servo_ms = 0.0;
  double prof_stop_servo_ms = 0.0;
  // Added fields
  double prof_cancel_goal_ms = 0.0;
  double prof_pre_success_sleep_ms = 0.0;
  double prof_accum_grasp_wait_ms = 0.0;
  size_t prof_grasp_wait_iters = 0;
  // Pre-loop phase
  double prof_wait_action_server_ms = 0.0;
  double prof_gripper_wait_ms = 0.0;
  double prof_wait_start_service_ms = 0.0;
  double prof_wait_stop_service_ms = 0.0;
  double prof_goal_send_wait_ms = 0.0;
  double prof_suction_on_ms = 0.0;
  double prof_baseline_ft_ms = 0.0;
  // Fallback planning/execution accumulators
  double prof_accum_cart_plan_ms = 0.0;
  double prof_accum_timeparam_ms = 0.0;
  double prof_accum_execute_ms = 0.0;
  // Time from tick start to first trajectory execute
  double prof_time_to_first_exec_ms = 0.0;
  auto log_profile_summary = [&](const char* outcome){
    const auto total_ms = std::chrono::duration<double, std::milli>(clock_t::now() - prof_tick_start).count();
    const double mean_loop_ms = (prof_loop_iters > 0) ? (prof_accum_loop_ms / static_cast<double>(prof_loop_iters)) : 0.0;
    RCLCPP_INFO(logger_,
                "[ServoPick][Profile] outcome=%s total_ms=%.1f iters=%zu loop_ms{mean=%.2f min=%.2f max=%.2f acc=%.1f} tf_ms=%.1f cmd_ms=%.1f pub_ms=%.1f tf_fail=%zu "
                "preloop{wait_action=%.1f goal_wait=%.1f grip_wait=%.1f start_srv_wait=%.1f stop_srv_wait=%.1f suction_on=%.1f ft=%.1f} "
                "grasp_wait{iters=%zu acc_ms=%.1f} fallbacks=%zu cart_plan_ms=%.1f timeparam_ms=%.1f exec_ms=%.1f cart_execs=%zu start_servo_ms=%.1f stop_servo_ms=%.1f cancel_ms=%.1f pre_success_sleep_ms=%.1f first_exec_ms=%.1f",
                outcome,
                total_ms,
                prof_loop_iters,
                mean_loop_ms, std::isfinite(prof_min_loop_ms)?prof_min_loop_ms:0.0, prof_max_loop_ms, prof_accum_loop_ms,
                prof_accum_tf_ms, prof_accum_cmd_ms, prof_accum_pub_ms,
                prof_tf_failures,
                prof_wait_action_server_ms, prof_goal_send_wait_ms, prof_gripper_wait_ms, prof_wait_start_service_ms, prof_wait_stop_service_ms, prof_suction_on_ms, prof_baseline_ft_ms,
                prof_grasp_wait_iters, prof_accum_grasp_wait_ms,
                prof_servo_fallbacks, prof_accum_cart_plan_ms, prof_accum_timeparam_ms, prof_accum_execute_ms, prof_cartesian_execs,
                prof_start_servo_ms, prof_stop_servo_ms, prof_cancel_goal_ms, prof_pre_success_sleep_ms, prof_time_to_first_exec_ms);
  };

  attach_detect_streak_ = 0;
  attached_.store(false, std::memory_order_relaxed);
  latest_grasp_.reset();

  int pose_index = -1;
  if (!getInput("pose_index", pose_index) || pose_index < 0) {
    RCLCPP_ERROR(logger_, "[ServoPick] Missing or invalid 'pose_index' input");
    log_profile_summary("invalid_input");
    return BT::NodeStatus::FAILURE;
  }

  {
    auto t0 = clock_t::now();
    bool ok = client_->wait_for_action_server(2s);
    prof_wait_action_server_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
    if (!ok) {
      RCLCPP_ERROR(logger_, "[ServoPick] track_grasp action server not available");
      log_profile_summary("action_server_unavailable");
      return BT::NodeStatus::FAILURE;
    }
  }

  // Ensure gripper client exists; mark availability optionally
  if (!gripper_client_) {
    gripper_client_ = node_->create_client<std_srvs::srv::SetBool>("gripper_control");
  }
  {
    auto t0 = clock_t::now();
    gripper_available_ = gripper_client_->wait_for_service(50ms);
    prof_gripper_wait_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
  }
  if (!gripper_available_) {
    RCLCPP_WARN(logger_, "[ServoPick] gripper_control service not available; proceeding without suction");
  }

  // Ensure servo service clients exist and are ready
  {
    auto t0 = clock_t::now();
    bool ok = servo_start_client_->wait_for_service(2s);
    prof_wait_start_service_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
    if (!ok) {
      RCLCPP_ERROR(logger_, "[ServoPick] start_servo service not available");
      log_profile_summary("start_servo_unavailable");
      return BT::NodeStatus::FAILURE;
    }
  }
  {
    auto t0 = clock_t::now();
    bool ok = servo_stop_client_->wait_for_service(2s);
    prof_wait_stop_service_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
    if (!ok) {
      RCLCPP_ERROR(logger_, "[ServoPick] stop_servo service not available");
      log_profile_summary("stop_servo_unavailable");
      return BT::NodeStatus::FAILURE;
    }
  }

  // Kick off tracking action (long-lived)
  TrackGrasp::Goal goal;
  goal.grasp_id = static_cast<uint32_t>(pose_index);
  auto goal_future = client_->async_send_goal(goal);
  {
    auto t0 = clock_t::now();
    if (goal_future.wait_for(5s) != std::future_status::ready) {
      prof_goal_send_wait_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
      RCLCPP_ERROR(logger_, "[ServoPick] Timed out waiting for track_grasp goal response");
      log_profile_summary("goal_response_timeout");
      return BT::NodeStatus::FAILURE;
    }
    prof_goal_send_wait_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
  }
  auto goal_handle = goal_future.get();
  if (!goal_handle) {
    RCLCPP_ERROR(logger_, "[ServoPick] track_grasp goal rejected");
    log_profile_summary("goal_rejected");
    return BT::NodeStatus::FAILURE;
  }

  RCLCPP_INFO(logger_, "[ServoPick] Tracking grasp index %d via servo", pose_index);

  // Start servoing
  {
    auto req = std::make_shared<std_srvs::srv::Trigger::Request>();
    auto t0 = clock_t::now();
    auto fut = servo_start_client_->async_send_request(req);
    if (fut.wait_for(2s) != std::future_status::ready || !fut.get()->success) {
      RCLCPP_ERROR(logger_, "[ServoPick] Failed to start servo");
      prof_start_servo_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
      log_profile_summary("start_servo_failed");
      return BT::NodeStatus::FAILURE;
    }
    prof_start_servo_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
  }

  // Control loop
  const std::string base_frame = "link_base"; // move_group_->getPlanningFrame();
  const std::string tcp_frame = "link_tcp"; // move_group_->getEndEffectorLink();
  rclcpp::Time start = rclcpp::Clock().now();
  const double timeout_s = 3.0;
  int log_counter = 0;

  // Helper: stop servo cleanly and write TrackGrasp result to blackboard if available
  auto stop_servo_and_finalize_success = [&](const char* outcome) -> BT::NodeStatus {
    // Stop twist commands
    twist_pub_->publish(make_twist({0,0,0,0,0,0}, base_frame));
    {
      auto ts0 = clock_t::now();
      std::this_thread::sleep_for(10ms);
      prof_pre_success_sleep_ms += std::chrono::duration<double, std::milli>(clock_t::now() - ts0).count();
    }
    // Stop servo service
    auto req = std::make_shared<std_srvs::srv::Trigger::Request>();
    auto t0_local = clock_t::now();
    auto fut = servo_stop_client_->async_send_request(req);
    (void)fut.wait_for(1s);
    prof_stop_servo_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0_local).count();

    // Retrieve and write result into blackboard outputs (if already available), ignoring unknown handle errors
    try {
      auto result_future = client_->async_get_result(goal_handle);
      if (result_future.wait_for(200ms) == std::future_status::ready) {
        auto wrapped = result_future.get();
        if (wrapped.code == rclcpp_action::ResultCode::SUCCEEDED) {
          (void)this->setOutput("attached_pose", wrapped.result->attached_pose);
          RCLCPP_INFO(logger_, "[ServoPick] TrackGrasp result: attached_pose pos(%.3f, %.3f, %.3f) quat(%.3f, %.3f, %.3f, %.3f)",
                     wrapped.result->attached_pose.position.x,
                     wrapped.result->attached_pose.position.y,
                     wrapped.result->attached_pose.position.z,
                     wrapped.result->attached_pose.orientation.x,
                     wrapped.result->attached_pose.orientation.y,
                     wrapped.result->attached_pose.orientation.z,
                     wrapped.result->attached_pose.orientation.w);
        }
      }
    } catch (const rclcpp_action::exceptions::UnknownGoalHandleError &e) {
      RCLCPP_WARN(logger_, "[ServoPick] TrackGrasp result not available yet: %s", e.what());
    }

    log_profile_summary(outcome);
    return BT::NodeStatus::SUCCESS;
  };

  // Turn suction ON before starting servo (optional)
  if (gripper_available_) {
    auto req = std::make_shared<std_srvs::srv::SetBool::Request>();
    req->data = true;
    auto t0 = clock_t::now();
    auto fut = gripper_client_->async_send_request(req);
    if (fut.wait_for(1s) != std::future_status::ready) {
      RCLCPP_WARN(logger_, "[ServoPick] Suction activation timed out; proceeding");
    } else if (!fut.get()->success) {
      RCLCPP_WARN(logger_, "[ServoPick] Suction activation failed; proceeding");
    }
    prof_suction_on_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
  }

  // Capture baseline FT at execute start
  {
    auto t0 = clock_t::now();
    std::lock_guard<std::mutex> lk(ft_mutex_);
    if (latest_fz_.has_value()) {
      prev_fz_ = latest_fz_;
      RCLCPP_INFO(logger_, "[ServoPick] Baseline Fz set to %.3f N", *prev_fz_);
    } else {
      prev_fz_.reset();
      RCLCPP_WARN(logger_, "[ServoPick] Baseline Fz not available yet; will attach when available and drop detected");
    }
    prof_baseline_ft_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
  }

  while (rclcpp::ok()) {
    const auto loop_t0 = clock_t::now();
    // If servo reports specific warning/error codes, pause and fallback to MoveGroup planning
    int servo_status = servo_status_code_.load(std::memory_order_relaxed);
    if (servo_status == 1 || servo_status == 2 || servo_status == 4 || servo_status == 5) {
      RCLCPP_WARN(logger_, "[ServoPick] Servo status %d triggers fallback. Planning Cartesian path to target with MoveGroup", servo_status);
      /*
      prof_servo_fallbacks++;
      // Stop twist and servo
      twist_pub_->publish(make_twist({0,0,0,0,0,0}, base_frame));
      // auto req = std::make_shared<std_srvs::srv::Trigger::Request>();
      // auto fut = servo_stop_client_->async_send_request(req);
      // (void)fut.wait_for(1s);

      // Use the latest grasp pose as target
      geometry_msgs::msg::PoseStamped grasp_plan;
      {
        std::lock_guard<std::mutex> lk(grasp_mutex_);
        if (!latest_grasp_.has_value()) {
          RCLCPP_ERROR(logger_, "[ServoPick] No target pose to plan to after servo warning/error");
          // Stop servo service on failure
          auto req = std::make_shared<std_srvs::srv::Trigger::Request>();
          auto t0_local = clock_t::now();
          auto fut = servo_stop_client_->async_send_request(req);
          (void)fut.wait_for(1s);
          // stop tracking client
          {
            auto tc0 = clock_t::now();
            auto cancel_future = client_->async_cancel_goal(goal_handle);
            (void)cancel_future.wait_for(1s);
            prof_cancel_goal_ms += std::chrono::duration<double, std::milli>(clock_t::now() - tc0).count();
          }
          prof_stop_servo_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0_local).count();
          log_profile_summary("fallback_no_target");
          return BT::NodeStatus::FAILURE;
        }
        grasp_plan = *latest_grasp_;
      }

      // Plan and execute a Cartesian path to the target pose using MoveGroup
      geometry_msgs::msg::Pose target_pose = grasp_plan.pose;

      // Build waypoints
      std::vector<geometry_msgs::msg::Pose> waypoints;
      waypoints.push_back(target_pose);

      // Compute Cartesian path
      moveit_msgs::msg::RobotTrajectory trajectory_msg;
      const double eef_step = 0.01;      // meters
      const double jump_threshold = 0.0; // disabled
      auto t_plan0 = clock_t::now();
      double fraction = move_group_->computeCartesianPath(waypoints, eef_step, jump_threshold, trajectory_msg);
      prof_accum_cart_plan_ms += std::chrono::duration<double, std::milli>(clock_t::now() - t_plan0).count();
      if (fraction <= 0.3) {
        RCLCPP_WARN(logger_, "[ServoPick] Cartesian path incomplete (%.2f%%)", fraction * 100.0);
      }

      // Time parameterize the Cartesian trajectory
      robot_trajectory::RobotTrajectory robot_traj(move_group_->getRobotModel(), move_group_->getName());
      robot_traj.setRobotTrajectoryMsg(*move_group_->getCurrentState(), trajectory_msg);
      auto t_timeparam0 = clock_t::now();
      trajectory_processing::IterativeParabolicTimeParameterization iptp;
      const double velocity_scaling = 0.8;
      const double acceleration_scaling = 0.8;
      bool time_ok = iptp.computeTimeStamps(robot_traj, velocity_scaling, acceleration_scaling);
      prof_accum_timeparam_ms += std::chrono::duration<double, std::milli>(clock_t::now() - t_timeparam0).count();
      if (!time_ok) {
        RCLCPP_ERROR(logger_, "[ServoPick] Time parameterization failed for Cartesian trajectory");
      }

      // Convert back to message and wrap in a Plan
      robot_traj.getRobotTrajectoryMsg(trajectory_msg);
      moveit::planning_interface::MoveGroupInterface::Plan plan;
      plan.trajectory_ = trajectory_msg;

      // Execute synchronously; do not stop early even if attached during execution
      auto t_exec0 = clock_t::now();
      auto result = move_group_->execute(plan);
      prof_accum_execute_ms += std::chrono::duration<double, std::milli>(clock_t::now() - t_exec0).count();
      if (result != moveit::core::MoveItErrorCode::SUCCESS) {
        RCLCPP_ERROR(logger_, "[ServoPick] Cartesian execute failed: %d", result.val);
      } else {
        prof_cartesian_execs++;
      }
      */
    }

    if (attached_.load(std::memory_order_relaxed)) {
      RCLCPP_INFO(logger_, "[ServoPick] Attached detected, stopping servo");
      return stop_servo_and_finalize_success("success");
    }

    auto now = rclcpp::Clock().now();
    if ((now - start).seconds() > timeout_s) {
      RCLCPP_ERROR(logger_, "[ServoPick] Timeout in servo tracking");
      twist_pub_->publish(make_twist({0,0,0,0,0,0}, base_frame));
      // Stop servo service on failure
      auto req = std::make_shared<std_srvs::srv::Trigger::Request>();
      auto t0_local = clock_t::now();
      auto fut = servo_stop_client_->async_send_request(req);
      (void)fut.wait_for(1s);
      // stop tracking client
      {
        auto tc0 = clock_t::now();
        auto cancel_future = client_->async_cancel_goal(goal_handle);
        (void)cancel_future.wait_for(1s);
        prof_cancel_goal_ms += std::chrono::duration<double, std::milli>(clock_t::now() - tc0).count();
      }
      prof_stop_servo_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0_local).count();
      log_profile_summary("timeout");
      return BT::NodeStatus::FAILURE;
    }

    geometry_msgs::msg::PoseStamped grasp;
    {
      bool has_grasp = false;
      {
        std::lock_guard<std::mutex> lk(grasp_mutex_);
        if (latest_grasp_.has_value()) {
          grasp = *latest_grasp_;
          has_grasp = true;
        }
      }
      if (!has_grasp) {
        // No target yet
        const auto t_wait0 = clock_t::now();
        std::this_thread::sleep_for(10ms);
        prof_accum_grasp_wait_ms += std::chrono::duration<double, std::milli>(clock_t::now() - t_wait0).count();
        prof_grasp_wait_iters++;
        continue;
      }
    }

    // Get current pose via TF (base -> tcp)
    tf2::Transform T_cur;
    try {
      const auto t_tf0 = clock_t::now();
      auto tf_stamped = tf_buffer_->lookupTransform(base_frame, tcp_frame, tf2::TimePointZero);
      tf2::fromMsg(tf_stamped.transform, T_cur);
      prof_accum_tf_ms += std::chrono::duration<double, std::milli>(clock_t::now() - t_tf0).count();
    } catch (const tf2::TransformException& ex) {
      RCLCPP_WARN(logger_, "[ServoPick] TF lookup failed: %s", ex.what());
      prof_tf_failures++;
      std::this_thread::sleep_for(5ms);
      // loop time accounting including the short sleep
      const double loop_ms = std::chrono::duration<double, std::milli>(clock_t::now() - loop_t0).count();
      prof_accum_loop_ms += loop_ms;
      prof_min_loop_ms = std::min(prof_min_loop_ms, loop_ms);
      prof_max_loop_ms = std::max(prof_max_loop_ms, loop_ms);
      prof_loop_iters++;
      continue;
    }

    // Current and target in base frame
    tf2::Transform T_des;
    tf2::fromMsg(grasp.pose,   T_des);

    // Position error in base
    tf2::Vector3 p_cur = T_cur.getOrigin();
    tf2::Vector3 p_des = T_des.getOrigin();
    tf2::Vector3 e_lin = p_des - p_cur;  // base frame

    // Debug: Print current and target poses
    if (log_counter % 10 == 0) {
      RCLCPP_INFO(logger_, "[ServoPick] Current pose: pos(%.3f, %.3f, %.3f) quat(%.3f, %.3f, %.3f, %.3f)",
                  p_cur.x(), p_cur.y(), p_cur.z(),
                  T_cur.getRotation().x(), T_cur.getRotation().y(), 
                  T_cur.getRotation().z(), T_cur.getRotation().w());
      RCLCPP_INFO(logger_, "[ServoPick] Target pose:  pos(%.3f, %.3f, %.3f) quat(%.3f, %.3f, %.3f, %.3f)",
                  p_des.x(), p_des.y(), p_des.z(),
                  T_des.getRotation().x(), T_des.getRotation().y(), 
                  T_des.getRotation().z(), T_des.getRotation().w());
      RCLCPP_INFO(logger_, "[ServoPick] Position error: (%.3f, %.3f, %.3f)", e_lin.x(), e_lin.y(), e_lin.z());
    }

    // Orientation error: q_e = q_cur^{-1} * q_des (in current/tcp frame)
    // map axis into base frame
    tf2::Quaternion q_cur = T_cur.getRotation();
    tf2::Quaternion q_des = T_des.getRotation();
    tf2::Quaternion q_e   = q_cur.inverse() * q_des;
    q_e.normalize();
    double ang = q_e.getAngle();
    tf2::Vector3 axis_tcp = q_e.getAxis();         // tcp frame
    tf2::Matrix3x3 R_cur  = T_cur.getBasis();
    tf2::Vector3 axis_base = R_cur * axis_tcp;     // map to base
    tf2::Vector3 e_ang = axis_base * ang;          // base frame

    // Gains and saturation
    const double kp_lin_x_pos = 4.0;  // gain for positive x error
    const double kp_lin_x_neg = 6.0;  // gain for negative x error
    const double kp_lin_y = 4.0;
    const double kp_lin_z = 4.0;
    const double kp_ang = 2.0;
    const double vmax_lin = 0.4; // m/s
    const double vmax_ang = 1.0;  // rad/s

    auto sat = [](double v, double m){ return std::max(-m, std::min(m, v)); };
    geometry_msgs::msg::TwistStamped cmd;
    cmd.header.stamp = rclcpp::Clock().now();
    cmd.header.frame_id = base_frame;
    // Use different gains for positive and negative x error
    const auto t_cmd0 = clock_t::now();
    double kp_lin_x = (e_lin.x() >= 0) ? kp_lin_x_pos : kp_lin_x_neg;
    cmd.twist.linear.x  = sat(kp_lin_x * e_lin.x(), vmax_lin);
    cmd.twist.linear.y  = sat(kp_lin_y * e_lin.y(), vmax_lin);
    cmd.twist.linear.z  = sat(kp_lin_z  * e_lin.z() - 0.01,  vmax_lin);
    cmd.twist.angular.x = sat(kp_ang * e_ang.x(), vmax_ang);
    cmd.twist.angular.y = sat(kp_ang * e_ang.y(), vmax_ang);
    cmd.twist.angular.z = sat(kp_ang * e_ang.z(), vmax_ang);
    prof_accum_cmd_ms += std::chrono::duration<double, std::milli>(clock_t::now() - t_cmd0).count();

    if (log_counter % 10 == 0) {
      RCLCPP_INFO(logger_, "[ServoPick] cmd lin(%.3f, %.3f, %.3f) ang(%.3f, %.3f, %.3f)",
                  cmd.twist.linear.x, cmd.twist.linear.y, cmd.twist.linear.z,
                  cmd.twist.angular.x, cmd.twist.angular.y, cmd.twist.angular.z);
    }

    {
      const auto t_pub0 = clock_t::now();
      twist_pub_->publish(cmd);
      prof_accum_pub_ms += std::chrono::duration<double, std::milli>(clock_t::now() - t_pub0).count();
    }
    // Small sleep to limit command rate
    std::this_thread::sleep_for(10ms);
    // Loop time accounting
    const double loop_ms = std::chrono::duration<double, std::milli>(clock_t::now() - loop_t0).count();
    prof_accum_loop_ms += loop_ms;
    prof_min_loop_ms = std::min(prof_min_loop_ms, loop_ms);
    prof_max_loop_ms = std::max(prof_max_loop_ms, loop_ms);
    prof_loop_iters++;
    log_counter++;
  }

  // Ensure servo is stopped in unexpected exit
  auto req = std::make_shared<std_srvs::srv::Trigger::Request>();
  auto t0 = clock_t::now();
  auto fut = servo_stop_client_->async_send_request(req);
  (void)fut.wait_for(1s);
  prof_stop_servo_ms = std::chrono::duration<double, std::milli>(clock_t::now() - t0).count();
  log_profile_summary("unexpected_exit");
  return BT::NodeStatus::FAILURE;
}