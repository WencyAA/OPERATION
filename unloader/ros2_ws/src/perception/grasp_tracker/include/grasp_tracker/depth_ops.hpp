// depth_ops.hpp: ROI/masks, depth filters, conversion helpers

#pragma once

#include <opencv2/opencv.hpp>
#include <vision_msgs/msg/bounding_box2_d.hpp>

namespace grasp_tracker
{

cv::Mat createMaskFromBbox(const cv::Size &image_size, const vision_msgs::msg::BoundingBox2D &bbox);

} // namespace grasp_tracker

