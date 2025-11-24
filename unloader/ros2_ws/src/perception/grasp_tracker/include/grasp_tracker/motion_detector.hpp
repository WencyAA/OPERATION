// motion_detector.hpp: evaluate belt motion using FP track and ring buffer

#pragma once

#include <optional>
#include <string>
#include <functional>
#include <opencv2/opencv.hpp>
#include <Eigen/Dense>

#include <rclcpp/rclcpp.hpp>
#include <tf2_ros/buffer.h>
#include <sensor_msgs/msg/image.hpp>
#include <vision_msgs/msg/bounding_box2_d.hpp>

#include <grasp_tracker/types.hpp>
#include <grasp_tracker/rgbd_ring.hpp>

namespace grasp_tracker
{

class MotionDetector
{
public:
    MotionDetector(tf2_ros::Buffer &tf_buffer,
                   const std::string &base_frame,
                   const std::string &camera_frame,
                   const RgbdRing &ring,
                   const std::function<bool(const cv::Mat&, const cv::Mat&, const Eigen::Matrix4f&, const std::string&, Eigen::Matrix4f&)> &track_fn,
                   const rclcpp::Logger &logger)
        : tf_buffer_(tf_buffer), base_frame_(base_frame), camera_frame_(camera_frame), ring_(ring), track_fn_(track_fn), logger_(logger) {}

    bool evaluate_belt_motion_fp(const rclcpp::Time &current_stamp,
                                 const std::optional<Eigen::Matrix4f> &last_register_pose,
                                 const std::string &last_register_class_id,
                                 const rclcpp::Time &last_register_stamp,
                                 double &avg_vx_mps_out,
                                 int &steps_used_out,
                                 Eigen::Matrix4f &final_tracked_pose_out,
                                 bool &have_final_pose_out) const;

    bool evaluate_belt_motion_roi(const sensor_msgs::msg::Image::ConstSharedPtr &prev,
                                  const sensor_msgs::msg::Image::ConstSharedPtr &curr,
                                  const vision_msgs::msg::BoundingBox2D &bbox) const;

private:
    tf2_ros::Buffer &tf_buffer_;
    std::string base_frame_;
    std::string camera_frame_;
    const RgbdRing &ring_;
    std::function<bool(const cv::Mat&, const cv::Mat&, const Eigen::Matrix4f&, const std::string&, Eigen::Matrix4f&)> track_fn_;
    rclcpp::Logger logger_;
};

} // namespace grasp_tracker

