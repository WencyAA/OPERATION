# Manipulation Behavior Tree Package

This package provides behavior tree nodes for robot manipulation tasks using ROS2 and MoveIt.

## Available Behavior Trees

The package includes the following behavior tree files in the `behavior_trees/` directory:

- `pre-pick.xml` - Complete pick and place sequence with error recovery
- `initial.xml` - Simple initial positioning with error recovery

## Usage

### Running with Default Tree

To run the behavior tree with the default tree file (`pre-pick.xml`):

```bash
ros2 launch manipulation_bt manipulation_bt.launch.py
```

### Running with Specific Tree

To run with a specific behavior tree file:

```bash
# Run with initial.xml
ros2 launch manipulation_bt manipulation_bt.launch.py tree_file:=initial.xml

# Run with pre-pick.xml
ros2 launch manipulation_bt manipulation_bt.launch.py tree_file:=pre-pick.xml
```

### Running Directly

You can also run the node directly with parameters:

```bash
# Run with default tree
ros2 run manipulation_bt manipulation_bt_node

# Run with specific tree
ros2 run manipulation_bt manipulation_bt_node --ros-args -p tree_file:=initial.xml
```

## Parameters

- `tree_file` (string, default: "pre-pick.xml"): The behavior tree XML file to execute

## Behavior Tree Nodes

The package includes the following custom behavior tree nodes:

- `InitializeMoveIt` - Initializes MoveIt planning scene
- `MoveToInitialPosition` - Moves robot to initial position
- `RequestGrasps` - Requests grasp candidates from grasp generation
- `MoveToPrePickPose` - Moves to pre-pick pose
- `ServoPick` - Performs servo pick operation
- `CleanError` - Cleans robot errors and resets state

## Error Recovery

The behavior trees include error recovery mechanisms using the `CleanError` node, which:
1. Cleans robot errors via `/xarm/clean_error` service
2. Sets robot mode to servo mode via `/xarm/set_mode` service  
3. Sets robot state to ready via `/xarm/set_state` service

Error recovery is currently enabled for:
- `MoveToInitialPosition` operations 