#!/usr/bin/env python3

import os
import cv2
import rclpy
from rclpy.node import Node
from rclpy.action import ActionServer, CancelResponse
from std_msgs.msg import Bool, Int32
from geometry_msgs.msg import PointStamped
from sensor_msgs.msg import Image, CameraInfo
from std_srvs.srv import Trigger, SetBool
from cv_bridge import CvBridge, CvBridgeError
import numpy as np
import pyrealsense2 as rs2
from ament_index_python.packages import get_package_share_directory
from camera_module.calib_utils.linalg_utils import transform
from camera_module.multicam import CAMERA_TRANSFORMS, RS_SERIAL_NO, RS_SERIAL_NO_2
from move_program_interfaces.action import MoveToPoint as MoveToPointAction
from move_program_interfaces.srv import GoHome, MoveBin, SaveRotation, GoToRotation

from move_program.util import (
    MIN_MOVE_TO_HEIGHT, robot_instance,
    CONVEYOR_OFFSET_X_PIXEL, CONVEYOR_OFFSET_Y_PIXEL,
    CONVEYOR_SPEED, POSITION_LIMITS, ORIENTATION_LIMITS,
    CONVEYOR_OFFSET_X_MM, CONVEYOR_OFFSET_Y_MM
)

import yaml


def load_or_create_yaml(path):
    """
    Utility to load a YAML file if it exists, otherwise return an empty dict.
    """
    if os.path.exists(path):
        with open(path, 'r') as f:
            data = yaml.safe_load(f)
            if data is None:
                data = {}
    else:
        data = {}
    return data


def save_yaml(data, path):
    """Utility to save a dictionary to a YAML file."""
    with open(path, 'w') as f:
        yaml.dump(data, f)


class ClickAndGo(Node):
    def __init__(self):
        super().__init__('user_goal_listener')

        # Path to store end-effector rotations
        self.rotation_yaml_path = os.path.join(
            get_package_share_directory('move_program'),
            'data',
            'ee_rotations.yaml'
        )

        # ros2 param for using live stream or not
        self.declare_parameter('use_live_stream', False)  
        self.use_live_stream = self.get_parameter('use_live_stream').get_parameter_value().bool_value

        # Service client for resetting robot
        self.reset_robot_client = self.create_client(Trigger, 'reset_robot_state')
        while not self.reset_robot_client.wait_for_service(timeout_sec=1.0):
            self.get_logger().info("Waiting for 'reset_robot_state' service...")

        # Service client for gripper activation
        self.activate_gripper_client = self.create_client(SetBool, 'gripper_control')
        while not self.activate_gripper_client.wait_for_service(timeout_sec=1.0):
            self.get_logger().info("Waiting for 'gripper_control' service...")

        # Robot position limits, from your constants
        self.position_limits = POSITION_LIMITS
        self.conveyor_moving = False

        # Load transformations, intrinsics
        self.transforms = CAMERA_TRANSFORMS
        self.TCR_1 = self.transforms[RS_SERIAL_NO_2]['tcr']  # Camera 1 -> robot
        self.TCR_2 = self.transforms[RS_SERIAL_NO]['tcr']    # Camera 2 -> robot

        self.robot = robot_instance
        self.bridge = CvBridge()

        # Intrinsics placeholders
        self.rs_intrinsics_1 = None
        self.rs_intrinsics_2 = None

        # Hardcoded extrinsics
        self.depth_to_color_extrinsic_1 = self.create_extrinsic_matrix(
            rotation=[1, 0, 0, 0, 1, 0, 0, 0, 1],
            translation=[0, 0, 0]
        )
        self.depth_to_color_extrinsic_2 = self.create_extrinsic_matrix(
            rotation=[1, 0, 0, 0, 1, 0, 0, 0, 1],
            translation=[0, 0, 0]
        )

        # Depth images from two cameras
        self.depth_image_1 = None
        self.depth_image_2 = None

        # If not live, load a static depth image
        if not self.use_live_stream:
            self.get_logger().info("Using default depth image for camera 1 because use_live_stream=False")
            self.load_static_depth_image()

        # Subscriptions
        self.depth_subscription_1 = self.create_subscription(
            Image,
            '/camera/camera_1/aligned_depth_to_color/image_raw',
            self.depth_callback_1,
            10
        )
        self.depth_subscription_2 = self.create_subscription(
            Image,
            '/camera/camera_2/aligned_depth_to_color/image_raw',
            self.depth_callback_2,
            10
        )
        self.camera_info_subscription_1 = self.create_subscription(
            CameraInfo,
            '/camera/camera_1/color/camera_info',
            self.camera_info_callback_1,
            10
        )
        self.camera_info_subscription_2 = self.create_subscription(
            CameraInfo,
            '/camera/camera_2/color/camera_info',
            self.camera_info_callback_2,
            10
        )

        # For user clicks
        self.subscription = self.create_subscription(
            PointStamped,
            '/user_send_goal',
            self.user_send_goal_callback,
            10
        )

        # MoveBin service
        self._move_bin_service = self.create_service(
            MoveBin,
            'move_to_bin',
            self.handle_bin_service
        )
        self.subscription_bin = self.create_subscription(
            Int32,
            '/user_send_bin',
            self.bin_callback,
            10
        )

        # GoHome service
        self._go_home_service = self.create_service(
            GoHome,
            '/go_home',
            self.initialize_home_pose
        )

        # For conveyor movement
        self.conveyor_motion_subscription = self.create_subscription(
            Bool,
            '/conveyor_movement',
            self.conveyor_movement_callback,
            10
        )

        # ACTION SERVER for MoveToPointAction
        self._action_server = ActionServer(
            self,
            MoveToPointAction,
            'click_and_go_action',
            execute_callback=self.execute_callback,
            goal_callback=self.action_goal_callback,
            cancel_callback=self.cancel_callback
        )

        # --------------
        # Save/Go to EEF Rotation
        # --------------

        # 1) SaveRotation
        self._save_rotation_service = self.create_service(
            SaveRotation,
            'save_rotation',
            self.save_rotation_callback
        )

        # 2) GoToRotation
        self._go_to_rotation_service = self.create_service(
            GoToRotation,
            'go_to_rotation',
            self.go_to_rotation_callback
        )

        self.get_logger().info("ClickAndGo has started.")

    def load_static_depth_image(self):
        """Load depth image from a PNG file if not using live stream."""
        image_path = os.path.join(
            get_package_share_directory('move_program'),
            'data',
            'conveyor_depth_color_aligned.png'
        )
        try:
            self.depth_image_1 = cv2.imread(image_path, cv2.IMREAD_UNCHANGED)
            if self.depth_image_1 is None:
                raise FileNotFoundError(f"Image not found or failed to load from {image_path}")
            self.get_logger().info(f"Loaded static depth image from {image_path}")
        except Exception as e:
            self.get_logger().error(f"Failed to load static depth image: {str(e)}")

    def create_extrinsic_matrix(self, rotation, translation):
        """Create an extrinsic matrix from rotation (9 elements) and translation (3 elements)."""
        rotation_matrix = np.array(rotation).reshape(3, 3)
        translation_vector = np.array(translation)
        extrinsic_matrix = np.eye(4)
        extrinsic_matrix[:3, :3] = rotation_matrix
        extrinsic_matrix[:3, 3] = translation_vector
        return extrinsic_matrix

    def camera_info_callback_1(self, camera_info):
        if self.rs_intrinsics_1 is not None:
            return
        self.rs_intrinsics_1 = self.extract_rs_intrinsics(camera_info)
        self.get_logger().info("Camera 1 intrinsics set.")

    def camera_info_callback_2(self, camera_info):
        if self.rs_intrinsics_2 is not None:
            return
        self.rs_intrinsics_2 = self.extract_rs_intrinsics(camera_info)
        self.get_logger().info("Camera 2 intrinsics set.")

    def extract_rs_intrinsics(self, camera_info):
        """Extract RealSense intrinsics from a CameraInfo message."""
        intrinsics = rs2.intrinsics()
        intrinsics.width = camera_info.width
        intrinsics.height = camera_info.height
        intrinsics.ppx = camera_info.k[2]
        intrinsics.ppy = camera_info.k[5]
        intrinsics.fx = camera_info.k[0]
        intrinsics.fy = camera_info.k[4]

        if camera_info.distortion_model == 'plumb_bob':
            intrinsics.model = rs2.distortion.brown_conrady
        elif camera_info.distortion_model == 'equidistant':
            intrinsics.model = rs2.distortion.kannala_brandt4

        intrinsics.coeffs = list(camera_info.d)
        return intrinsics

    def depth_callback_1(self, msg):
        if not self.use_live_stream:
            return
        try:
            depth_image = self.bridge.imgmsg_to_cv2(msg, desired_encoding='passthrough')
            self.depth_image_1 = depth_image
        except CvBridgeError as e:
            self.get_logger().error(f"Failed to convert Depth image from camera_1: {str(e)}")

    def depth_callback_2(self, msg):
        try:
            depth_image = self.bridge.imgmsg_to_cv2(msg, desired_encoding='passthrough')
            self.depth_image_2 = depth_image
        except CvBridgeError as e:
            self.get_logger().error(f"Failed to convert Depth image from camera_2: {str(e)}")

    def call_reset_service(self):
        request = Trigger.Request()
        future = self.reset_robot_client.call_async(request)
        future.add_done_callback(self.handle_reset_response)

    def handle_reset_response(self, future):
        try:
            response = future.result()
            if response.success:
                self.get_logger().info("Robot state reset successfully.")
            else:
                self.get_logger().warn(f"Failed to reset robot state: {response.message}")
        except Exception as e:
            self.get_logger().error(f"Service call failed: {e}")

    def handle_bin_service(self, request, response):
        bin_id = request.bin_id
        self.get_logger().info(f"Received service request to move to bin {bin_id}.")
        self.robot.move_to_bin(bin_id)
        self.call_reset_service()
        response.success = True
        response.message = f"Moved to bin {bin_id} successfully."
        return response

    def bin_callback(self, bin_msg):
        bin_id = bin_msg.data
        self.robot.move_to_bin(bin_id)
        self.call_reset_service()

    def initialize_home_pose(self, request, response):
        self.robot.go_home()
        response.success = True
        return response

    def conveyor_movement_callback(self, movement_msg):
        self.conveyor_moving = movement_msg.data

    def user_send_goal_callback(self, goal_msg):
        point = goal_msg.point
        self.get_logger().info(
            f"Received goal: x={point.x}, y={point.y}, frame_id={goal_msg.header.frame_id}"
        )
        success, message, ee_pos_desired = self.compute_robot_goal(
            point.x, point.y, goal_msg.header.frame_id
        )
        if not success:
            self.get_logger().error(f"Failed to compute robot goal: {message}")
            return
        self.move_robot_gripper_reset(ee_pos_desired)

    def move_robot_gripper_reset(self, ee_pos_desired: np.ndarray):
        self.robot.move_to_goal(ee_pos_desired)
        self.call_gripper_service(True)
        self.call_reset_service()

    def compute_robot_goal(self, pixel_x: float, pixel_y: float, frame_id: str):
        if frame_id == 'receivedVideo2':
            depth_image = self.depth_image_1
            extrinsic = self.depth_to_color_extrinsic_1
            TCR = self.TCR_1
            rs_intrinsics = self.rs_intrinsics_1
        elif frame_id == 'receivedVideo3':
            depth_image = self.depth_image_2
            extrinsic = self.depth_to_color_extrinsic_2
            TCR = self.TCR_2
            rs_intrinsics = self.rs_intrinsics_2
        else:
            message = f"Unknown frame_id: {frame_id}"
            return False, message, None

        if rs_intrinsics is None or depth_image is None:
            message = "Intrinsics or Depth image not yet received."
            return False, message, None

        pixel = (
            max(0, int(pixel_x) + CONVEYOR_OFFSET_X_PIXEL),
            max(0, int(pixel_y) + CONVEYOR_OFFSET_Y_PIXEL)
        )

        depth_value_m = depth_image[pixel[1], pixel[0]] * 0.001
        point_3d = rs2.rs2_deproject_pixel_to_point(rs_intrinsics, [pixel[0], pixel[1]], depth_value_m)

        waypoint_cam = 1000.0 * np.array(point_3d)  # (mm)
        waypoint_color = np.dot(extrinsic[:3, :3], waypoint_cam) + extrinsic[:3, 3]
        waypoint_rob = transform(waypoint_color.reshape(1, 3), TCR)
        ee_pos_desired = np.array(waypoint_rob)[0]

        # Additional offsets
        ee_pos_desired[0] += CONVEYOR_OFFSET_X_MM
        ee_pos_desired[1] += CONVEYOR_OFFSET_Y_MM

        if self.conveyor_moving:
            ee_pos_desired[1] += CONVEYOR_SPEED * 1.0

        # Clip to robot position limits
        ee_pos_desired[0] = np.clip(ee_pos_desired[0], *self.position_limits['x'])
        ee_pos_desired[1] = np.clip(ee_pos_desired[1], *self.position_limits['y'])

        final_msg = f"Final robot frame goal: {ee_pos_desired}"
        self.get_logger().info(final_msg)
        return True, final_msg, ee_pos_desired

    def call_gripper_service(self, activate):
        request = SetBool.Request()
        request.data = activate
        future = self.activate_gripper_client.call_async(request)
        future.add_done_callback(self.handle_gripper_response)

    def handle_gripper_response(self, future):
        try:
            response = future.result()
            if response.success:
                self.get_logger().info(f"Gripper service succeeded: {response.message}")
            else:
                self.get_logger().warn(f"Gripper service failed: {response.message}")
        except Exception as e:
            self.get_logger().error(f"Gripper service call failed: {e}")

    # ---------------------------
    # Action callbacks
    # ---------------------------
    def action_goal_callback(self, goal_request):
        self.get_logger().info(f"Received goal request: {goal_request}")
        return rclpy.action.GoalResponse.ACCEPT

    def cancel_callback(self, goal_handle):
        self.get_logger().info("Received request to cancel goal.")
        return CancelResponse.ACCEPT

    async def execute_callback(self, goal_handle):
        self.get_logger().info("Executing MoveToPointAction goal...")

        x_pixel = goal_handle.request.x
        y_pixel = goal_handle.request.y
        frame_id = goal_handle.request.frame_id

        feedback_msg = MoveToPointAction.Feedback()
        feedback_msg.progress = 10.0
        goal_handle.publish_feedback(feedback_msg)

        success, message, ee_pos_desired = self.compute_robot_goal(x_pixel, y_pixel, frame_id)
        if not success:
            self.get_logger().error(f"Failed to compute robot goal: {message}")
            goal_handle.abort()
            result = MoveToPointAction.Result()
            result.success = False
            result.message = message
            return result

        feedback_msg.progress = 50.0
        goal_handle.publish_feedback(feedback_msg)

        self.move_robot_gripper_reset(ee_pos_desired)

        feedback_msg.progress = 100.0
        goal_handle.publish_feedback(feedback_msg)
        goal_handle.succeed()

        result = MoveToPointAction.Result()
        result.success = True
        result.message = "Clicked point processed successfully."
        return result

    # =========================================
    # New Services for Rotation Management
    # =========================================
    def save_rotation_callback(self, request, response):
        """
        Save the current end-effector orientation to a YAML file, keyed by request.id.
        """
        # 1) Get current ee pose from the robot
        current_position, current_orientation = self.robot.pose_ee()
        # current_position: e.g. [x, y, z]
        # current_orientation: e.g. [qx, qy, qz, qw]

        # 2) Load existing rotation dict (or empty) from file
        rotation_dict = load_or_create_yaml(self.rotation_yaml_path)

        # 3) Store the orientation under the given ID
        rotation_dict[str(request.id)] = {
            'qx': float(current_orientation[0]),
            'qy': float(current_orientation[1]),
            'qz': float(current_orientation[2]),
            'qw': float(current_orientation[3])
        }

        # 4) Save back to YAML
        save_yaml(rotation_dict, self.rotation_yaml_path)

        # 5) Populate response
        response.success = True
        response.message = f"Orientation saved for ID {request.id}"
        self.get_logger().info(response.message)
        return response

    def go_to_rotation_callback(self, request, response):
        """
        Load the orientation for the given ID from the YAML file, and move the
        robot to that orientation (keeping the same XYZ position).
        """
        # 1) Get current ee position & orientation
        current_position, _ = self.robot.pose_ee()

        # 2) Load the dictionary from file
        rotation_dict = load_or_create_yaml(self.rotation_yaml_path)

        # 3) Check if the requested ID is in the dictionary
        str_id = str(request.id)
        if str_id not in rotation_dict:
            response.success = False
            response.message = f"No saved orientation for ID={request.id}"
            self.get_logger().error(response.message)
            return response

        # 4) Extract the stored orientation
        saved_rot = rotation_dict[str_id]
        # Convert back to float arrays
        # (assuming your robot.move_to_ee_pose wants [qx, qy, qz, qw])
        qx = saved_rot['qx']
        qy = saved_rot['qy']
        qz = saved_rot['qz']
        qw = saved_rot['qw']

        # 5) Move robot using the stored orientation
        # Adjust as needed if your interface differs
        self.robot.move_to_ee_pose(current_position, [qx, qy, qz, qw])

        # 6) Respond
        response.success = True
        response.message = f"Moved to orientation for ID {request.id}"
        self.get_logger().info(response.message)
        return response


def main(args=None):
    rclpy.init(args=args)
    user_goal_listener = ClickAndGo()
    try:
        rclpy.spin(user_goal_listener)
    except KeyboardInterrupt:
        pass
    finally:
        user_goal_listener.destroy_node()
        rclpy.shutdown()


if __name__ == '__main__':
    main()
