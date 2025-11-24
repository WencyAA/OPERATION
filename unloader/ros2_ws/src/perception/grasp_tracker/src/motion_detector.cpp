#include <grasp_tracker/motion_detector.hpp>
#include <tf2_eigen/tf2_eigen.hpp>
#include <cmath>

namespace grasp_tracker
{

bool MotionDetector::evaluate_belt_motion_fp(const rclcpp::Time &current_stamp,
                                             const std::optional<Eigen::Matrix4f> &last_register_pose,
                                             const std::string &last_register_class_id,
                                             const rclcpp::Time &last_register_stamp,
                                             double &avg_vx_mps_out,
                                             int &steps_used_out,
                                             Eigen::Matrix4f &final_tracked_pose_out,
                                             bool &have_final_pose_out) const
{
    avg_vx_mps_out = 0.0;
    steps_used_out = 0;
    have_final_pose_out = false;
    if (!last_register_pose.has_value() || last_register_class_id.empty()) {
        RCLCPP_INFO(logger_, "[motion] FP: prereqs not met (has_pose=%d, class='%s')",
                     last_register_pose.has_value() ? 1 : 0, last_register_class_id.c_str());
        return false; // did not run; caller should fallback
    }

    // Gather frames between last register and current stamp
    std::vector<SyncedFrame> frames_to_track;
    for (const auto &f : ring_.copyFrames()) {
        rclcpp::Time ts(f.header.stamp);
        if (ts > last_register_stamp && ts <= current_stamp) {
            frames_to_track.push_back(f);
        }
    }
    if (frames_to_track.size() < 2) {
        RCLCPP_INFO(logger_, "[motion] FP: insufficient frames between %.3f and %.3f (n=%zu)",
                     last_register_stamp.seconds(), current_stamp.seconds(), frames_to_track.size());
        return false; // did not run; caller should fallback
    }

    Eigen::Matrix4f prev_pose_cam = *last_register_pose;
    rclcpp::Time prev_stamp = last_register_stamp;
    double sum_dx = 0.0;
    double sum_dt = 0.0;
    int negative_steps = 0;
    int steps = 0;

    // Hold the very first valid dx/dt to compare against the second step
    bool have_pending_first = false;
    double first_dx = 0.0;
    double first_dt = 0.0;
    double first_x_prev = 0.0;
    double first_x_cur = 0.0;
    double first_ts_sec = 0.0;

    for (const auto &f : frames_to_track) {
        Eigen::Matrix4f cur_pose_cam;
        bool trk_ok = track_fn_(f.rgb, f.depth_m, prev_pose_cam, last_register_class_id, cur_pose_cam);
        if (!trk_ok) {
            RCLCPP_WARN(logger_, "[motion] FP: Track failed at ts=%.3f after %d steps", rclcpp::Time(f.header.stamp).seconds(), steps);
            avg_vx_mps_out = 0.0;
            steps_used_out = steps;
            return false; // caller may fallback if steps_used_out < 2
        }

        geometry_msgs::msg::TransformStamped tf_bc;
        try {
            tf_bc = tf_buffer_.lookupTransform(base_frame_, camera_frame_, f.header.stamp, tf2::durationFromSec(0.1));
        } catch (const std::exception &e) {
            RCLCPP_WARN(logger_, "[motion] FP: TF lookup failed at ts=%.3f (%s->%s): %s",
                        rclcpp::Time(f.header.stamp).seconds(), base_frame_.c_str(), camera_frame_.c_str(), e.what());
            prev_pose_cam = cur_pose_cam;
            prev_stamp = rclcpp::Time(f.header.stamp);
            continue;
        }
        Eigen::Isometry3d T_bc_iso = tf2::transformToEigen(tf_bc);
        Eigen::Matrix4f T_bc = T_bc_iso.matrix().cast<float>();

        Eigen::Matrix4f prev_pose_base = T_bc * prev_pose_cam;
        Eigen::Matrix4f cur_pose_base  = T_bc * cur_pose_cam;

        double x_prev = static_cast<double>(prev_pose_base(0,3));
        double x_cur  = static_cast<double>(cur_pose_base(0,3));
        double dx = x_cur - x_prev;
        double dt = (rclcpp::Time(f.header.stamp) - prev_stamp).seconds();
        if (dt > 1e-4) {
            if (!have_pending_first && steps == 0) {
                // Stash the first measurement; decide inclusion after seeing the second
                have_pending_first = true;
                first_dx = dx;
                first_dt = dt;
                first_x_prev = x_prev;
                first_x_cur = x_cur;
                first_ts_sec = rclcpp::Time(f.header.stamp).seconds();
            } else {
                if (have_pending_first && steps == 0) {
                    // Compare first velocity to current; drop first if clear outlier
                    double v1 = (first_dt > 1e-6) ? (first_dx / first_dt) : 0.0;
                    double v2 = dx / dt;
                    bool opposite_sign = std::signbit(v1) != std::signbit(v2);
                    bool magnitude_outlier = (std::abs(v2) > 1e-6) && (std::abs(v1) > 3.0 * std::abs(v2));
                    bool first_is_outlier = opposite_sign || magnitude_outlier;
                    if (!first_is_outlier) {
                        sum_dx += first_dx;
                        sum_dt += first_dt;
                        if (first_dx < 0.0) {
                            negative_steps++;
                        }
                        steps++;
                        RCLCPP_INFO(logger_, "[motion] FP: step %d ts=%.3f dx=%.4f dt=%.4f x_prev=%.4f x_cur=%.4f",
                                     steps, first_ts_sec, first_dx, first_dt, first_x_prev, first_x_cur);
                    } else {
                        RCLCPP_INFO(logger_, "[motion] FP: ignoring first dx as outlier: ts=%.3f dx=%.4f dt=%.4f",
                                     first_ts_sec, first_dx, first_dt);
                    }
                    have_pending_first = false;
                }

                // Always include the current (non-first) measurement
                sum_dx += dx;
                sum_dt += dt;
                if (dx < 0.0) {
                    negative_steps++;
                }
                steps++;
                RCLCPP_INFO(logger_, "[motion] FP: step %d ts=%.3f dx=%.4f dt=%.4f x_prev=%.4f x_cur=%.4f",
                             steps, rclcpp::Time(f.header.stamp).seconds(), dx, dt, x_prev, x_cur);
            }
        }

        prev_pose_cam = cur_pose_cam;
        prev_stamp = rclcpp::Time(f.header.stamp);
    }

    // If we ended with only one valid measurement cached and never saw a second, include it
    if (have_pending_first && steps == 0) {
        sum_dx += first_dx;
        sum_dt += first_dt;
        if (first_dx < 0.0) {
            negative_steps++;
        }
        steps++;
        RCLCPP_INFO(logger_, "[motion] FP: step %d ts=%.3f dx=%.4f dt=%.4f x_prev=%.4f x_cur=%.4f",
                     steps, first_ts_sec, first_dx, first_dt, first_x_prev, first_x_cur);
        have_pending_first = false;
    }

    steps_used_out = steps;
    if (steps <= 0 || sum_dt <= 0.0) {
        RCLCPP_INFO(logger_, "[motion] FP: insufficient data (steps=%d, sum_dt=%.6f)", steps, sum_dt);
        return false;
    }

    double avg_vx = sum_dx / sum_dt; // m/s along +X in base frame
    avg_vx_mps_out = avg_vx;
    double negative_ratio = static_cast<double>(negative_steps) / static_cast<double>(std::max(1, steps));

    const double vx_threshold = -0.02;        // m/s
    const double negative_consistency = 0.6;  // 60% of steps negative
    bool moving = (avg_vx < vx_threshold) && (negative_ratio >= negative_consistency);
    RCLCPP_INFO(logger_, "[motion] FP: sum_dx=%.4f sum_dt=%.4f steps=%d neg_ratio=%.2f avg_vx=%.4f -> moving=%s",
                sum_dx, sum_dt, steps, negative_ratio, avg_vx, moving ? "true" : "false");
    final_tracked_pose_out = prev_pose_cam; // last successful pose in cam
    have_final_pose_out = true;
    return moving;
}

bool MotionDetector::evaluate_belt_motion_roi(const sensor_msgs::msg::Image::ConstSharedPtr &prev,
                                              const sensor_msgs::msg::Image::ConstSharedPtr &curr,
                                              const vision_msgs::msg::BoundingBox2D &bbox) const
{
    if (!prev || !curr) {
        RCLCPP_DEBUG(logger_, "[motion] ROI: missing prev/curr frame");
        return false;
    }
    if (prev->width != curr->width || prev->height != curr->height || prev->encoding != curr->encoding) {
        RCLCPP_DEBUG(logger_, "[motion] ROI: frame size/encoding mismatch");
        return false;
    }

    int umin = std::max(0, static_cast<int>(bbox.center.position.x - bbox.size_x / 2));
    int umax = std::min(static_cast<int>(curr->width), static_cast<int>(bbox.center.position.x + bbox.size_x / 2));
    int vmin = std::max(0, static_cast<int>(bbox.center.position.y - bbox.size_y / 2));
    int vmax = std::min(static_cast<int>(curr->height), static_cast<int>(bbox.center.position.y + bbox.size_y / 2));
    if (umin >= umax || vmin >= vmax) {
        RCLCPP_DEBUG(logger_, "[motion] ROI: invalid ROI (umin=%d, umax=%d, vmin=%d, vmax=%d)", umin, umax, vmin, vmax);
        return false;
    }

    cv_bridge::CvImageConstPtr prev_cv;
    cv_bridge::CvImageConstPtr curr_cv;
    try {
        prev_cv = cv_bridge::toCvShare(prev, prev->encoding);
        curr_cv = cv_bridge::toCvShare(curr, curr->encoding);
    } catch (const cv_bridge::Exception& e) {
        RCLCPP_WARN(logger_, "[motion] ROI: cv_bridge conversion failed: %s", e.what());
        return false;
    }

    cv::Mat prev_roi = prev_cv->image(cv::Rect(umin, vmin, umax - umin, vmax - vmin));
    cv::Mat curr_roi = curr_cv->image(cv::Rect(umin, vmin, umax - umin, vmax - vmin));
    if (prev_roi.type() != CV_16UC1 || curr_roi.type() != CV_16UC1) {
        RCLCPP_DEBUG(logger_, "[motion] ROI: unsupported depth type (prev=%d, curr=%d)", prev_roi.type(), curr_roi.type());
        return false;
    }

    double sum_prev = 0.0, sum_curr = 0.0, sum_abs_diff = 0.0;
    size_t count_prev = 0, count_curr = 0, count_both = 0;
    for (int y = 0; y < prev_roi.rows; ++y) {
        const uint16_t* p_prev = prev_roi.ptr<uint16_t>(y);
        const uint16_t* p_curr = curr_roi.ptr<uint16_t>(y);
        for (int x = 0; x < prev_roi.cols; ++x) {
            uint16_t dv_prev = p_prev[x];
            uint16_t dv_curr = p_curr[x];
            if (dv_prev > 0) { sum_prev += static_cast<double>(dv_prev) * 0.001; ++count_prev; }
            if (dv_curr > 0) { sum_curr += static_cast<double>(dv_curr) * 0.001; ++count_curr; }
            if (dv_prev > 0 && dv_curr > 0) {
                sum_abs_diff += std::abs(static_cast<double>(dv_curr) - static_cast<double>(dv_prev)) * 0.001;
                ++count_both;
            }
        }
    }
    if (count_prev < 50 || count_curr < 50) {
        RCLCPP_DEBUG(logger_, "[motion] ROI: insufficient valid points (prev=%zu, curr=%zu)", count_prev, count_curr);
        return false;
    }

    double mean_prev = sum_prev / static_cast<double>(count_prev);
    double mean_curr = sum_curr / static_cast<double>(count_curr);
    double mean_delta = mean_curr - mean_prev;
    double mad = (count_both > 0) ? (sum_abs_diff / static_cast<double>(count_both)) : 0.0;

    const double depth_change_threshold_m = 0.01; // 1 cm
    const double mad_threshold_m = 0.004;         // 4 mm average absolute change
    const double stopper_threshold = 400;         // image frame threshold

    bool moved = ((std::abs(mean_delta) > depth_change_threshold_m) || (mad >= mad_threshold_m)) && (vmax <= stopper_threshold);
    RCLCPP_INFO(logger_, "[motion] ROI: umin=%d umax=%d vmin=%d vmax=%d | prev=%.3f curr=%.3f delta=%.3f mad=%.3f -> moved=%s",
                umin, umax, vmin, vmax, mean_prev, mean_curr, mean_delta, mad, moved ? "true" : "false");
    return moved;
}

} // namespace grasp_tracker

