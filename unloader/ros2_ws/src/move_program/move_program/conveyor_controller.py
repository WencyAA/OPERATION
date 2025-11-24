#!/usr/bin/env python3

import rclpy
from rclpy.node import Node
from rclpy.action import ActionServer
from move_program_interfaces.action import JamConveyor, ReleaseConveyor  # Replace with actual action definitions
from std_msgs.msg import Int32
from sensor_msgs.msg import Joy
import asyncio
import time

from move_program.util import robot_instance, State, SUCTION_THRESHOLD, JAM_CONVEYOR_PRE_PICK, JAM_CONVEYOR_PRE_PLACE  # Import robot instance and constants

class ConveyorController(Node):
    def __init__(self):
        super().__init__('conveyor_controller')

        # Initialize action servers for JamConveyor and ReleaseConveyor
        self.jam_conveyor_action = ActionServer(
            self,
            JamConveyor,
            'jam_conveyor',
            self.execute_jam_conveyor
        )

        self.release_conveyor_action = ActionServer(
            self,
            ReleaseConveyor,
            'release_conveyor',
            self.execute_release_conveyor
        )

        # Suction and Joy button states
        self.suction_value = 0
        self.cancel_requested = False
        self.release_requested = False

        # Robot control instance
        self.robot = robot_instance
        self.current_state = State.READY

        # Subscribe to suction and Joy messages
        self.suction_sub = self.create_subscription(Int32, '/suction_cup_analog_value', self.suction_callback, 10)
        self.joy_sub = self.create_subscription(Joy, '/joy', self.joy_callback, 10)

    def suction_callback(self, msg):
        """Callback to monitor suction values."""
        self.suction_value = msg.data

    def joy_callback(self, msg):
        """Callback to monitor Joy buttons for release and cancellation commands."""
        # Check if button 3 is pressed for cancellation
        if msg.buttons[3] == 1:
            self.get_logger().info("Cancel button pressed; stopping current operation.")
            self.cancel_requested = True
        
        # Check if button 0 is pressed for release
        if msg.buttons[0] == 1:
            self.release_requested = True

    async def execute_jam_conveyor(self, goal_handle):
        self.get_logger().info("Starting jam conveyor operation.")
        feedback = JamConveyor.Feedback()
        self.cancel_requested = False
        success = True

        # Step 1: Move to Pre-Pick
        if not self.cancel_requested:
            self.get_logger().info("Moving to pre-pick position.")
            self.robot.move_to_goal(**JAM_CONVEYOR_PRE_PICK)
            feedback.current_state = "PRE_PICK"
            goal_handle.publish_feedback(feedback)
            self.get_logger().info("Moved to PRE_PICK.")

        # Step 2: Wait for suction success (analog value < threshold)
        if not self.cancel_requested:
            self.get_logger().info(f"Waiting for suction to drop below threshold of {SUCTION_THRESHOLD}.")
            self.current_state = State.PICKED
            while self.suction_value >= SUCTION_THRESHOLD and not self.cancel_requested:
                feedback.current_state = "WAITING_FOR_SUCTION"
                goal_handle.publish_feedback(feedback)
                self.get_logger().info(f"Current suction value: {self.suction_value}. Waiting...")

                time.sleep(0.5)

        # Step 3: Move to Pre-Place
        if not self.cancel_requested and self.suction_value < SUCTION_THRESHOLD:
            self.get_logger().info("Suction threshold reached. Moving to pre-place position.")
            self.robot.move_to_goal(**JAM_CONVEYOR_PRE_PLACE)
            feedback.current_state = "PRE_PLACE"
            goal_handle.publish_feedback(feedback)
            self.get_logger().info("Moved to PRE_PLACE. Operation complete.")

        # Finalize based on success or cancellation
        if self.cancel_requested:
            self.get_logger().info("Jam conveyor operation was cancelled.")
            goal_handle.canceled()
            success = False
        else:
            goal_handle.succeed()
            self.get_logger().info("Jam conveyor operation completed successfully.")

        return JamConveyor.Result(success=success)

    async def execute_release_conveyor(self, goal_handle):
        self.get_logger().info("Starting release conveyor operation in reversed order.")
        feedback = ReleaseConveyor.Feedback()
        self.cancel_requested = False
        self.release_requested = False
        success = True

        # Step 1: Move to Pre-Place
        if not self.cancel_requested:
            self.get_logger().info("Moving to pre-place position.")
            self.robot.move_to_goal(**JAM_CONVEYOR_PRE_PLACE)  # Replace with appropriate pre-place goal
            feedback.current_state = "PRE_PLACE"
            goal_handle.publish_feedback(feedback)
            self.get_logger().info("Moved to PRE_PLACE.")

        # Step 2: Wait for suction to drop below threshold
        if not self.cancel_requested:
            self.get_logger().info(f"Waiting for suction to drop below threshold of {SUCTION_THRESHOLD}.")
            self.current_state = State.PICKED
            while self.suction_value >= SUCTION_THRESHOLD and not self.cancel_requested:
                feedback.current_state = "WAITING_FOR_SUCTION"
                goal_handle.publish_feedback(feedback)
                self.get_logger().info(f"Current suction value: {self.suction_value}. Waiting...")

                time.sleep(0.5)

        # Step 3: Move to Pre-Pick
        if not self.cancel_requested and self.suction_value < SUCTION_THRESHOLD:
            self.get_logger().info("Suction threshold reached. Moving to pre-pick position.")
            self.robot.move_to_goal(**JAM_CONVEYOR_PRE_PICK)  # Replace with appropriate pre-pick goal
            feedback.current_state = "PRE_PICK"
            goal_handle.publish_feedback(feedback)
            self.get_logger().info("Moved to PRE_PICK.")

        # Finalize based on success or cancellation
        if self.cancel_requested:
            self.get_logger().info("Release conveyor operation was cancelled.")
            goal_handle.canceled()
            success = False
        else:
            goal_handle.succeed()
            self.get_logger().info("Release conveyor operation completed successfully.")
        
        return ReleaseConveyor.Result(success=success)

def main(args=None):
    rclpy.init(args=args)
    
    conveyor_controller = ConveyorController()

    # Start asyncio event loop for async tasks
    executor = rclpy.executors.MultiThreadedExecutor()
    executor.add_node(conveyor_controller)
    try:
        # Spin the executor to keep the node alive and handle asynchronous actions
        executor.spin()
    finally:
        executor.shutdown()
        conveyor_controller.destroy_node()
        rclpy.shutdown()

if __name__ == '__main__':
    main()
