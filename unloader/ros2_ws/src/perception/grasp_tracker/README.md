# Grasp Tracker Node

A ROS2 node that performs grasp pose estimation using synchronized depth and detection data.

## Overview

This node has been refactored to use synchronized subscribers for depth images and bounding box detections, ensuring that the processing is performed on temporally aligned data. This improves the accuracy and reliability of grasp pose estimation.

## Key Features

- **Synchronized Subscribers**: Uses `message_filters` to synchronize depth images and detection messages
- **Real-time Processing**: Processes synchronized data as it arrives
- **Action Server**: Provides an action interface for grasp pose requests
- **Plane Fitting**: Uses RANSAC to fit planes to point clouds for grasp pose estimation
- **Multiple Grasp Orientations**: Generates 8 different grasp orientations around the estimated normal

## Dependencies

- ROS2 (Humble or later)
- PCL (Point Cloud Library)
- OpenCV
- Eigen3
- message_filters
- tf2_ros
- cv_bridge

## Topics

### Subscribed Topics
- `/camera/{camera_name}/aligned_depth_to_color/image_raw` (sensor_msgs/Image): Depth images
- `/camera/{camera_name}/aligned_depth_to_color/camera_info` (sensor_msgs/CameraInfo): Camera calibration
- `/detections` (vision_msgs/Detection2DArray): Object detections with bounding boxes

### Published Topics
- `/suction_candidates_image` (sensor_msgs/Image): Visualization image with grasp candidates
- `/inlier_plane` (sensor_msgs/PointCloud2): Point cloud of the fitted plane
- `/suction_poses` (geometry_msgs/PoseArray): Estimated grasp poses

### Action Server
- `/start_grasp_and_track` (grasp_tracker/StartGraspAndTrack): Action server for grasp requests

## Parameters

- `voxel_size` (double, default: 0.005): Voxel size for point cloud downsampling
- `arm_base_height` (double, default: 1.01): Height of the robot arm base
- `min_height` (double, default: 0.93): Minimum height for point filtering
- `base_frame` (string, default: "link_base"): Base frame for transformations
- `camera_name` (string, default: "camera"): Name of the camera
- `camera_frame` (string, default: "_color_optical_frame"): Camera frame suffix
- `sync_queue_size` (int, default: 10): Queue size for synchronized subscribers
- `sync_time_tolerance` (double, default: 0.1): Time tolerance for message synchronization

## Synchronization

The node uses `message_filters::sync_policies::ApproximateTime` to synchronize depth images and detection messages. This ensures that:

1. Messages are processed only when both depth and detection data are available
2. Messages are temporally aligned within the specified tolerance
3. Processing is more robust and accurate

## Building

```bash
# In your ROS2 workspace
colcon build --packages-select grasp_tracker
```

## Running

```bash
# Source your workspace
source install/setup.bash

# Run the node
ros2 run grasp_tracker grasp_tracker_node
```

## Usage

1. Ensure your camera is publishing depth images and camera info
2. Ensure your detection node is publishing bounding box detections
3. The grasp tracker will automatically process synchronized data and publish grasp poses
4. Use the action server to request specific grasp poses

## Algorithm

1. **Synchronization**: Wait for synchronized depth and detection messages
2. **Point Cloud Extraction**: Extract 3D points from the depth image within the bounding box
3. **Filtering**: Filter points based on height constraints
4. **Downsampling**: Apply voxel grid filtering to reduce point cloud density
5. **Plane Fitting**: Use RANSAC to fit a plane to the filtered point cloud
6. **Grasp Pose Generation**: Generate 8 grasp poses around the estimated plane normal
7. **Transformation**: Transform poses to the base frame
8. **Publishing**: Publish the estimated grasp poses and visualization data

## Troubleshooting

- **No synchronized messages**: Check that both depth and detection topics are publishing
- **TF errors**: Ensure the camera frame transform is available
- **No grasp poses**: Check that the bounding box contains valid depth data
- **Poor synchronization**: Adjust the `sync_time_tolerance` parameter