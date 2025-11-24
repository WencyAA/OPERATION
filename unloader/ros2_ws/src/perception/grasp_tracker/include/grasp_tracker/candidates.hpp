// candidates.hpp: get_grasp_candidates core (pure, ROS-free interfaces where possible)

#pragma once

#include <geometry_msgs/msg/pose_array.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <vision_msgs/msg/bounding_box2_d.hpp>
#include <rclcpp/rclcpp.hpp>
#include <tf2_ros/buffer.h>
#include <string>
#include <vector>

#include <grasp_tracker/surface_patch.hpp>
#include <Eigen/Dense>
#include <memory>
#include <detection_6d_foundationpose/mesh_loader.hpp>

namespace grasp_tracker
{
class FoundationPoseInterface; // fwd decl to avoid heavy include here

// Compute suction grasps and scoring from a depth image ROI.
geometry_msgs::msg::PoseArray compute_grasps(const sensor_msgs::msg::Image::ConstSharedPtr &depth_msg,
                                             const vision_msgs::msg::BoundingBox2D &bbox,
                                             const std::string &base_frame,
                                             const std::string &camera_frame,
                                             double fx, double fy, double cx, double cy,
                                             double z_filter_height,
                                             rclcpp::Logger logger,
                                             tf2_ros::Buffer &tf_buffer,
                                             rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr inlier_cloud_pub,
                                             rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr image_pub,
                                             const std::string &class_id);

// 1) Segment a plane within a bbox to get a SurfacePatch (in camera frame)
SurfacePatch segment_plane_patch(const sensor_msgs::msg::Image::ConstSharedPtr &depth_msg,
                                 const vision_msgs::msg::BoundingBox2D &bbox,
                                 const std::string &camera_frame,
                                 const std::string &base_frame,
                                 tf2_ros::Buffer &tf_buffer,
                                 double fx, double fy, double cx, double cy,
                                 double z_filter_height,
                                 rclcpp::Logger logger,
                                 rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr inlier_cloud_pub);

// 2) Sample candidate poses from a patch. Rotates around +Z_P and returns poses in base frame.
geometry_msgs::msg::PoseArray sample_poses_from_patch(const SurfacePatch &patch_P,
                                                      const std::string &base_frame,
                                                      tf2_ros::Buffer &tf_buffer,
                                                      rclcpp::Logger logger,
                                                      double z_filter_height,
                                                      const std::string &class_id);

// 3) Build a SurfacePatch directly from a 3D bbox (pose in camera frame)
SurfacePatch build_patch_from_fp_bbox(const Eigen::Isometry3f &C_T_BB,
                                      const Eigen::Vector3f &bbox_dims,
                                      const std::string &camera_frame,
                                      const rclcpp::Time &stamp,
                                      const std::string &base_frame,
                                      tf2_ros::Buffer &tf_buffer,
                                      bool force_negative_object_z_face,
                                      rclcpp::Logger logger);

// 4) Build a SurfacePatch directly from FP Register output (mesh pose) and mesh loader
SurfacePatch build_patch_from_fp_result(const Eigen::Matrix4f &C_T_Mesh_m4,
                                        const std::shared_ptr<detection_6d::BaseMeshLoader> &loader,
                                        const std::string &camera_frame,
                                        const rclcpp::Time &stamp,
                                        const std::string &base_frame,
                                        tf2_ros::Buffer &tf_buffer,
                                        bool force_negative_object_z_face,
                                        rclcpp::Logger logger);

} // namespace grasp_tracker

