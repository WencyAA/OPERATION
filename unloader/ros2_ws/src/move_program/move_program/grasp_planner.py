#!/usr/bin/env python3

import rclpy
from rclpy.node import Node
from geometry_msgs.msg import Pose, PoseStamped, TransformStamped
from tf2_ros import TransformListener, Buffer
from tf2_geometry_msgs import do_transform_pose
import math

class GraspPlanner(Node):
    def __init__(self):
        super().__init__('grasp_planner')
        
        # Publisher to publish the grasp pose
        self.grasp_pose_pub = self.create_publisher(Pose, '/grasp_pose', 10)

        # Subscriber for the bottle pose
        self.bottle_pose_sub = self.create_subscription(PoseStamped, '/bottle_pose', self.bottle_pose_callback, 10)
        
        # TF buffer and listener to handle transforms
        self.tf_buffer = Buffer()
        self.tf_listener = TransformListener(self.tf_buffer, self)

        # Initialize variable to store the bottle pose
        self.bottle_pose = None

    def bottle_pose_callback(self, msg):
        """Callback for receiving the bottle pose."""
        self.bottle_pose = msg.pose
        self.get_logger().info(f"Received bottle pose: {self.bottle_pose}")

        # Get the transform from camera_depth_optical_frame to link_base
        try:
            transform = self.tf_buffer.lookup_transform('link_base', 'xarm_gripper_base_link', rclpy.time.Time())
            # Transform the bottle pose to the link_base frame
            transformed_pose_stamped = do_transform_pose(self.bottle_pose, transform)

            # Adjust and publish the grasp pose
            grasp_pose = self.plan_grasp(transformed_pose_stamped)
            self.grasp_pose_pub.publish(grasp_pose)
            self.get_logger().info(f"Published grasp pose: {grasp_pose}")
        except Exception as e:
            self.get_logger().warn(f"Failed to transform pose: {e}")

    def plan_grasp(self, bottle_pose):
        """Function to plan the grasp pose based on the transformed bottle pose."""
        if bottle_pose is None:
            self.get_logger().warn("No bottle pose received yet.")
            return None
        # Adjust the pose orientation
        grasp_pose = self.orientation_adjuster(bottle_pose)

        # Add 10 cm (0.1 m) to the z-axis
        grasp_pose.position.z = 0.2
        grasp_pose.position.y = - grasp_pose.position.y

        return grasp_pose

    def orientation_adjuster(self, pose):
        """Function to adjust the orientation to x=0, y=90, z=0 (in radians)."""
        # Convert euler angles (0, pi/2, 0) to quaternion manually
        roll = 0.0
        pitch = 0.0 # math.pi / 2  # 90 degrees in radians
        yaw = 0.0

        qx, qy, qz, qw = self.euler_to_quaternion(roll, pitch, yaw)
        pose.orientation.x = qx
        pose.orientation.y = qy
        pose.orientation.z = qz
        pose.orientation.w = 1.0

        return pose

    def euler_to_quaternion(self, roll, pitch, yaw):
        """Convert Euler angles to a quaternion."""
        qx = math.sin(roll/2) * math.cos(pitch/2) * math.cos(yaw/2) - math.cos(roll/2) * math.sin(pitch/2) * math.sin(yaw/2)
        qy = math.cos(roll/2) * math.sin(pitch/2) * math.cos(yaw/2) + math.sin(roll/2) * math.cos(pitch/2) * math.sin(yaw/2)
        qz = math.cos(roll/2) * math.cos(pitch/2) * math.sin(yaw/2) - math.sin(roll/2) * math.sin(pitch/2) * math.cos(yaw/2)
        qw = math.cos(roll/2) * math.cos(pitch/2) * math.cos(yaw/2) + math.sin(roll/2) * math.sin(pitch/2) * math.sin(yaw/2)
        return qx, qy, qz, qw

def main(args=None):
    rclpy.init(args=args)
    node = GraspPlanner()

    rclpy.spin(node)

    rclpy.shutdown()


if __name__ == '__main__':
    main()
