// types.hpp: common types and parameter structs

#pragma once

#include <opencv2/opencv.hpp>
#include <std_msgs/msg/header.hpp>

namespace grasp_tracker
{

struct SyncedFrame
{
    std_msgs::msg::Header header;
    cv::Mat rgb;      // CV_8UC3
    cv::Mat depth_m;  // CV_32FC1, meters
};

struct CameraIntrinsics
{
    double fx{0.0};
    double fy{0.0};
    double cx{0.0};
    double cy{0.0};
};

struct GraspTrackerParams
{
    double voxel_size{0.005};
    double arm_base_height{1.01};
    double min_height{0.89};
    int sync_queue_size{3};
    double sync_time_tolerance{0.1};
};

} // namespace grasp_tracker

