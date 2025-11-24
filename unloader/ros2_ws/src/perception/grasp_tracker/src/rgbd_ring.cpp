#include <grasp_tracker/rgbd_ring.hpp>

namespace grasp_tracker
{

void RgbdRing::pushFrameToBuffer(const std_msgs::msg::Header &header,
                                 const sensor_msgs::msg::Image::ConstSharedPtr &color_msg,
                                 const sensor_msgs::msg::Image::ConstSharedPtr &depth_msg)
{
    try {
        cv_bridge::CvImagePtr color_ptr = cv_bridge::toCvCopy(color_msg, "rgb8");
        cv_bridge::CvImagePtr depth_ptr = cv_bridge::toCvCopy(depth_msg, depth_msg->encoding);

        SyncedFrame f;
        f.header = header;
        f.rgb = color_ptr->image.clone();
        cv::Mat depth_mm = depth_ptr->image;
        depth_mm.convertTo(f.depth_m, CV_32FC1, 1.0 / 1000.0);

        {
            std::lock_guard<std::mutex> lock(buffer_mutex_);
            rgbd_buffer_.push_back(std::move(f));
            const size_t max_buffer = 30; // ~1s at 30Hz
            while (rgbd_buffer_.size() > max_buffer) {
                rgbd_buffer_.pop_front();
        }
        }
    } catch (...) {
        // best-effort
    }
}

std::deque<SyncedFrame> RgbdRing::copyFrames() const
{
    std::lock_guard<std::mutex> lock(buffer_mutex_);
    return rgbd_buffer_;
}

} // namespace grasp_tracker

