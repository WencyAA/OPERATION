// rgbd_ring.hpp: ring buffer and helpers for synchronized RGB-D frames

#pragma once

#include <deque>
#include <mutex>
#include <condition_variable>

#include <sensor_msgs/msg/image.hpp>

#include <cv_bridge/cv_bridge.h>

#include <grasp_tracker/types.hpp>

namespace grasp_tracker
{

class RgbdRing
{
public:
    void pushFrameToBuffer(const std_msgs::msg::Header &header,
                           const sensor_msgs::msg::Image::ConstSharedPtr &color_msg,
                           const sensor_msgs::msg::Image::ConstSharedPtr &depth_msg);

    std::deque<SyncedFrame> copyFrames() const;

private:
    mutable std::mutex buffer_mutex_;
    std::deque<SyncedFrame> rgbd_buffer_;
};

} // namespace grasp_tracker

