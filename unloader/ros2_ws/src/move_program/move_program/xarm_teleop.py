#!/usr/bin/env python3

import rclpy
from rclpy.node import Node
from sensor_msgs.msg import Joy
from std_msgs.msg import Float32
from std_srvs.srv import Trigger
# Modify the teleop node to publish data for the data collection node
from std_msgs.msg import Float32MultiArray
import numpy as np
import time
import sys
from dataclasses import dataclass
from move_program.util import robot_instance, POSITION_LIMITS, ORIENTATION_LIMITS, MIN_INTERMEDIATE_HEIGHT, HOME_POSE

# Define controller mappings
# left stick for X and Y direction.
# right stick for ROLL and PITCH adjustment.
# left and right trigger (LT/RT) for Z direction.
# left and right bumper (LB/RB) for YAW adjustment.
# D-PAD for controlling joint1 and joint2.
# buttons X and B for controlling last joint.
# buttons Y and A for controlling second last joint.

# without thresholding, the last joint will tilt when moving in the z direction, for example
# this is because even when the joystick at rest, the values in the axes (0-3) aren't zero
JOY_THRESHOLD = 0.03
# This is the max value set by bubble
MAX_TELEOP_SPEED = 10

def _non_linear_acceleration(val):
    return pow(val, 2)

class XArmTeleopNode(Node):
    def __init__(self):
        super().__init__('xarm_teleop_node')
        
        # Initialization code
        self.subscription = self.create_subscription(Joy, '/joy', self.joy_callback, 10)
        self.teleop_speed_sub = self.create_subscription(Float32, '/teleop_speed', self.teleop_speed_callback, 10)
        self.last_joy_time = time.time()

        self.arm = robot_instance
        self.xarm_cfg = self.arm.xarm_cfg

        # Initialize the reset robot state service
        self.reset_service = self.create_service(Trigger, 'reset_robot_state', self.reset_robot_state_callback)

        # Add publishers for state and actions
        self.position_pub = self.create_publisher(Float32MultiArray, '/robot/position', 10)
        self.orientation_pub = self.create_publisher(Float32MultiArray, '/robot/orientation', 10)

        # Initialize dpos, drot, and grasp to default values
        self.dpos = np.zeros(3)  # Default position changes
        self.drot = np.zeros(3)  # Default orientation changes
        # self.grasp = 0  # Default gripper state (0 = open, 1 = closed)

        # Initialize other robot parameters
        _, initial_pose = self.arm.get_position(is_radian=False)
        self.current_position = np.array(initial_pose[:3])  # Get the current position
        self.current_orientation = np.array(initial_pose[3:])  # Get the current orientation
        # Initialize the filtered values to the current position and orientation, not zero
        self.filtered_position = self.current_position.copy()
        self.filtered_orientation = self.current_orientation.copy()
        # self.previous_grasp = None

        self.control_loop_rate = self.xarm_cfg.control_loop_rate
        self.control_loop_period = 1.0 / self.control_loop_rate
        self.position_limits = POSITION_LIMITS
        self.orientation_limits = ORIENTATION_LIMITS

        self.timer = self.create_timer(self.control_loop_period, self.control_loop)

        self.teleop_speed = 10
        self.get_logger().info("Teleop node started.")

    def teleop_speed_callback(self, msg):
        # guard against zero value
        self.teleop_speed = float(msg) if float(msg) > 0 else 1

    def reset_robot_state_callback(self, request, response):
        """Service callback to reset robot state and clear errors."""
        self.get_logger().info("Resetting robot state and clearing errors (Service call).")
        self.arm.reset()

        # Initialize dpos, drot, and grasp to default values
        self.dpos = np.zeros(3)  # Default position changes
        self.drot = np.zeros(3)  # Default orientation changes

        # Initialize other robot parameters
        _, initial_pose = self.arm.get_position(is_radian=False)
        self.current_position = np.array(initial_pose[:3])  # Get the current position
        self.current_orientation = np.array(initial_pose[3:])  # Get the current orientation
        self.filtered_position = self.current_position.copy()
        self.filtered_orientation = self.current_orientation.copy()

        if response is not None:
            response.success = True
            response.message = "Robot state reset successfully."
        return response

    def publish_position_and_orientation(self):
        # Create and publish position message
        position_msg = Float32MultiArray()
        position_msg.data = self.filtered_position.tolist()
        self.position_pub.publish(position_msg)

        # Create and publish orientation message
        orientation_msg = Float32MultiArray()
        orientation_msg.data = self.filtered_orientation.tolist()
        self.orientation_pub.publish(orientation_msg)

        self.get_logger().debug(f"Published position: {position_msg.data}")
        self.get_logger().debug(f"Published orientation: {orientation_msg.data}")

    def joy_callback(self, msg):
        self.last_joy_time = time.time()

        # TODO: add check for enable_data_collection rosparam
        if msg.axes[7] == 1:
            self.get_logger().info("Lifting to up position")
            des_pos = self.current_position.copy()
            des_pos[2] = MIN_INTERMEDIATE_HEIGHT
            self.arm.move_to_goal(self.current_position, HOME_POSE['euler'])
            return

        # Handle emergency stop when button[3] is pressed
        if msg.buttons[2] == 1:  # Y button for emergency stop
            self.get_logger().warn("Emergency stop triggered!")
            self.arm.emergency_stop()
            return
        if msg.buttons[0] == 1 or msg.buttons[1] == 1:
            self.get_logger().info("Gripper trigger")
            return

        # Assuming axes: [left_x, left_y, right_x, right_y, dpad_x, dpad_y]
        # Assuming buttons: [A, B, X, Y, LB, RB, back, start, power, stick_left, stick_right]

        # Left stick for X and Y movement
        
        self.dpos[0] = _non_linear_acceleration(msg.axes[1]) * msg.axes[1] * self.xarm_cfg.position_gain if abs(msg.axes[1]) >= JOY_THRESHOLD else 0  # X direction (left stick left-right)
        self.dpos[1] = _non_linear_acceleration(msg.axes[0]) * msg.axes[0] * self.xarm_cfg.position_gain  if abs(msg.axes[0]) >= JOY_THRESHOLD else 0  # Y direction (left stick forward-backward)

        # Right trigger (LT/RT) for Z direction
        self.dpos[2] = (_non_linear_acceleration(1 - msg.axes[5])*(1 - msg.axes[5]) - _non_linear_acceleration(1 - msg.axes[4]) * (1 - msg.axes[4]))*1.5  # Z direction (triggers)

        # Right stick for Roll and Pitch adjustment
        self.drot[0] = -_non_linear_acceleration(msg.axes[2]) * msg.axes[2] * self.xarm_cfg.orientation_gain if abs(msg.axes[2]) >= JOY_THRESHOLD else 0  # Roll (right stick left-right)
        self.drot[1] = _non_linear_acceleration(msg.axes[3]) * msg.axes[3] * self.xarm_cfg.orientation_gain if abs(msg.axes[3]) >= JOY_THRESHOLD else 0  # Pitch (right stick forward-backward)

        # Left and Right bumper (LB/RB) for Yaw adjustment
        self.drot[2] = (msg.buttons[5] - msg.buttons[4]) * self.xarm_cfg.orientation_gain  # Yaw (bumpers)

        # Reset robot state when button[3] is pressed
        if msg.buttons[3] == 1:  # LB button for resetting robot state
            self.reset_robot_state_callback(None, None)  # Call reset directly

        if msg.buttons[8] == 1: # home button is pressed - go home
            self.get_logger().info("Home button pressed, going to home position")
            self.arm.go_home()

    def control_loop(self):
        # Reset dpos and drot if no joystick input has been received recently
        if time.time() - self.last_joy_time > 0.1:
            self.dpos = np.zeros(3)
            self.drot = np.zeros(3)

        # Check if there's any significant movement in dpos or drot
        if np.allclose(self.dpos, [0, 0, 0]) and np.allclose(self.drot, [0, 0, 0]):
            return  # Skip the rest of the loop if no movement

        loop_start_time = time.time()

        # Update position and orientation based on joystick inputs
        self.current_position += self.teleop_speed/10.0 * 3*self.dpos
        self.current_orientation += self.teleop_speed/10.0 * self.drot

        # Clip position and orientation to prevent unsafe movements
        self.current_position[0] = np.clip(self.current_position[0], *self.position_limits['x'])
        self.current_position[1] = np.clip(self.current_position[1], *self.position_limits['y'])
        self.current_position[2] = np.clip(self.current_position[2], *self.position_limits['z'])

        self.current_orientation[0] = np.clip(self.current_orientation[0], *self.orientation_limits['roll'])
        self.current_orientation[1] = np.clip(self.current_orientation[1], *self.orientation_limits['pitch'])
        self.current_orientation[2] = np.clip(self.current_orientation[2], *self.orientation_limits['yaw'])

        # Filter (smooth) position and orientation
        self.filtered_position = self.xarm_cfg.alpha * self.current_position + (1 - self.xarm_cfg.alpha) * self.filtered_position
        self.filtered_orientation = self.xarm_cfg.alpha * self.current_orientation + (1 - self.xarm_cfg.alpha) * self.filtered_orientation

        # Command the robot to move
        ret = self.arm.set_servo_cartesian(
                    self.filtered_position, self.filtered_orientation, is_radian=False
                )
        if ret != 0:
            self.get_logger().error(f"Error in set_servo_cartesian: {ret}")

        # Maintain control loop period
        elapsed_time = time.time() - loop_start_time
        sleep_time = max(0.0, self.control_loop_period - elapsed_time)
        time.sleep(sleep_time)


def main(args=None):
    rclpy.init(args=args)
    node = XArmTeleopNode()
    rclpy.spin(node)

    node.destroy_node()
    rclpy.shutdown()

if __name__ == '__main__':
    main()