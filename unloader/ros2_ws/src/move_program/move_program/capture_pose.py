#!/usr/bin/env python3

import rclpy
from rclpy.node import Node
from geometry_msgs.msg import PoseStamped
from move_program.util import robot_instance  # Assuming XarmEnv is available in this module

class RobotPoseCapturer(Node):
    def __init__(self):
        super().__init__('robot_pose_capturer')

        # Initialize the robot control interface
        self.robot = robot_instance

        # Publisher for the current end-effector pose
        self.pose_publisher = self.create_publisher(PoseStamped, '/ee_pose', 10)

        # Timer to call the function periodically (every 1 second)
        self.timer = self.create_timer(1.0, self.capture_pose)

    def capture_pose(self):
        try:
            # Get the current end-effector pose from the robot
            ee_pos, ee_euler = self.robot.pose_ee()
            self.get_logger().info(f'Robot Joint Angles {self.robot.get_joint_angles()}')

            # Log the current pose
            self.get_logger().info('Robot position {} and rotation {}'.format(ee_pos, ee_euler))

            # Create a PoseStamped message for the current end-effector pose
            current_pose = PoseStamped()
            current_pose.header.stamp = self.get_clock().now().to_msg()
            current_pose.header.frame_id = 'link_base'  # Base frame of the robot

            # Set the position from ee_pos
            current_pose.pose.position.x = ee_pos[0]
            current_pose.pose.position.y = ee_pos[1]
            current_pose.pose.position.z = ee_pos[2]

            # Set the orientation from ee_euler (assuming it is in Euler angles and needs to be converted)
            current_pose.pose.orientation.x = ee_euler[0]
            current_pose.pose.orientation.y = ee_euler[1]
            current_pose.pose.orientation.z = ee_euler[2]
            current_pose.pose.orientation.w = 1.0  # Placeholder for the quaternion representation

            # Publish the current pose
            self.pose_publisher.publish(current_pose)

        except Exception as e:
            self.get_logger().error(f"Error while capturing pose: {e}")

def main(args=None):
    rclpy.init(args=args)
    node = RobotPoseCapturer()

    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass

    node.destroy_node()
    rclpy.shutdown()

if __name__ == '__main__':
    main()
