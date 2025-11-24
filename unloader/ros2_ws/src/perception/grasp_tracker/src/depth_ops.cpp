#include <grasp_tracker/depth_ops.hpp>

namespace grasp_tracker
{

cv::Mat createMaskFromBbox(const cv::Size &image_size, const vision_msgs::msg::BoundingBox2D &bbox)
{
    cv::Mat mask = cv::Mat::zeros(image_size, CV_8UC1);
    int umin = std::max(0, static_cast<int>(bbox.center.position.x - bbox.size_x / 2));
    int umax = std::min(image_size.width, static_cast<int>(bbox.center.position.x + bbox.size_x / 2));
    int vmin = std::max(0, static_cast<int>(bbox.center.position.y - bbox.size_y / 2));
    int vmax = std::min(image_size.height, static_cast<int>(bbox.center.position.y + bbox.size_y / 2));
    if (umax > umin && vmax > vmin) {
        cv::rectangle(mask, cv::Point(umin, vmin), cv::Point(umax, vmax), cv::Scalar(255), cv::FILLED);
    }
    return mask;
}

} // namespace grasp_tracker

